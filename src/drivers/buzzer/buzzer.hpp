#pragma once

#include "stm32f4xx_hal.h"

namespace drivers::buzzer
{

// Passive buzzer on PF13: it sounds only while the pin is toggled, so TIM7 toggles it from
// an interrupt and the main loop just switches the tone on and off. Two sources share it: the RPi's beep
// (UART command, 2 kHz) and the alarm (a drive lost or overheated, the battery stop; 554 Hz), the alarm wins.
class Buzzer
{
  private:
    static constexpr uint32_t kBeepFreq_Hz = 2000;
    static constexpr uint32_t kAlarmFreq_Hz = 554;     // D-flat 5
    static constexpr uint32_t kAlarmRecovery_ms = 3000;  // the alarm keeps sounding this long after the fault

    bool m_beep = false;
    bool m_alarm = false;
    uint32_t m_freq_Hz = 0;  // tone now sounding, 0: silent
    uint32_t m_last_fault_ms = 0;

    void apply();

  public:
    Buzzer() {}

    void init();
    // The RPi's beep
    void set(bool on);
    // Called every scheduler pass with whether a fault is present now
    void set_drive_alarm(bool active);
    // Blocking, about 0.7 s: call once at boot before the scheduler starts
    void play_boot_melody();
};

}  // namespace drivers::buzzer
