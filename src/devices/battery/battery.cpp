#include "battery.hpp"

#include <algorithm>

#include "devices/bldc/bldc.hpp"
#include "kernel/kernel.hpp"
#include "stm32f4xx_hal.h"

namespace devices::battery
{

// The median of the drives' fresh readings: one drive with a wrong ADC moves it neither way
bool BatteryMonitor::fresh_voltage(uint32_t now_ms, float *voltage)
{
    float values[4];
    uint8_t count = 0;
    for (uint8_t drive = 0; drive < 4; ++drive)
    {
        const uint32_t reported_ms = can_drive_status_ms[drive][0];
        const float value = can_drive_voltage[drive];
        if (reported_ms != 0 && now_ms - reported_ms <= kMaxAge_ms && value >= kMinPlausibleVoltage &&
            value <= kMaxPlausibleVoltage)
        {
            values[count++] = value;
        }
    }
    if (count == 0)
    {
        return false;
    }
    std::sort(values, values + count);
    *voltage = count % 2 ? values[count / 2] : (values[count / 2 - 1] + values[count / 2]) / 2;
    return true;
}

void BatteryMonitor::update()
{
    const uint32_t now_ms = HAL_GetTick();
    const uint32_t dt_ms = now_ms - m_last_update_ms;
    m_last_update_ms = now_ms;

    float raw;
    if (!fresh_voltage(now_ms, &raw))
    {
        // Nothing to judge by (drives off or not on the bus): no warning and no power off, but a stop stays
        m_has_voltage = false;
        if (m_state < BatteryState::STOPPED)
        {
            m_state = BatteryState::UNKNOWN;
        }
        return;
    }

    if (!m_has_voltage)
    {
        m_voltage = raw;
        m_has_voltage = true;
        m_above_warning_ms = now_ms;
        m_above_stop_ms = now_ms;
        m_above_power_off_ms = now_ms;
    }
    else
    {
        const float dt_s = dt_ms * 0.001f;
        m_voltage += (raw - m_voltage) * dt_s / (kFilterTau_s + dt_s);
    }

    switch (m_state)
    {
        case BatteryState::POWER_OFF:
            return;

        case BatteryState::STOPPED:  // latched: the voltage rebounds once the load is off
            if (m_voltage >= kPowerOffVoltage)
            {
                m_above_power_off_ms = now_ms;
            }
            if (now_ms - m_above_power_off_ms >= kPowerOffDelay_ms)
            {
                m_state = BatteryState::POWER_OFF;
                kwarning("Battery %.2f V below %.1f V for %.0f s: power off", m_voltage, kPowerOffVoltage,
                         kPowerOffDelay_ms / 1000.0f);
            }
            return;

        default:
            break;
    }

    if (m_voltage >= kStopVoltage)
    {
        m_above_stop_ms = now_ms;
    }
    if (m_voltage >= kWarningVoltage)
    {
        m_above_warning_ms = now_ms;
    }

    if (now_ms - m_above_stop_ms >= kStopDelay_ms)
    {
        m_state = BatteryState::STOPPED;
        m_above_power_off_ms = now_ms;
        kwarning("Battery %.2f V below %.1f V for %.0f s: the robot stops until a reset", m_voltage, kStopVoltage,
                 kStopDelay_ms / 1000.0f);
    }
    else if (m_state == BatteryState::WARNING)
    {
        if (m_voltage > kWarningVoltage + kWarningHysteresis)
        {
            m_state = BatteryState::OK;
        }
    }
    else if (now_ms - m_above_warning_ms >= kWarningDelay_ms)
    {
        m_state = BatteryState::WARNING;
        kwarning("Battery low: %.2f V", m_voltage);
    }
    else
    {
        m_state = BatteryState::OK;
    }
}

bool BatteryMonitor::voltage(float *voltage) const
{
    if (!m_has_voltage)
    {
        return false;
    }
    *voltage = m_voltage;
    return true;
}

bool BatteryMonitor::power_off_countdown(uint32_t *remaining_ms) const
{
    if (m_state != BatteryState::STOPPED || !m_has_voltage || m_voltage >= kPowerOffVoltage)
    {
        return false;
    }
    const uint32_t elapsed_ms = m_last_update_ms - m_above_power_off_ms;
    *remaining_ms = elapsed_ms < kPowerOffDelay_ms ? kPowerOffDelay_ms - elapsed_ms : 0;
    return true;
}

}  // namespace devices::battery
