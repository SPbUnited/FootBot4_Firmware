#pragma once

#include <inttypes.h>
#include <cstring>

#include "drivers/gpio/gpio.hpp"
#include "drivers/uart/uart.hpp"
#include "half_float.h"
#include "math.hpp"

namespace devices::uart_control
{

struct UartControlConfig
{
    drivers::uart::UartDriver &uart_instance;
    drivers::gpio::GPIOOutputDriver &dts_led;
};

// Frame format (both directions): [SYNC 0xA5][payload][XOR checksum of SYNC+payload]
constexpr uint8_t kSyncByte = 0xA5;
constexpr uint8_t kNoRobotId = 0xFF;  // the id is not known yet: the RPi gives it, it is not kept over resets
constexpr uint8_t kMaxRobotId = 15;  // the id buttons wrap at 16

// RX payload: <5eB??BB = 5 half-floats + 1 byte + 2 bools + 2 bytes = 15 bytes (frame = 17 bytes)
#pragma pack(push, 1)
struct RxPacket
{
    uint16_t vel_x;
    uint16_t vel_y;
    uint16_t w;
    uint16_t dribbler;
    uint16_t kicker;  // [V] capacitor target 0..330, 0 - don't charge
    uint8_t kicker_mode;
    uint8_t angle_mode;
    uint8_t beep;
    uint8_t robot_id;  // kNoRobotId: no id (teleop over UART)
    uint8_t team;      // robot::Team; NO_TEAM (or anything not blue or yellow): the STM32 keeps its own
};
#pragma pack(pop)
static_assert(sizeof(RxPacket) == 15, "must match CMD_FMT in fb4-runner/src/protocol/uart.py");

// Settings frame RPi -> STM: [kSettingsSyncByte][SettingsPacket][XOR checksum of SYNC+payload],
// the STM32 fields of Coefficients (robot/control.proto); the RPi keeps them and repeats the frame.
// NaN or negative: the default (the value at boot). Not saved: a reset brings the defaults back
constexpr uint8_t kSettingsSyncByte = 0x5A;

// <8f = 32 bytes (frame = 34 bytes)
#pragma pack(push, 1)
struct SettingsPacket
{
    float angle_k;  // heading hold: w = error * (angle_b + angle_k * |v|)
    float angle_b;
    float max_linear_vel;
    float max_linear_accel;
    float max_angular_vel;
    float max_angular_accel;
    float wheel_vel_p;  // wheel motor velocity PID, sent to the BLDCs over CAN
    float wheel_vel_i;
};
#pragma pack(pop)
static_assert(sizeof(SettingsPacket) == 32, "must match SETTINGS_FMT in fb4-runner/src/protocol/uart.py");

// TX telemetry payload: <Be??B = 6 bytes (frame = 8 bytes)
#pragma pack(push, 1)
struct TxTelemetry
{
    uint8_t robot_id;
    uint16_t voltage;
    uint8_t ball_deep;
    uint8_t ball_front;
    uint8_t team;  // robot::Team
};
#pragma pack(pop)
static_assert(sizeof(TxTelemetry) == 6, "must match TEL_FMT in fb4-runner/src/protocol/uart.py");

// Status frame STM -> RPi, once a second: [kStatusSyncByte][TxStatus][XOR checksum of SYNC+payload]
constexpr uint8_t kStatusSyncByte = 0x5B;

// <12e = 24 bytes (frame = 26 bytes): for the wheel drives 1..4 as reported over CAN, NaN when a drive hasn't
// reported the value for kDriveStatusMaxAge_ms
#pragma pack(push, 1)
struct TxStatus
{
    struct
    {
        uint16_t supply_voltage;  // [V]
        uint16_t pcb_temp;        // [deg C] driver board
        uint16_t motor_temp;      // [deg C]
    } drives[4];
};
#pragma pack(pop)
static_assert(sizeof(TxStatus) == 24, "must match STATUS_FMT in fb4-runner/src/protocol/uart.py");

class UartControl : public UartControlConfig
{
  private:
    static constexpr uint32_t kRxFrameLen = 1 + sizeof(RxPacket) + 1;
    static constexpr uint32_t kSettingsFrameLen = 1 + sizeof(SettingsPacket) + 1;
    static constexpr uint32_t kTxFrameLen = 1 + sizeof(TxTelemetry) + 1;
    static constexpr uint32_t kStatusFrameLen = 1 + sizeof(TxStatus) + 1;
    static constexpr uint32_t kStatusPeriod_ms = 1000;
    // The drives report every value several times a second: older is a drive that is off or not on the bus
    static constexpr uint32_t kDriveStatusMaxAge_ms = 2000;
    static constexpr uint32_t kRxBufSize = 256;
    // Toggling on every frame (100 Hz) just looks dimly lit, so blink at ~5 Hz instead
    static constexpr uint32_t kLedTogglePackets = 10;
    // Stop the robot if no valid command arrived for this long
    static constexpr uint32_t kLinkTimeout_ms = 200;

    static uint32_t m_prevTime_ms;
    static uint32_t m_packetsReceived;
    static uint32_t m_packetsReceived_1s;

    static uint8_t m_rx_acc_buf[kRxBufSize];
    static uint32_t m_rx_acc_len;

    // Only the latest command matters, so keep one slot instead of a queue
    RxPacket m_last_pkt{};
    bool m_has_pkt = false;
    SettingsPacket m_settings_pkt{};
    bool m_has_settings = false;
    SettingsPacket m_defaults{};  // the values before the first settings frame
    bool m_defaults_saved = false;
    bool m_link_active = false;
    uint32_t m_lastStatus_ms = 0;

    // Robot id agreement with the RPi, see sync_robot_id()
    uint8_t m_known_id = kNoRobotId;  // robot_dev.robot_id as of the last check
    bool m_id_from_buttons = false;   // changed with the buttons, the RPi hasn't taken it yet
    // The same for the team, see sync_team()
    uint8_t m_known_team = 0xFF;          // robot_dev.team as of the last check
    bool m_team_from_button = false;      // toggled with the button, the RPi hasn't taken it yet

    void process_command(const RxPacket &pkt);
    void apply_settings(const SettingsPacket &pkt);
    static SettingsPacket current_settings();
    void sync_robot_id(uint8_t rpi_id);
    void sync_team(uint8_t rpi_team);
    void stop_robot();
    void send_status();

  public:
    volatile uint32_t m_lastPacketTime = 0;

    UartControl(UartControlConfig &uart_control_config);

    bool init();
    void recv_irq();
    int fetch();
    void send_telemetry();
};

}  // namespace devices::uart_control
