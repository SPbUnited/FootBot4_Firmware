#pragma once

#include <inttypes.h>
#include "drivers/driver_manager.hpp"
#include "stm32f4xx_hal.h"

namespace devices::kicker
{

constexpr float MAX_VOLTAGE = 330;          // [V] the highest charge the capacitors may get
constexpr float MIN_SETTING_VOLTAGE = 100;  // [V] level 1 of the radio protocol's kicker setting

// [V] capacitor target for a kicker level 0..15 (radio protocol, test menu)
constexpr double voltageForLevel(uint8_t level)
{
    return level == 0    ? 0
           : level >= 15 ? MAX_VOLTAGE
                         : MIN_SETTING_VOLTAGE + (level - 1) * (MAX_VOLTAGE - MIN_SETTING_VOLTAGE) / 14;
}

enum KICKER_STATES
{
  PREPARE,
  KICK,
  AFTER_KICK,
};

enum KICK_TYPES
{
  STRAIGHT,
  CHIP,
};

struct KickerConfig
{
    drivers::gpio::GPIOAnalogInputDriver *adc_pin;  // Time step in seconds
    drivers::gpio::GPIOOutputDriver *charge_pin;
    drivers::gpio::GPIOOutputDriver *discharge_pin;
    drivers::gpio::GPIOOutputDriver *straight_pin;
    drivers::gpio::GPIOOutputDriver *chip_pin;
    drivers::gpio::GPIOInputDriver *ball_checker_deep;
    drivers::gpio::GPIOInputDriver *ball_checker_front;
};



class Kicker: public KickerConfig
{
  private:
    
    
    
    bool prepared = false;
    uint8_t kick_type = STRAIGHT;

  public:
    uint8_t state = PREPARE;
    double target = 0;
    double actual_voltage = 0;
    uint32_t timer = 0;
    Kicker(KickerConfig config);

    void init();

    void stop();
    void update();
    void set_target(uint16_t voltage);
    bool read_deep();
    bool read_front();
    float get_voltage();

};
}  // namespace devices::nrf24
