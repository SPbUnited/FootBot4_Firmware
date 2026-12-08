#include "devices/robot/robot.hpp"
#include <cassert>
#include <cmath>
#include <cstdio>
int main() {
    using namespace devices;
    odom::Odometer odom;
    chassis::Chassis chassis;
    bldc::BldcsDriver bldc;
    imu::BNO055 imu;
    kicker::Kicker kicker;
    battery::BatteryMonitor battery;
    robot::RobotSettings settings{};
    settings.max_linear_vel = settings.max_angular_vel = 10;
    settings.max_linear_accel = settings.max_angular_accel = 100;
    settings.dribbler_setting_to_vel = 1;
    robot::RobotConfig config{odom, chassis, bldc, imu, kicker, battery};
    robot::Robot r(settings, config);
    r.pos_global_current = {};
    r.clear_commands();
    r.set_target_local_linear_vel(1, 0, true);
    r.set_target_angular_vel(1);
    r.set_dribbler_setting(5);
    r.plan(); r.act();
    assert(chassis.output.x == 1 && bldc.dribbler == 5);
    r.set_control_locked(true);
    assert(r.control_locked() && bldc.dribbler == 0 && kicker.stops == 1);
    r.set_target_local_linear_vel(9, 9, true);
    r.set_target_angular_dpos(3);
    r.set_dribbler_setting(9); r.set_kicker_setting(9); r.set_kicker_mode(robot::KICK_FRONT);
    assert(r.vel_global_target.x == 0 && r.kicker_voltage == 0 && r.kicker_mode == robot::DISABLED);
    // Even a source writing public targets directly cannot bypass act() while locked.
    r.vel_local_output = {9, 9, 9}; r.vel_local_output_smoothed = {9, 9, 9};
    r.dribbler_setting = 9; r.kicker_mode = robot::KICK_FRONT;
    r.act();
    assert(chassis.output.x == 0 && chassis.output.theta == 0 && bldc.dribbler == 0);
    r.test_dribbler = 2;
    r.act();
    assert(bldc.dribbler == 2);
    r.test_dribbler = 0;
    r.act();
    assert(bldc.dribbler == 0);
    r.direction_test = 90;
    r.plan(); r.act();
    assert(std::fabs(chassis.output.x) < 1e-5 && chassis.output.y == 1 && chassis.output.theta == 0);
    r.direction_test = -1;
    r.plan(); r.act();
    assert(chassis.output.y == 0);
    r.set_control_locked(false);
    assert(!r.control_locked());
    r.plan(); r.act();
    assert(chassis.output.x == 0 && chassis.output.theta == 0);
    r.set_target_local_linear_vel(1, 0, true); r.plan(); r.act();
    assert(chassis.output.x == 1);
    // Battery stop: nothing moves, whatever the RPi or a menu test asks
    battery.s = battery::BatteryState::STOPPED;
    r.set_target_local_linear_vel(1, 0, true); r.set_dribbler_setting(5); r.plan(); r.act();
    assert(chassis.output.x == 0 && bldc.dribbler == 0 && r.kicker_voltage == 0);
    std::puts("robot lock tests passed (mock devices)");
}
