#include "screen.hpp"

#include <cstdio>
#include <cstring>

#include "apps/mainloop/mainloop.hpp"
#include "devices/device_manager.hpp"
#include "drivers/driver_manager.hpp"
#include "drivers/system_clock/system_clock.hpp"
#include "kernel/kernel.hpp"
#include "math.hpp"

#define display devices::oled_drv.display

namespace apps::screen
{

namespace
{
struct BootStatus
{
    BootState state = BootState::PENDING;
    uint8_t detail = 0;
};

BootStatus boot_status[static_cast<size_t>(BootComponent::COUNT)];
bool display_ready = false;
bool boot_report_active = false;
bool boot_complete = false;
uint32_t boot_report_started = 0;
constexpr uint32_t report_duration_us = 5000000;
constexpr uint8_t boot_page_count = 5;
uint8_t current_boot_page = 0;

uint8_t drive_count()
{
    uint8_t count = 0;
    uint8_t mask = boot_status[static_cast<size_t>(BootComponent::DRIVES)].detail;
    for (uint8_t index = 0; index < 4; ++index)
    {
        count += (mask >> index) & 1U;
    }
    return count;
}

void format_missing_drive_ids(uint8_t feedback_mask, char output[24])
{
    size_t length = 0;
    const char prefix[] = "MISS IDs:";
    for (size_t index = 0; index < sizeof(prefix) - 1; ++index)
    {
        output[length++] = prefix[index];
    }

    bool first = true;
    for (uint8_t index = 0; index < 4; ++index)
    {
        if ((feedback_mask & (1U << index)) != 0)
        {
            continue;
        }
        if (!first)
        {
            output[length++] = ',';
        }
        output[length++] = 'M';
        output[length++] = static_cast<char>('1' + index);
        first = false;
    }
    output[length] = '\0';
}

const char *state_text(BootComponent component)
{
    switch (boot_status[static_cast<size_t>(component)].state)
    {
        case BootState::OK:
            return "OK";
        case BootState::READY:
            return "READY";
        case BootState::WARNING:
            return "WARN";
        case BootState::FAILED:
            return "FAIL";
        default:
            return "WAIT";
    }
}

uint8_t warning_count()
{
    uint8_t warnings = 0;
    for (const BootStatus &status : boot_status)
    {
        if (status.state == BootState::WARNING || status.state == BootState::FAILED ||
            (boot_complete && status.state == BootState::PENDING))
        {
            warnings++;
        }
    }
    return warnings;
}

void render_boot_page(uint8_t page, uint32_t elapsed)
{
    if (!display_ready)
    {
        return;
    }

    display.clear();
    display.setCursor(0, 0);
    display.setTextSize(1);
    if (page == 0)
    {
        display.printf("BOOT %s WARN:%u\n", boot_complete ? "DONE" : "RUN", warning_count());
        display.printf("DRIVES %u/4 IMU %s\n", drive_count(), state_text(BootComponent::IMU));
        display.printf("OLED %s NRF %s\n", state_text(BootComponent::OLED),
                       state_text(BootComponent::RADIO));
        display.printf("CAN %s  I2C %s\n", state_text(BootComponent::CAN),
                       state_text(BootComponent::I2C));
    }
    else if (page == 1)
    {
        display.printf("MCU PERIPHERALS\n");
        display.printf("U1 %s U4 %s\n", state_text(BootComponent::IMU_UART),
                       state_text(BootComponent::LOG_UART));
        display.printf("SPI %s  ADC %s\n", state_text(BootComponent::SPI),
                       state_text(BootComponent::ANALOG_INPUT));
        display.printf("GPIO %s\n", state_text(BootComponent::GPIO));
    }
    else if (page == 2)
    {
        display.printf("ROBOT SUBSYSTEMS\n");
        display.printf("KICKER %s\n", state_text(BootComponent::KICKER));
        display.printf("CHASSIS %s\n", state_text(BootComponent::CHASSIS));
        display.printf("ODOMETER %s\n", state_text(BootComponent::ODOMETER));
    }
    else if (page == 3)
    {
        display.printf("BUS ERRORS\n");
        display.printf(
            "CAN %s %s\n", state_text(BootComponent::CAN),
            boot_status[static_cast<size_t>(BootComponent::CAN)].state == BootState::FAILED
                ? "HAL/filter/RX"
                : "");
        display.printf(
            "I2C %s %s\n", state_text(BootComponent::I2C),
            boot_status[static_cast<size_t>(BootComponent::I2C)].state == BootState::FAILED
                ? "HAL init"
                : "");
        display.printf("SPI %s U1 %s\n", state_text(BootComponent::SPI),
                       state_text(BootComponent::IMU_UART));
    }
    else
    {
        display.printf("DEVICE ERRORS\n");
        BootState imu_state = boot_status[static_cast<size_t>(BootComponent::IMU)].state;
        uint8_t imu_detail = boot_status[static_cast<size_t>(BootComponent::IMU)].detail;
        const char *imu_error = imu_detail == 1   ? "UART1 init"
                                : imu_detail == 2 ? "no UART reply"
                                : imu_detail == 3 ? "config/mode fail"
                                                  : "";
        display.printf("IMU %s %s\n", state_text(BootComponent::IMU),
                       imu_state == BootState::FAILED ? imu_error : "");
        uint8_t mask = boot_status[static_cast<size_t>(BootComponent::DRIVES)].detail;
        display.printf("DRIVES %u/4 mask:%X\n", drive_count(), mask);
        if (drive_count() < 4)
        {
            char missing_ids[24];
            format_missing_drive_ids(mask, missing_ids);
            display.printf("%s\n", missing_ids);
        }
        else
        {
            display.printf("NRF %s ADC %s\n", state_text(BootComponent::RADIO),
                           state_text(BootComponent::ANALOG_INPUT));
        }
    }

    display.setCursor(108, 0);
    display.printf("%u/%u", page + 1, boot_page_count);
    uint32_t remaining = elapsed >= report_duration_us ? 0 : report_duration_us - elapsed;
    int bar_width = static_cast<int>((remaining * 12U) / report_duration_us);
    display.rect(114, 25, 13, 7, true);
    display.rectFill(115, 26, bar_width, 5, true);
    display.flush();
}
// Text of the given scale centered horizontally; the 5x7 font advances 6 px per character
void print_centered(int y, uint8_t scale, const char *text)
{
    const int width = static_cast<int>(strlen(text)) * 6 * scale - scale;
    display.setTextSize(scale);
    display.setCursor((128 - width) / 2, y);
    display.printf("%s", text);
}

// Low battery over the main screen, blinking so that it is seen from across the field: the warning takes the
// right column every other second (the id stays), the stop and the power off take the whole screen
void draw_battery_warning(int right_x)
{
    using devices::battery::BatteryState;
    const BatteryState state = devices::battery_dev.state();
    float voltage = 0;
    const bool has_voltage = devices::battery_dev.voltage(&voltage);
    const uint32_t now_ms = HAL_GetTick();

    if (state == BatteryState::STOPPED || state == BatteryState::POWER_OFF)
    {
        const bool inverted = (now_ms / 500) % 2 == 0;
        const bool is_off = state == BatteryState::POWER_OFF;  // seen only when the latch keeps the power on
        uint32_t power_off_ms = 0;
        const bool counting = devices::battery_dev.power_off_countdown(&power_off_ms);
        char line[24];
        display.fill(inverted);
        display.setTextColor(!inverted);
        print_centered(1, 2, "LOW BAT");
        if (has_voltage)
        {
            snprintf(line, sizeof(line), "%s  %.1f V", is_off ? "OFF" : "STOPPED", voltage);
        }
        else
        {
            snprintf(line, sizeof(line), "%s", is_off ? "OFF" : "STOPPED");
        }
        print_centered(17, 1, line);
        if (is_off)
        {
            snprintf(line, sizeof(line), "POWER OFF");
        }
        else if (counting)
        {
            snprintf(line, sizeof(line), "POWER OFF IN %lu s", (power_off_ms + 999) / 1000);
        }
        else
        {
            snprintf(line, sizeof(line), "CHANGE BATTERY");
        }
        print_centered(25, 1, line);
        display.setTextColor(true);
        display.setTextSize(1);
        return;
    }
    if (state != BatteryState::WARNING || (now_ms / 1000) % 2 != 0)
    {
        return;
    }

    display.rectFill(right_x - 2, 0, 128 - (right_x - 2), 32, true);
    display.setTextColor(false);
    display.setTextSize(2);
    display.setCursor(right_x + 2, 1);
    display.printf("LOW");
    // An almost empty battery
    display.rect(right_x + 42, 2, 24, 12, false);
    display.rectFill(right_x + 66, 5, 3, 6, false);
    display.rectFill(right_x + 44, 4, 4, 8, false);
    display.setCursor(right_x + 2, 17);
    display.printf("%.1fV", voltage);
    display.setTextColor(true);
    display.setTextSize(1);
}
}  // namespace

void begin_boot_report(bool is_display_ready)
{
    display_ready = is_display_ready;
    boot_report_active = true;
    boot_complete = false;
    boot_report_started = drivers::system_clock::micros();
    for (BootStatus &status : boot_status)
    {
        status = {};
    }
    set_boot_status(BootComponent::OLED, display_ready ? BootState::OK : BootState::FAILED);
    current_boot_page = 0;
    render_boot_page(current_boot_page, 0);
}

void set_boot_status(BootComponent component, BootState state, uint8_t detail)
{
    if (component >= BootComponent::COUNT)
    {
        return;
    }
    BootStatus &status = boot_status[static_cast<size_t>(component)];
    status.state = state;
    status.detail = detail;
    render_boot_page(current_boot_page, drivers::system_clock::micros() - boot_report_started);
}

void finish_boot_report()
{
    boot_complete = true;
    boot_report_started = drivers::system_clock::micros();
    current_boot_page = 0;
    render_boot_page(current_boot_page, 0);
}

void screen()
{
    if (!display_ready)
    {
        return;
    }

    if (boot_report_active)
    {
        static bool previous_up = false;
        static bool previous_down = false;
        static bool previous_select = false;
        bool up = drivers::in_pins[drivers::BUTTON_ADDR_UP].read();
        bool down = drivers::in_pins[drivers::BUTTON_ADDR_DOWN].read();
        bool select = drivers::in_pins[drivers::BUTTON_SELECT].read();
        bool up_pressed = up && !previous_up;
        bool down_pressed = down && !previous_down;
        bool any_pressed = up_pressed || down_pressed || (select && !previous_select);

        previous_up = up;
        previous_down = down;
        previous_select = select;

        if (up_pressed)
        {
            current_boot_page = (current_boot_page + 1) % boot_page_count;
        }
        else if (down_pressed)
        {
            current_boot_page = (current_boot_page + boot_page_count - 1) % boot_page_count;
        }
        if (any_pressed)
        {
            boot_report_started = drivers::system_clock::micros();
        }

        uint32_t elapsed = drivers::system_clock::micros() - boot_report_started;
        if (elapsed < report_duration_us)
        {
            render_boot_page(current_boot_page, elapsed);
            return;
        }
        boot_report_active = false;
    }
    // static uint32_t last_click = 0;
    // static bool is_updating = true;

    static bool was_id_changed = false;

    static int counter = 0;
    // Robot id in the largest font that fits the 32 px height (5x7 font x4 = 20x28 px) on the left,
    // everything else in the default font in a column on the right
    constexpr int id_scale = 4;
    constexpr int right_x = 50;
    constexpr int line_h = 8;
    constexpr int version_field_width = 13;  // (128 - right_x) / 6 px per char

    int version_len = strlen(FIRMWARE_VERSION);
    char vbuf[version_field_width + 1] = {' '};

    // https://www.desmos.com/calculator/goy31sxinl
    int t2 = 10;
    int a = version_len > version_field_width ? version_len - version_field_width : 0;
    int t1 = t2 - a;

    int A = MIN(MAX(counter - (t1 + a), 0), a);
    int B = MIN(MAX(counter - (t2 + t2 + a), 0), a);

    int offset = A - B;

    strncpy(vbuf, FIRMWARE_VERSION + offset, version_field_width);
    if (version_len < version_field_width)
    {
        for (size_t i = version_len; i < version_field_width; i++)
        {
            vbuf[i] = ' ';
        }
    }
    vbuf[version_field_width] = '\0';

    display.rectFill(0, 0, 128, 32, false);  // Очищаем область

    display.setTextSize(id_scale);
    display.setCursor(0, 2);
    if (devices::robot_dev.robot_id <= devices::uart_control::kMaxRobotId)
    {
        display.printf("%d", devices::robot_dev.robot_id);
    }
    else
    {
        display.printf("--");  // not received from the RPi yet
    }

    display.setTextSize(1);
    if (was_id_changed)
    {
        display.setCursor(right_x - 6, 0);
        display.printf("*");
    }
    display.setCursor(right_x, 0);
    display.printf("%s", vbuf);
    display.setCursor(right_x, line_h);
    display.printf("x:%7.3f", devices::robot_dev.pos_global_current.x);
    display.setCursor(right_x, 2 * line_h);
    display.printf("y:%7.3f", devices::robot_dev.pos_global_current.y);
    display.setCursor(right_x, 3 * line_h);
    display.printf("t%6.2f v%4.0f", devices::robot_dev.pos_global_current.theta, devices::kicker_drv.actual_voltage);

    counter++;
    if (counter > a + a + t1 + t2)
    {
        counter = 0;
    }

    drivers::out_pins[drivers::LED_DRV1].write(drivers::in_pins[drivers::BUTTON_ADDR_UP].read());
    drivers::out_pins[drivers::LED_DRV2].write(drivers::in_pins[drivers::BUTTON_ADDR_DOWN].read());
    drivers::out_pins[drivers::LED_DRV3].write(drivers::in_pins[drivers::BUTTON_SELECT].read());
    drivers::out_pins[drivers::LED_STM32].toggle();

    static bool old_up = false;
    static bool old_down = false;
    static bool old_select = false;

    if (drivers::in_pins[drivers::BUTTON_ADDR_UP].read() && !old_up)
    {
        was_id_changed = true;
        devices::robot_dev.inc_id();
    }
    if (drivers::in_pins[drivers::BUTTON_ADDR_DOWN].read() && !old_down)
    {
        was_id_changed = true;
        devices::robot_dev.dec_id();
    }

    static int save_progress = 0;

    if (drivers::in_pins[drivers::BUTTON_SELECT].read())
    {
        save_progress++;
    }
    else
    {
        save_progress = 0;
    }

    if (save_progress != 0)
    {
        display.clear();
        display.setCursor(0, 0);
        display.setTextSize(1);
        display.printf("    Hold to save    \n settings to EEPROM \n");
        display.printf("     [");
        for (int i = 0; i < 10; i++)
        {
            display.printf("%c", i <= save_progress ? '#' : ' ');
        }
        display.printf("]");
    }

    if (save_progress > 10)
    {
        kinfo("Saving robot config to EEPROM");
        display.clear();
        display.setCursor(0, 0);
        display.setTextSize(1);
        display.printf("Saving robot\nconfig to EEPROM and\nrebooting...");
        display.flush();

        devices::eeprom::put(0, static_cast<devices::robot::RobotSettings>(devices::robot_dev));
        kernel::reboot();
    }

    old_up = drivers::in_pins[drivers::BUTTON_ADDR_UP].read();
    old_down = drivers::in_pins[drivers::BUTTON_ADDR_DOWN].read();
    old_select = drivers::in_pins[drivers::BUTTON_SELECT].read();

    // if (old_up || old_down || old_select)
    // {
    //     last_click = drivers::system_clock::micros();
    // }

    // if (drivers::system_clock::micros() - last_click < 10000000)
    // {
    //     display.flush();
    //     is_updating = true;
    // }
    // else
    // {
    //     if (is_updating)
    //     {
    //         display.clear();
    //         display.flush();
    //         is_updating = false;
    //     }
    // }
    if (save_progress == 0)
    {
        draw_battery_warning(right_x);
    }
    display.flush();
    // anim = ! anim;
}

}  // namespace apps::screen
