#pragma once

#include <stdint.h>

namespace devices::nrfm_decoder
{

enum class SongCommand
{
    NONE,
    START,
    STOP,
};

// Turns the kick bits of the ordinary radio packets into song commands: KF starts it, KU stops it.
// The packets of ALL robots go here, not only of this one: one kick to any robot starts everybody on the
// same packet. A held kick starts the song only once, so the last kick bit is kept for every id.
class SongTrigger
{
  private:
    uint16_t m_kick_held = 0;  // bit = robot id

  public:
    SongCommand on_packet(uint8_t robot_id, bool kick_front, bool kick_up)
    {
        const uint16_t mask = 1U << (robot_id & 0x0F);
        const bool pressed = kick_front && !(m_kick_held & mask);
        m_kick_held = kick_front ? m_kick_held | mask : m_kick_held & ~mask;

        if (kick_up)
        {
            return SongCommand::STOP;
        }
        return pressed ? SongCommand::START : SongCommand::NONE;
    }
};

}  // namespace devices::nrfm_decoder
