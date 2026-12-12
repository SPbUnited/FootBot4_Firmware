#include "robot.hpp"

#include "devices/device_manager.hpp"
#include "kernel/kernel.hpp"
#include "math.hpp"


namespace devices::robot
{

Robot::Robot(RobotSettings &settings, RobotConfig &config) : RobotSettings(settings), RobotConfig(config)
{
    play_mode = PLAY;
    square_side = 0;
    square_turning = false;
    imu_heading_valid = false;
    CANFuocoRegisterMapNames = std::map<CANFuocoRegisterMap, uint8_t *>{
        {ANGLE_K, reinterpret_cast<uint8_t *>(&this->angle_k)},
        {ANGLE_B, reinterpret_cast<uint8_t *>(&this->angle_b)},
    };
}

uint8_t calculate_signature(RobotSettings config)
{
    uint8_t signature = 0;
    uint8_t *data = reinterpret_cast<uint8_t *>(&config);

    for (size_t i = 0; i < sizeof(RobotSettings) - 2; i++)
    {
        signature ^= data[i];
    }

    return signature;
}

void Robot::update_nonidle_timer()
{
    if (battery_stopped)
    {
        return;  // the RPi's commands don't move the robot any more: it goes idle (no torque) 10 s after the stop
    }
    nonidle_timer = drivers::system_clock::micros();
}

void Robot::set_target_local_linear_vel(float vel_local_x, float vel_local_y,
                                        bool is_velocity_local)
{
    if (control_locked_) return;
    if (vel_local_x != 0.0 || vel_local_y != 0.0)
    {
        update_nonidle_timer();
    }

    linear_mode = is_velocity_local ? VELOCITY_LOCAL : VELOCITY_GLOBAL;

    if (linear_mode == VELOCITY_LOCAL)
    {
        vel_global_target.x = vel_local_x;
        vel_global_target.y = vel_local_y;
    }
    else
    {
        devices::chassis::StateVector vel_global_target_lin =
            odom_dev.rotate({vel_local_x, vel_local_y, 0}, pos_global_current.theta);

        vel_global_target.x = vel_global_target_lin.x;
        vel_global_target.y = vel_global_target_lin.y;
    }

    kverbose(
        "set_target_local_linear_vel(vel_local_x = %f, vel_local_y = %f): vel_global_target.x = "
        "%f, "
        "vel_global_target.y = %f",
        vel_local_x, vel_local_y, vel_global_target.x, vel_global_target.y);
}

void Robot::set_target_angular_vel(float vel_theta)
{
    if (control_locked_) return;
    if (fabs(vel_theta) > kNonidleAngularVel)
    {
        update_nonidle_timer();
    }

    angle_mode = ANGLEVEL;

    vel_global_target.theta = vel_theta;

    kverbose("set_target_angular_vel(vel_theta = %f): vel_global_target.theta = %f", vel_theta,
             vel_global_target.theta);
}

void Robot::set_target_angular_dpos(float dpos_theta)
{
    if (control_locked_) return;
    if (fabs(dpos_theta) > kNonidleAngularDpos)
    {
        update_nonidle_timer();
    }

    vel_global_target.theta = 0;
    // Zero means "keep the heading": commands repeat every cycle, so re-latching the target to
    // the current heading would let it drift. The heading is latched when angle control starts.
    if (angle_mode != ANGLEPOS || dpos_theta != 0)
    {
        pos_global_target.theta = pos_global_current.theta + dpos_theta;
    }

    angle_mode = ANGLEPOS;

    kverbose("set_target_angular_dpos(dpos_theta = %f): pos_global_target.theta = %f", dpos_theta,
             pos_global_target.theta);
}

void Robot::set_max_linear_vel(float max_vel)
{
    this->max_linear_vel = max_vel;

    kverbose("set_max_linear_vel(max_vel = %f)", max_vel);
}

void Robot::set_max_linear_accel(float max_accel)
{
    this->max_linear_accel = max_accel;

    kverbose("set_max_linear_accel(max_accel = %f)", max_accel);
}

void Robot::set_dribbler_setting(uint8_t setting)
{
    if (control_locked_) return;
    if (dribbler_setting == setting)
    {
        return;
    }

    dribbler_setting = setting;
    dribbler_update = true;

    kverbose("set_dribbler_setting(setting = %d): dribbler_setting = %d", setting,
             dribbler_setting);
}

void Robot::set_kicker_voltage(float voltage)
{
    kicker_voltage = MIN(MAX(voltage, 0.0f), kicker::MAX_VOLTAGE);

    kverbose("set_kicker_voltage(voltage = %f): kicker_voltage = %f", voltage, kicker_voltage);
}

// Level of the radio protocol: 0 - don't charge, 1..15 - MIN_SETTING_VOLTAGE..MAX_VOLTAGE
void Robot::set_kicker_setting(uint8_t setting)
{
    if (control_locked_) return;
    if (setting == 0)
    {
        set_kicker_voltage(0);
        return;
    }
    set_kicker_voltage(kicker::MIN_SETTING_VOLTAGE + (MIN(setting, 15) - 1) / (15.0f - 1) *
                                                        (kicker::MAX_VOLTAGE - kicker::MIN_SETTING_VOLTAGE));
}

void Robot::set_kicker_mode(KickerMode mode)
{
    if (control_locked_) return;
    kicker_mode = mode;

    kverbose("set_kicker_mode(mode = %d): kicker_mode = %d", mode, kicker_mode);
}

void Robot::inc_id()
{
    robot_id++;  // no id (0xFF) wraps to 0
    robot_id %= 16;
    kverbose("inc_id(): robot_id = %d", robot_id);
}

void Robot::dec_id()
{
    robot_id = robot_id < 16 ? (robot_id + 15) % 16 : 15;  // from no id (0xFF) to the last one
    kverbose("dec_id(): robot_id = %d", robot_id);
}

void Robot::toggle_team()
{
    team = team == TEAM_YELLOW ? TEAM_BLUE : TEAM_YELLOW;  // no team yet: yellow, the RPi's default
    kinfo("Team -> %s with the button", team == TEAM_BLUE ? "blue" : "yellow");
}

void Robot::init() {}

void Robot::init(RobotSettings &settings)
{
    static_cast<RobotSettings &>(*this) = settings;

    sense();
    pos_global_target.theta = pos_global_current.theta;
    vel_local_output_smoothed = {0, 0, 0};
}

void Robot::sense()
{
    chassis_drv.getVel(&vel_global_current);
    devices::chassis::StateVector local_position_delta{};
    bool has_position_delta = chassis_drv.getPositionDelta(&local_position_delta);

    float heading = odom_dev.state.theta;
    imu_heading_valid = bno055_drv.get_angles();
    if (imu_heading_valid)
    {
        heading = -bno055_drv.euler.yaw;
    }
    if (has_position_delta)
    {
        wheel_feedback_seen = true;
        last_wheel_update_ms = HAL_GetTick();
        odom_dev.updateLocalDelta(local_position_delta, heading);
    }
    else
    {
        odom_dev.state.theta = heading;
        odom_dev.thetaAntiWindup();
    }

    odom_dev.getState(&pos_global_current);
    // kicker_drv.get_voltage();

    battery_dev.update();
}

namespace
{
constexpr uint32_t square_feedback_timeout_ms = 500;
constexpr uint32_t square_timeout_ms = 20000;
}

void Robot::start_square_test()
{
    if (!control_locked_ || square_status == SquareStatus::Running)
        return;

    if (!imu_heading_valid)
    {
        square_status = SquareStatus::NoImu;
        return;
    }

    const uint32_t now = HAL_GetTick();
    if (!wheel_feedback_seen || now - last_wheel_update_ms >= square_feedback_timeout_ms)
    {
        square_status = SquareStatus::NoFeedback;
        return;
    }

    square_side = 0;
    square_status = SquareStatus::Running;
    square_started_ms = now;
    linear_mode = VELOCITY_GLOBAL;
    angle_mode = ANGLEPOS;
    square_heading = pos_global_current.theta;
    pos_global_target.theta = square_heading;
    square_start = pos_global_current;
    square_turning = false;
    vel_global_target = {0.35f * cos(square_heading), 0.35f * sin(square_heading), 0.0f};
    update_nonidle_timer();
    kinfo("Square test started: side=0.25m, sides=4");
}

void Robot::stop_square_test(SquareStatus status)
{
    square_status = status;
    clear_commands();
}

void Robot::update_square_test()
{
    if (square_status != SquareStatus::Running)
    {
        return;
    }

    if (!imu_heading_valid)
    {
        stop_square_test(SquareStatus::NoImu);
        return;
    }

    const uint32_t now = HAL_GetTick();
    if (now - last_wheel_update_ms >= square_feedback_timeout_ms)
    {
        stop_square_test(SquareStatus::NoFeedback);
        return;
    }
    if (now - square_started_ms >= square_timeout_ms)
    {
        stop_square_test(SquareStatus::Timeout);
        return;
    }

    if (square_turning)
    {
        float angle_error = pos_global_target.theta - pos_global_current.theta;
        while (angle_error > M_PI)
        {
            angle_error -= 2.0f * M_PI;
        }
        while (angle_error < -M_PI)
        {
            angle_error += 2.0f * M_PI;
        }
        if (fabs(angle_error) > 0.05f)
        {
            return;
        }

        square_turning = false;
        square_start = pos_global_current;
        vel_global_target = {0.35f * cos(square_heading), 0.35f * sin(square_heading), 0.0f};
        return;
    }

    float dx = pos_global_current.x - square_start.x;
    float dy = pos_global_current.y - square_start.y;
    float distance = dx * cos(square_heading) + dy * sin(square_heading);
    if (distance < 0.25f)
    {
        return;
    }

    square_side++;
    vel_global_target = {0.0f, 0.0f, 0.0f};
    if (square_side >= 4)
    {
        stop_square_test(SquareStatus::Done);
        kinfo("Square test complete");
        return;
    }

    square_turning = true;
    square_heading += static_cast<float>(M_PI) / 2.0f;
    pos_global_target.theta = square_heading;
    kinfo("Square test: side %u/4 complete", square_side);
}

void Robot::plan()
{
    update_square_test();

    if (linear_mode == VELOCITY_GLOBAL)
    {
        vel_local_output.x = vel_global_target.x;
        vel_local_output.y = vel_global_target.y;

        vel_local_output = odom_dev.rotate(vel_local_output, -pos_global_current.theta);
    }
    else if (linear_mode == VELOCITY_LOCAL)
    {
        vel_local_output.x = vel_global_target.x;
        vel_local_output.y = vel_global_target.y;
    }
    else if (linear_mode == COORDINATE)
    {
        // TODO position control
    }

    if (angle_mode == ANGLEVEL)
    {
        // Just keep current target_vel
        vel_local_output.theta = vel_global_target.theta;
        // pos_global_target.theta = pos_global_target.theta

        // if (pos_global_target.theta - pos_global_current.theta > M_PI * 0.8)
        // {
        //     pos_global_target.theta = pos_global_current.theta + M_PI * 0.8;
        // }
        // else if (pos_global_target.theta - pos_global_current.theta < -M_PI * 0.8)
        // {
        //     pos_global_target.theta = pos_global_current.theta - M_PI * 0.8;
        // }
    }
    else if (angle_mode == ANGLEPOS)
    {
        float error = pos_global_target.theta - pos_global_current.theta;
        while (error > M_PI)
        {
            error -= 2 * M_PI;
        }
        while (error < -M_PI)
        {
            error += 2 * M_PI;
        }
        vel_local_output.theta =
            error * (angle_b + sqrt(vel_local_output.x * vel_local_output.x +
                                     vel_local_output.y * vel_local_output.y) *
                                    angle_k);  // динамический коэф
    }

}

void Robot::clear_commands()
{
    linear_mode = VELOCITY_LOCAL;
    angle_mode = ANGLEVEL;
    vel_global_target = {0, 0, 0};
    pos_global_target = pos_global_current;
    vel_local_output = vel_local_output_smoothed = {0, 0, 0};
    next_waypoint = 0;
    for (auto &waypoint : waypoints) waypoint = {};
    dribbler_setting = 0;
    kicker_voltage = 0;
    kicker_mode = DISABLED;
    dribbler_update = true;
}

void Robot::set_control_locked(bool locked)
{
    if (control_locked_ == locked) return;
    // Keep outputs inhibited while clearing both software and hardware RX queues.
    control_locked_ = true;
    direction_test = -1;
    test_dribbler = 0;
    clear_commands();
    bldcs_drv.setDriveVel({{0, 0, 0, 0}});
    bldcs_drv.setDribblerVel(0);
    kicker_drv.stop();
    // No radio queue to drop: UART4 commands arriving while locked are refused by the setters
    control_locked_ = locked;
}

void Robot::act()
{
    const bool driving_test = control_locked_ && direction_test >= 0;
    if (driving_test)
    {
        const float angle = direction_test * (static_cast<float>(M_PI) / 180.0f);
        const float speed = 0.1f * max_linear_vel;
        vel_local_output = {speed * cosf(angle), speed * sinf(angle), 0};
    }
    else if (control_locked_ && square_status != SquareStatus::Running) clear_commands();
    if (battery_dev.is_stopped())
    {
        // Nothing moves until a reset: the wheels slow down at max_linear_accel as on a stop command, the
        // dribbler stops, the kicker discharges its capacitors. The RPi's commands and the menu tests still
        // arrive, this overrides them (and BldcsDriver zeroes every velocity target)
        vel_local_output = {0, 0, 0};
        kicker_voltage = 0;
        kicker_mode = DISABLED;
        battery_stopped = true;
    }

    float vel_abs =
        sqrt(vel_local_output.x * vel_local_output.x + vel_local_output.y * vel_local_output.y);
    if (vel_abs > max_linear_vel)
    {
        vel_local_output.x = vel_local_output.x / vel_abs * max_linear_vel;
        vel_local_output.y = vel_local_output.y / vel_abs * max_linear_vel;
    }

    if (fabs(vel_local_output.theta) > max_angular_vel)
    {
        vel_local_output.theta =
            vel_local_output.theta / fabs(vel_local_output.theta) * max_angular_vel;
    }

    vel_local_output_smoothed.x +=
        MIN(MAX((vel_local_output.x - vel_local_output_smoothed.x) / Ts_s, -max_linear_accel),
            max_linear_accel) *
        Ts_s;
    vel_local_output_smoothed.y +=
        MIN(MAX((vel_local_output.y - vel_local_output_smoothed.y) / Ts_s, -max_linear_accel),
            max_linear_accel) *
        Ts_s;
    vel_local_output_smoothed.theta +=
        MIN(MAX((vel_local_output.theta - vel_local_output_smoothed.theta) / Ts_s,
                -max_angular_accel),
            max_angular_accel) *
        Ts_s;

    chassis_drv.setVel(vel_local_output_smoothed, driving_test);

    const bool was_idle = is_idle;
    is_idle = drivers::system_clock::micros() - nonidle_timer > 10000000;
    if (is_idle != was_idle)
    {
        // The drives' limit at once: setting_broadcaster sends it only every 2 s (its round of 4 at 2 Hz)
        bldcs_drv.setDriveSettings(false, is_idle);
    }

    // Every cycle: in the menu BldcsDriver::motorWrite replaces it by the test speed
    const auto setting = control_locked_ ? test_dribbler : dribbler_setting;
    bldcs_drv.setDribblerVel(battery_stopped ? 0 : setting * dribbler_setting_to_vel);

    kicker_drv.update();

    // The power button, or the battery is flat (released every cycle: powered over the ST-Link, the STM32 stays on)
    if (!drivers::in_pins[drivers::BUTTON_TURN_OFF].read() ||
        battery_dev.state() == devices::battery::BatteryState::POWER_OFF)
    {
        drivers::bootstrap_drv.turn_off();
    }
}

// void setTargetDangle(float angle)
// {
//     robot_dev.set_target_angular_dpos(angle);
// }
// SHELL_EXPORT_CMD(SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_FUNC), setTargetDangle,
//                  setTargetDangle, set target angle);

void Robot::nrfm_callback(uint32_t m_id, uint8_t *buf, size_t len)
{
    CANFuocoRegisterMap id = static_cast<CANFuocoRegisterMap>(m_id);
    switch (id)
    {
        case CANFuocoRegisterMap::ANGLE_K:
        case CANFuocoRegisterMap::ANGLE_B:
            memcpy(CANFuocoRegisterMapNames.at(id), buf, len);
            break;
        
        default:
            break;
    }
}


}  // namespace devices::robot
