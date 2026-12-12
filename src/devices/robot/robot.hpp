#pragma once

#include <map>

#include "devices/battery/battery.hpp"
#include "devices/bldc/bldc.hpp"
#include "devices/chassis/chassis.hpp"
#include "devices/imu/imu.hpp"
#include "devices/kicker/kicker.hpp"
#include "devices/odom/odom.hpp"

#include <map>

namespace devices::robot
{

// The SSL team, for the RPi to find the robot in SSL vision. Not kept over resets: the RPi gives it (its .env), the
// third button (SELECT, a short press in PLAY) toggles it and the RPi takes it. The values go over the UART as they are
// (fb4-runner: vision_receiver.Team)
enum Team : uint8_t
{
    TEAM_BLUE = 1,
    TEAM_YELLOW = 2,
    NO_TEAM = 0xFF,  // not known yet; anything else that isn't blue or yellow too
};

enum MODES
{
    PLAY = 0,
    TEST = 1,
};

enum CANFuocoRegisterMap
{
    ANGLE_B = 1,
    ANGLE_K = 2,
};

enum LinearControlMode
{
    VELOCITY_LOCAL,
    VELOCITY_GLOBAL,
    COORDINATE,
};

enum AngleControlMode
{
    ANGLEVEL,
    ANGLEPOS,
};

enum KickerMode
{
    DISABLED = 0b000,
    KICK_FRONT = 0b100,
    KICK_UP = 0b101,
    AUTOKICK_FRONT = 0b110,
    AUTOKICK_UP = 0b111,
    AUTOKICK_MOMENTUM = 0b1000,
};

struct RobotConfig
{
    devices::odom::Odometer &odom_dev;
    devices::chassis::Chassis &chassis_drv;
    devices::bldc::BldcsDriver &bldcs_drv;
    devices::imu::BNO055 &bno055_drv;
    devices::kicker::Kicker &kicker_drv;
    devices::battery::BatteryMonitor &battery_dev;
};

struct RobotSettings
{
    float dribbler_setting_to_vel;
    float kicker_setting_to_voltage;
    float angle_k;
    float angle_b;

    float max_linear_vel;
    float max_linear_accel;
    float max_angular_vel;
    float max_angular_accel;

    uint8_t robot_id;

    uint8_t signature;
};

uint8_t calculate_signature(RobotSettings config);

struct Robot : RobotSettings, RobotConfig
{
    Robot(RobotSettings &settings, RobotConfig &config);

    LinearControlMode linear_mode;
    AngleControlMode angle_mode;

    devices::chassis::StateVector vel_local_output;
    devices::chassis::StateVector vel_local_output_smoothed;

    devices::chassis::StateVector vel_global_target;
    devices::chassis::StateVector pos_global_target;

    devices::chassis::StateVector vel_global_current;
    devices::chassis::StateVector pos_global_current;

    size_t next_waypoint;
    struct Waypoint
    {
        devices::chassis::StateVector vel;
        devices::chassis::StateVector pos;
    };
    Waypoint waypoints[16];

    KickerMode kicker_mode;
    float kicker_voltage;  // [V] capacitor target, 0 - don't charge
    uint8_t dribbler_setting;
    bool dribbler_update = true;
    uint8_t last_dribbler_setting = 0;
    // act() has applied the battery stop (battery_dev.is_stopped()): the dribbler is stopped, commands no
    // longer keep the robot from going idle
    bool battery_stopped = false;

    uint8_t team = NO_TEAM;  // Team
    void toggle_team();

    uint32_t nonidle_timer;
    // Angular commands below these keep the robot idle, so heading-hold jitter doesn't wake it
    static constexpr float kNonidleAngularVel = 0.05;   // rad/s
    static constexpr float kNonidleAngularDpos = 0.05;  // rad
    bool is_idle;

    void update_nonidle_timer();

    void set_target_local_linear_vel(float vel_x, float vel_y, bool is_velocity_local = false);
    void set_target_angular_vel(float vel_theta);
    void set_target_angular_dpos(float dpos_theta);

    void set_max_linear_vel(float max_vel);
    void set_max_linear_accel(float max_accel);
    void set_max_angular_vel(float max_vel);
    void set_max_angular_accel(float max_accel);

    void set_dribbler_setting(uint8_t setting);
    void set_kicker_voltage(float voltage);
    void set_kicker_setting(uint8_t setting);
    void set_kicker_mode(KickerMode mode);

    bool control_locked() const { return control_locked_; }
    void set_control_locked(bool locked);
    void clear_commands();
    int direction_test = -1;  // Negative while the direction test is stopped.
    uint8_t test_dribbler = 0;
    bool test_kicker = false;
    uint8_t test_voltage = 0;
    KickerMode test_kick = DISABLED;

    void inc_id();
    void dec_id();

    void init();
    void init(RobotSettings &settings);
    void sense();
    void plan();
    void act();

    uint8_t play_mode;

    enum class SquareStatus { Idle, Running, Done, NoImu, NoFeedback, Timeout };
    SquareStatus square_status = SquareStatus::Idle;
    uint32_t square_started_ms = 0;
    uint32_t last_wheel_update_ms = 0;
    bool wheel_feedback_seen = false;
    uint8_t square_side;
    devices::chassis::StateVector square_start;
    float square_heading;
    bool square_turning;
    bool imu_heading_valid;

    void start_square_test();
    void update_square_test();
    void stop_square_test(SquareStatus status);

    void nrfm_callback(uint32_t m_id, uint8_t *buf, size_t len);
    std::map<CANFuocoRegisterMap, uint8_t *> CANFuocoRegisterMapNames;

  private:
    volatile bool control_locked_ = false;
};

}  // namespace devices::robot
