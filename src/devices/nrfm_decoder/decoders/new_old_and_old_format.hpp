#pragma once

#include "../nrfm_decoder.hpp"
#include "half_float.h"
#include "kernel/kernel.hpp"
#include "math.hpp"

namespace devices::nrfm_decoder
{

void NRFMDecoder::new_old_and_old_format(NRFMPacket *packet, bool is_new_old_format)
{
    kverbose("new_old_and_old_format(is_new_old_format = %d)", is_new_old_format);

    constexpr float cm_to_m = 0.01f;
    constexpr float pi = M_PI;

    float velx = is_new_old_format
                     ? fp8_to_fp32(packet->packet.payload.old_format.velx) * cm_to_m
                     : packet->packet.payload.old_format.velx / 127.0f * robot_dev.max_linear_vel;
    float vely = is_new_old_format
                     ? fp8_to_fp32(packet->packet.payload.old_format.vely) * cm_to_m
                     : packet->packet.payload.old_format.vely / 127.0f * robot_dev.max_linear_vel;
    float angular_velocity =
        is_new_old_format
            ? fp8_to_fp32(packet->packet.payload.old_format.angular_velocity_or_angle)
            : packet->packet.payload.old_format.angular_velocity_or_angle / 127.0f *
                  robot_dev.max_angular_vel;

    float dangle = packet->packet.payload.old_format.angular_velocity_or_angle * pi / 128.0f;

    if (packet->packet.payload.old_format.AS)
    {
        robot_dev.set_target_local_linear_vel(vely, -velx, false);
        robot_dev.set_target_angular_dpos(-dangle);
    }
    else
    {
        robot_dev.set_target_local_linear_vel(vely, -velx, true);
        robot_dev.set_target_angular_vel(-angular_velocity);
    }

    // In this firmware the kick bits start and stop the song (NRFMDecoder::update_song), so the kicker is
    // off: the capacitor isn't charged and the plungers don't move
    robot_dev.set_kicker_setting(0);
    robot_dev.set_kicker_mode(devices::robot::DISABLED);

    robot_dev.set_dribbler_setting(packet->packet.payload.old_format.dribbler_setting *
                                   packet->packet.payload.old_format.DE);
}

}  // namespace devices::nrfm_decoder
