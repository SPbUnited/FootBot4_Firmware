#include "kicker.hpp"
// #include <math.h>
#include "devices/device_manager.hpp"
#include "kernel/kernel.hpp"

namespace devices::kicker
{

Kicker::Kicker(KickerConfig config) : KickerConfig(config) {}

// Main receive function
void Kicker::init()
{
    target = 0;
}

float Kicker::get_voltage()
{
    double voltage = (adc_pin->read() * 3300) / (4096 - 1);
    actual_voltage = 140 * voltage * 0.001f;
    // kinfo("voltage");
    return actual_voltage;
}

void Kicker::set_target(uint16_t voltage)
{
    target = devices::battery_dev.is_stopped() ? 0 : voltage;
}

void Kicker::stop()
{
    target = 0;
    state = PREPARE;
    prepared = false;
    timer = 0;
    straight_pin->write(true);
    chip_pin->write(true);
    charge_pin->write(true);
    discharge_pin->write(true);
}

void Kicker::update()
{
    auto &robot = devices::robot_dev;
    get_voltage();
    // Battery stop: target 0 and no kick, so the capacitors get discharged (stop() would leave them charged)
    const bool battery_stop = devices::battery_dev.is_stopped();
    if (!battery_stop && robot.control_locked() && !robot.test_kicker)
    {
        stop();
        return;
    }
    // Menu tests set a level and a kick themselves; otherwise the RPi's voltage (already within 0..MAX_VOLTAGE)
    const bool manual = robot.control_locked();
    const auto mode = battery_stop ? devices::robot::DISABLED : manual ? robot.test_kick : robot.kicker_mode;
    target = battery_stop ? 0 : manual ? voltageForLevel(robot.test_voltage) : robot.kicker_voltage;
    if ((state == PREPARE) || !prepared)
    {
        straight_pin->write(true);
        chip_pin->write(true);
        double bound = target * 0.05;
        if (bound < 5)
        {
            bound = 5;
        }
        else if (bound > 10)
        {
            bound = 10;
        }
        if (target - actual_voltage > bound)
        {
            discharge_pin->write(true);
            charge_pin->write(false);
            prepared = false;
        }
        else if (target - actual_voltage < -bound)
        {
            discharge_pin->write(false);
            charge_pin->write(true);
            prepared = false;
        }
        else
        {
            discharge_pin->write(true);
            charge_pin->write(true);
            // state = KICK;
            prepared = true;
            if (mode != devices::robot::DISABLED)
            {
                state = KICK;
            }
        }
    }
    else if (state == KICK)
    {
        discharge_pin->write(true);
        charge_pin->write(true);

        state = PREPARE;
        
        if (mode == devices::robot::KICK_FRONT)
        {
            timer = drivers::system_clock::micros();
            straight_pin->write(false);
            state = AFTER_KICK;
        }
        else if (mode == devices::robot::KICK_UP)
        {
            timer = drivers::system_clock::micros();
            chip_pin->write(false);
            state = AFTER_KICK;
        }
        else if (mode == devices::robot::AUTOKICK_FRONT)
        {
            // timer = drivers::system_clock::micros();
            if (read_deep() && read_front())
            {
                timer = drivers::system_clock::micros();
                straight_pin->write(false);
                state = AFTER_KICK;
            }
        }
        else if (mode == devices::robot::AUTOKICK_UP)
        {
            if (read_deep() && read_front())
            {
                timer = drivers::system_clock::micros();
                chip_pin->write(false);
                state = AFTER_KICK;
            }
        }
        else if (mode == devices::robot::AUTOKICK_MOMENTUM)
        {
            // timer = drivers::system_clock::micros();
            if (read_deep() || read_front())
            {
                timer = drivers::system_clock::micros();
                straight_pin->write(false);
                state = AFTER_KICK;
            }
        }

        if (manual) robot.test_kick = devices::robot::DISABLED;

        // if(drivers::system_clock::micros() - timer > 5000)
        // {
        //     state = PREPARE;
        // }
        // kernel::delay_ms(2);
        // if
        // drivers::system_clock::micros()
        
    }
    else if (state == AFTER_KICK)
    {
        if (drivers::system_clock::micros() - timer > 10000 && (manual || actual_voltage < 10))
        {
            straight_pin->write(true);
            chip_pin->write(true);
            state = PREPARE;
        }
    }
}

bool Kicker::read_deep()
{
    return !ball_checker_deep->read();
}

bool Kicker::read_front()
{
    return !ball_checker_front->read();
}

}  // namespace devices::kicker
