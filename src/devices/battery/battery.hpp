#pragma once

#include <inttypes.h>

namespace devices::battery
{

// The battery voltage is what the wheel drives measure on their supply (SUPPLY_VOLTAGE_R over CAN): the board
// has no ADC on the battery. 6S LiPo: 25.2 V full, 3.3 V/cell = 19.8 V empty (0 % in PAcmaCS serviz).
// The drives measure it under the robot's own load, so it sags while driving, kicking and dribbling and
// rebounds at standstill: the voltage is low-pass filtered and has to stay low for a while.
// Four modes as the voltage falls: normal, warning (plays on), stopped (until a reset), power off.

// [V] low battery warning on the screen: 3.5 V/cell under load, about a fifth of the charge left
constexpr float kWarningVoltage = 21.0f;
// [V] the warning goes away above kWarningVoltage + this: at standstill the voltage rebounds by ~0.5 V
constexpr float kWarningHysteresis = 0.5f;
// [ms] the filtered voltage below kWarningVoltage this long shows the warning
constexpr uint32_t kWarningDelay_ms = 2000;
// [V] the robot stops for good: 3.3 V/cell under load, the LiPo is empty
constexpr float kStopVoltage = 19.8f;
// [ms] the filtered voltage below kStopVoltage this long stops the robot, so a sag doesn't
constexpr uint32_t kStopDelay_ms = 5000;
// [V] the stopped robot powers itself off: 3.2 V/cell without the drive load (the RPi and the electronics still
// drain the battery, ~0.5 A), deeper discharge damages the cells
constexpr float kPowerOffVoltage = 19.2f;
// [ms] the filtered voltage below kPowerOffVoltage this long, counted from the stop at the earliest: by then the
// wheels have stopped and the voltage has rebounded, so a sag under load doesn't power the robot off
constexpr uint32_t kPowerOffDelay_ms = 10000;
// [s] time constant of the voltage filter: a kick or a 0.5 s acceleration moves it by a fraction of the sag
constexpr float kFilterTau_s = 2.0f;
// [ms] older readings are from a drive that is off or not on the bus (as kDriveStatusMaxAge_ms of the status
// frame); the drives report several times a second
constexpr uint32_t kMaxAge_ms = 2000;
// [V] readings outside are not a battery (a drive's garbage), they are skipped
constexpr float kMinPlausibleVoltage = 5.0f;
constexpr float kMaxPlausibleVoltage = 40.0f;

// In the order of the falling voltage: a state is never left for a lower one except WARNING -> OK
enum class BatteryState : uint8_t
{
    UNKNOWN,    // no fresh voltage from any drive
    OK,
    WARNING,    // the warning on the screen, the robot plays on
    STOPPED,    // until a reset: nothing moves, the kicker discharges; the voltage would rebound once stopped
    POWER_OFF,  // the STM32 releases its power latch as the power button does: the whole robot, the RPi too
};

class BatteryMonitor
{
  private:
    BatteryState m_state = BatteryState::UNKNOWN;
    float m_voltage = 0;  // [V] filtered, valid when m_has_voltage
    bool m_has_voltage = false;
    uint32_t m_last_update_ms = 0;
    uint32_t m_above_warning_ms = 0;    // HAL_GetTick() when the voltage was last at/above kWarningVoltage
    uint32_t m_above_stop_ms = 0;       // ... at/above kStopVoltage
    uint32_t m_above_power_off_ms = 0;  // ... at/above kPowerOffVoltage, or of the stop

    static bool fresh_voltage(uint32_t now_ms, float *voltage);

  public:
    BatteryMonitor() {}

    /** Takes the drives' latest readings; every main loop cycle. */
    void update();

    BatteryState state() const
    {
        return m_state;
    }
    /** STOPPED or POWER_OFF: nothing may move. */
    bool is_stopped() const
    {
        return m_state >= BatteryState::STOPPED;
    }
    /** Filtered battery voltage [V]; false when no drive has reported it lately. */
    bool voltage(float *voltage) const;
    /** Stopped and below kPowerOffVoltage: true, with the time left until the power off [ms]. */
    bool power_off_countdown(uint32_t *remaining_ms) const;
};

}  // namespace devices::battery
