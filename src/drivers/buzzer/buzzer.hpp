#pragma once

#include "melody.hpp"
#include "stm32f4xx_hal.h"

namespace drivers::buzzer
{

// Passive buzzer on PF13: it sounds only while the pin is toggled, TIM7 does it from its interrupt.
// The alarm (a drive lost or overheated, low battery) and the song share it, the alarm wins.
class Buzzer
{
  private:
    static constexpr uint32_t kAlarmHalfPeriod_us = 902;  // D-flat 5 (554.37 Hz)
    static constexpr uint32_t kAlarmRecovery_ms = 3000;   // the alarm keeps sounding this long after the fault
    static constexpr uint32_t kRestPoll_us = 1000;        // how often a rest checks for the next note

    MelodyPlayer m_player;
    volatile bool m_alarm = false;
    bool m_high = false;
    uint32_t m_last_fault_ms = 0;

    void write_pin(bool high);
    void run_timer();
    void stop_timer();

  public:
    Buzzer() {}

    void init();
    // Blocking, about 0.7 s: call once at boot before the scheduler starts
    void play_boot_melody();
    // Called every scheduler pass with whether a fault is present now
    void set_drive_alarm(bool active);

    // Plays this robot's part of the song. Ignored while the song is already playing
    void start_song(uint8_t robot_id);
    void stop_song();
    bool is_song_playing() const { return m_player.is_playing(); }

    void timer_irq();
};

}  // namespace drivers::buzzer
