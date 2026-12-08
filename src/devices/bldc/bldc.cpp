#include "bldc.hpp"
#include <cstring>
#include "devices/device_manager.hpp"

#include <cstring>

#include "half_float.h"
#include "kernel/kernel.hpp"
#include "vt_linalg"


extern "C"
{
    volatile bool can_drive_connected[4] = {};
    volatile float can_battery_voltage = 0.0f;
    volatile float can_drive_voltage[4] = {};
    volatile float can_drive_velocity[4] = {};
    volatile float can_drive_position[4] = {};
    volatile float can_driver_pcb_temperature[4] = {NAN, NAN, NAN, NAN};
    volatile float can_motor_temperature[4] = {NAN, NAN, NAN, NAN};
    volatile uint32_t can_drive_status_ms[4][3] = {};
    volatile uint32_t bldc_monitor_target_tx_attempts = 0;
    volatile uint32_t bldc_monitor_target_tx_successes = 0;
    volatile uint32_t bldc_monitor_target_tx_failures = 0;
    volatile float bldc_monitor_target_velocity[4] = {};
    volatile uint8_t bldc_monitor_feedback_mask = 0;
    volatile uint8_t bldc_monitor_drive_feedback[4] = {};
}

namespace devices::bldc
{
constexpr uint32_t feedback_timeout_ms = 3000;

uint8_t BldcsDriver::init()
{
    if (!setMonitorSettings())
    {
        kerror("BLDC monitor setup could not be queued on CAN");
    }

    kprogress_start("Awaiting BLDC initialization...");
    const uint32_t start_ms = HAL_GetTick();
    uint32_t last_progress_ms = start_ms;
    while (position_feedback_mask != 0x0F && HAL_GetTick() - start_ms < 5000U)
    {
        broadcastNextSetting(true);
        pollFeedback();
        updateDriveLeds();
        const uint32_t now_ms = HAL_GetTick();
        if (now_ms - last_progress_ms >= 100U)
        {
            kprogress_tick(2.0);
            last_progress_ms = now_ms;
        }
        HAL_Delay(100);
    }
    if (position_feedback_mask == 0x0F)
    {
        kprogress_finish("BLDC encoder feedback received from all drives");
    }
    else
    {
        kprogress_finish("BLDC feedback incomplete");
        kwarning("BLDC encoder feedback mask: 0x%02X (expected 0x0F)", position_feedback_mask);
    }

    setDriveSettings(true);
    bldc_monitor_feedback_mask = position_feedback_mask;
    return position_feedback_mask;
}

bool BldcsDriver::setMonitorSettings()
{
    const uint8_t monitor_registers[4] = {SHAFT_FEEDBACK_R, SUPPLY_VOLTAGE_R, PCB_TEMPERATURE_R,
                                          MOTOR_TEMPERATURE_R};
    return motorWrite(0, MONITOR_SETTINGS_RW, monitor_registers, sizeof(monitor_registers));
}

void BldcsDriver::broadcastNextSetting(bool is_idle)
{
    switch (settings_broadcast_step)
    {
        case 0:
            setMonitorSettings();
            break;
        case 1:
            if (!isnan(drive_vel_p))
            {
                setDriveRegisterFloat(CANFuocoRegisterMap::PID_VELOCITY_P_RW, drive_vel_p);
            }
            break;
        case 2:
            if (!isnan(drive_vel_i))
            {
                setDriveRegisterFloat(CANFuocoRegisterMap::PID_VELOCITY_I_RW, drive_vel_i);
            }
            break;
        case 3:
            // Not PID_VELOCITY_LIMIT_RW: BLDC_SimpleFOC ignores its value (sets the PID limit to its current limit)
            if (!isnan(drive_current_limit) && !isnan(drive_current_limit_idle))
            {
                setDriveRegisterFloat(CANFuocoRegisterMap::CURRENT_LIMIT_RW,
                                      is_idle ? drive_current_limit_idle : drive_current_limit);
            }
            break;
        default:
            settings_broadcast_step = 0;
            return;
    }

    settings_broadcast_step = (settings_broadcast_step + 1U) % 4U;
}

void BldcsDriver::setDriveSettings(bool is_verbose, bool is_idle)
{
    if (!isnan(drive_vel_p))
    {
        setDriveRegisterFloat(CANFuocoRegisterMap::PID_VELOCITY_P_RW, drive_vel_p);
        if (is_verbose)
        {
            kinfo("Set PID_VELOCITY_P_RW: %f", drive_vel_p);
        }
    }
    if (!isnan(drive_vel_i))
    {
        setDriveRegisterFloat(CANFuocoRegisterMap::PID_VELOCITY_I_RW, drive_vel_i);
        if (is_verbose)
        {
            kinfo("Set PID_VELOCITY_I_RW: %f", drive_vel_i);
        }
    }
    if (!isnan(drive_current_limit) && !isnan(drive_current_limit_idle))
    {
        setDriveRegisterFloat(CANFuocoRegisterMap::CURRENT_LIMIT_RW,
                              is_idle ? drive_current_limit_idle : drive_current_limit);
        if (is_verbose)
        {
            kinfo("Set CURRENT_LIMIT_RW: %f", is_idle ? drive_current_limit_idle : drive_current_limit);
        }
    }
}

bool BldcsDriver::motorWrite(uint8_t motor_addr, uint8_t register_addr, const uint8_t *data,
                             uint8_t len)
{
    uint8_t stopped[8] = {};
    const bool target = register_addr == MULTI_TARGET_W || register_addr == TARGET_RW;
    if (devices::battery_dev.is_stopped() && target) {
        // Battery stop: every velocity target goes out as zero; settings (the idle current limit) still pass
        if (len > sizeof(stopped)) return false;
        data = stopped;
    } else if (devices::robot_dev.control_locked()) {
        if (register_addr != MULTI_TARGET_W && register_addr != TARGET_RW) return false;
        if (motor_addr == 7 && register_addr == TARGET_RW && len == sizeof(float)) {
            const float speed = devices::robot_dev.test_dribbler *
                                devices::robot_dev.dribbler_setting_to_vel;
            std::memcpy(stopped, &speed, sizeof(speed));
        }
        if (len > sizeof(stopped)) return false;
        if (motor_addr == 0 && register_addr == MULTI_TARGET_W && len == sizeof(stopped) &&
            devices::robot_dev.direction_test >= 0) {
            std::memcpy(stopped, data, len);
        }
        data = stopped;
    }
    const uint32_t id = (static_cast<uint32_t>(motor_addr & 0x0F) << 7) | (register_addr & 0x7F);
    return can->write(id, data, len);
}

void BldcsDriver::setDriveRegisterFloat(uint8_t register_addr, float value)
{
    motorWrite(0, register_addr, reinterpret_cast<const uint8_t *>(&value), 4);
}

void BldcsDriver::setDriveVel(BldcsVec vel, bool direction_test)
{
    if (devices::battery_dev.is_stopped() || (devices::robot_dev.control_locked() && !direction_test))
        vel = {{0, 0, 0, 0}};
    uint8_t payload[8] = {0};

    for (size_t i = 0; i < 4; i++)
    {
        bldc_monitor_target_velocity[i] = vel.vec[i];
        float value = -vel.vec[i];  // Positive speed should be CCW viewed from the top
        ushort value_fp16 = fp32_to_fp16(value);
        reinterpret_cast<uint16_t *>(payload)[i] = value_fp16;
    }

    ++bldc_monitor_target_tx_attempts;
    if (motorWrite(0, MULTI_TARGET_W, payload, sizeof(payload)))
    {
        ++bldc_monitor_target_tx_successes;
    }
    else
    {
        ++bldc_monitor_target_tx_failures;
    }

    kdebug("setDriveVel: %f %f %f %f", vel.vec[0], vel.vec[1], vel.vec[2], vel.vec[3]);
    target_vel = vel;
}

void BldcsDriver::pollFeedback()
{
    uint32_t response_id;
    uint8_t response[8];
    uint8_t response_len;
    const uint32_t now = HAL_GetTick();


    for (uint8_t frames_read = 0;
         frames_read < 8 && can->read(&response_id, response, &response_len); frames_read++)
    {
        uint8_t motor_addr = (response_id >> 7) & 0x0F;
        uint8_t register_addr = response_id & 0x7F;
        if (motor_addr < 1 || motor_addr > 4)
        {
            continue;
        }
        const uint8_t offset = motor_addr - 1;
        if (register_addr == SUPPLY_VOLTAGE_R && response_len == sizeof(float))
        {
            float voltage;
            std::memcpy(&voltage, response, sizeof(voltage));
            can_battery_voltage = voltage;
            can_drive_voltage[offset] = voltage;
            can_drive_status_ms[offset][0] = HAL_GetTick();
            received_feedback_mask |= 1U << offset;
        }
        else if (register_addr == SHAFT_FEEDBACK_R && response_len == 2 * sizeof(float))
        {
            std::memcpy(&current_vel.vec[offset], &response[0], sizeof(float));
            std::memcpy(&current_pos.vec[offset], &response[4], sizeof(float));
            can_drive_velocity[offset] = current_vel.vec[offset];
            can_drive_position[offset] = current_pos.vec[offset];
            received_feedback_mask |= 1U << offset;
            position_feedback_mask |= 1U << offset;
        }
        else if ((register_addr == PCB_TEMPERATURE_R || register_addr == MOTOR_TEMPERATURE_R) &&
                 response_len == sizeof(float))
        {
            float temperature;
            std::memcpy(&temperature, response, sizeof(temperature));
            if (register_addr == PCB_TEMPERATURE_R)
            {
                can_driver_pcb_temperature[offset] = temperature;
                can_drive_status_ms[offset][1] = HAL_GetTick();
            }
            else
            {
                can_motor_temperature[offset] = temperature;
                can_drive_status_ms[offset][2] = HAL_GetTick();
            }
        }
        else
        {
            continue;
        }
        last_feedback_ms[offset] = now;
        can_drive_connected[offset] = true;
    }
    bldc_monitor_feedback_mask = position_feedback_mask;
    for (uint8_t drive = 0; drive < 4; ++drive)
    {
        if (now - last_feedback_ms[drive] >= feedback_timeout_ms)
            can_drive_connected[drive] = false;
        bldc_monitor_drive_feedback[drive] = (position_feedback_mask >> drive) & 1U;
    }
}

void BldcsDriver::updateDriveLeds()
{
    constexpr uint32_t flash_ms = 100;
    constexpr uint32_t cycle_ms = 5 * flash_ms + 1000;
    const uint32_t phase = HAL_GetTick() % cycle_ms;
    const bool flash_on = phase < 5 * flash_ms && (phase / flash_ms) % 2 == 0;
    for (unsigned drive = 0; drive < 4; ++drive)
    {
        const bool hot = can_motor_temperature[drive] > drivers::gpio::drive_overheat_c ||
                         can_driver_pcb_temperature[drive] > drivers::gpio::drive_overheat_c;
        drivers::out_pins[feedback_leds[drive]].write(can_drive_connected[drive] && (!hot || flash_on));
    }
}

bool BldcsDriver::getFeedback(BldcsVec *velocity, BldcsVec *angle, uint8_t *received_mask)
{
    if (velocity == nullptr || angle == nullptr || received_mask == nullptr)
    {
        return false;
    }

    *velocity = current_vel;
    *angle = current_pos;
    *received_mask = received_feedback_mask;
    return true;
}

void BldcsDriver::getDriveVel(BldcsVec *vel)
{
    *vel = current_vel;
    kdebug("getDriveVel: %f %f %f %f", vel->vec[0], vel->vec[1], vel->vec[2], vel->vec[3]);
}

bool BldcsDriver::getDrivePosition(BldcsVec *position, uint8_t *received_mask)
{
    if (position == nullptr || received_mask == nullptr)
    {
        return false;
    }

    *position = current_pos;
    *received_mask = position_feedback_mask;
    if (*received_mask != 0x0F)
    {
        return false;
    }

    position_feedback_mask = 0;
    return true;
}

bool BldcsDriver::setDribblerVel(float vel)
{
    if (devices::battery_dev.is_stopped()) vel = 0.0f;
    kdebug("setDribblerVel: %f", vel);

    union
    {
        float value;
        uint8_t buffer[4];
    } target_speed;
    target_speed.value = vel;
    
    drivers::out_pins[drivers::LED_DRV5].write(true);

    return motorWrite(7, TARGET_RW, target_speed.buffer, 4);
}

void BldcsDriver::getDribblerVel(float *vel)
{
    *vel = 0;

    kdebug("getDribblerVel: %f", *vel);
}

}  // namespace devices::bldc
