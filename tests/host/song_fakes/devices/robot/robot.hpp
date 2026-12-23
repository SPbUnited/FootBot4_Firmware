#pragma once
#include <stddef.h>
#include <stdint.h>
namespace devices::robot
{
enum KickerMode { DISABLED = 0, KICK_FRONT = 4 };
struct FakeBldcs { void motorWrite(uint8_t, uint8_t, uint8_t *, uint8_t) {} };
// Records what the decoder commands
struct Robot
{
    uint8_t robot_id = 0;
    float max_linear_vel = 1, max_angular_vel = 1;
    bool locked = false;
    int velocity_commands = 0;
    uint8_t kicker_setting = 99, dribbler_setting = 0;
    KickerMode kicker_mode = KICK_FRONT;
    FakeBldcs bldcs_drv;
    bool control_locked() const { return locked; }
    void set_target_local_linear_vel(float, float, bool) { velocity_commands++; }
    void set_target_angular_dpos(float) {}
    void set_target_angular_vel(float) {}
    void set_kicker_setting(uint8_t s) { kicker_setting = s; }
    void set_kicker_mode(KickerMode m) { kicker_mode = m; }
    void set_dribbler_setting(uint8_t s) { dribbler_setting = s; }
    void nrfm_callback(uint32_t, uint8_t *, size_t) {}
};
}  // namespace devices::robot
