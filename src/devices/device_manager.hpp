#pragma once

#include "battery/battery.hpp"
#include "bldc/bldc.hpp"
#include "chassis/chassis.hpp"
#include "drivers/driver_manager.hpp"
#include "eeprom/eeprom.hpp"
#include "imu/imu.hpp"
#include "kicker/kicker.hpp"
#include "logger/logger.hpp"
#include "nrf24/nrf24.hpp"
#include "nrf24/nrf24_feedback.hpp"
#include "nrfm_decoder/nrfm_decoder.hpp"
#include "uart_control/uart_control.hpp"
#include "odom/odom.hpp"
#include "oled/oled.hpp"
#include "robot/robot.hpp"
#include "shell/shell.hpp"

namespace devices
{

extern oled::OledDriver oled_drv;
extern bldc::BldcsDriver bldcs_drv;
extern battery::BatteryMonitor battery_dev;
extern chassis::Chassis chassis_drv;
extern odom::Odometer odom_dev;
extern robot::Robot robot_dev;
extern nrf24::Nrf24Recv nrf24_recv;
extern nrf24::Nrf24Feedback nrf_feedback;
extern kicker::Kicker kicker_drv;
extern imu::BNO055 bno055_drv;
extern nrfm_decoder::NRFMDecoder nrfm_decoder_dev;
extern uart_control::UartControl uart_control_dev;

void init(drivers::InitStatus driver_status);


}  // namespace devices
