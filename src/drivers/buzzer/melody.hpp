#pragma once

#include <stddef.h>
#include <stdint.h>

// Score playback without any hardware, so it also compiles on the host (tests/host/melody_test.cpp)
namespace drivers::buzzer
{

struct Note
{
    uint32_t start_ms;     // from the start of the song
    uint16_t duration_ms;
    uint16_t freq_Hz;
    uint8_t duty_percent;  // of the tone's period, sets the loudness: 50 is the loudest
};

// One robot's part. The notes are sorted by start and don't overlap: the buzzer has one voice
struct Voice
{
    const char *name;
    const Note *notes;
    size_t count;
};

// The part is chosen by the robot id. With more robots than parts they repeat, so nobody is silent
constexpr size_t voice_for_robot(uint8_t robot_id, size_t voice_count) { return robot_id % voice_count; }

// The position in the score always follows the clock and not the number of played notes: robots started
// together stay together, and after an alarm the robot goes on from the right place
class MelodyPlayer
{
  private:
    const Voice *m_voice = nullptr;
    uint32_t m_start_ms = 0;
    size_t m_next = 0;

  public:
    void start(const Voice &voice, uint32_t now_ms)
    {
        m_voice = &voice;
        m_start_ms = now_ms;
        m_next = 0;
    }

    void stop() { m_voice = nullptr; }

    bool is_playing() const { return m_voice != nullptr; }

    // The note sounding now, nullptr in a rest. Stops by itself after the last note
    const Note *update(uint32_t now_ms)
    {
        if (m_voice == nullptr)
        {
            return nullptr;
        }
        const uint32_t t = now_ms - m_start_ms;
        while (m_next < m_voice->count &&
               t >= m_voice->notes[m_next].start_ms + m_voice->notes[m_next].duration_ms)
        {
            m_next++;
        }
        if (m_next == m_voice->count)
        {
            stop();
            return nullptr;
        }
        const Note &note = m_voice->notes[m_next];
        return t >= note.start_ms ? &note : nullptr;
    }
};

// How long the pin stays high or low within one period of the tone
constexpr uint32_t phase_us(const Note &note, bool high)
{
    const uint32_t period_us = 1000000U / note.freq_Hz;
    const uint32_t high_us = period_us * note.duty_percent / 100U;
    return high ? high_us : period_us - high_us;
}

}  // namespace drivers::buzzer
