#include "battery.hpp"

#include <algorithm>

#include "devices/bldc/bldc.hpp"
#include "kernel/kernel.hpp"
#include "stm32f4xx_hal.h"

namespace devices::battery
{

// The median of the drives' fresh readings: one drive with a wrong ADC moves it neither way
bool BatteryMonitor::fresh_voltage(uint32_t now_ms, float *voltage)
{
    float values[4];
    uint8_t count = 0;
    for (uint8_t drive = 0; drive < 4; ++drive)
    {
        const uint32_t reported_ms = can_drive_status_ms[drive][0];
        const float value = can_drive_voltage[drive];
        if (reported_ms != 0 && now_ms - reported_ms <= kMaxAge_ms && value >= kMinPlausibleVoltage &&
            value <= kMaxPlausibleVoltage)
        {
            values[count++] = value;
        }
    }
    if (count == 0)
    {
        return false;
    }
    std::sort(values, values + count);
    *voltage = count % 2 ? values[count / 2] : (values[count / 2 - 1] + values[count / 2]) / 2;
    return true;
}

void BatteryMonitor::update()
{
    const uint32_t now_ms = HAL_GetTick();
    const uint32_t dt_ms = now_ms - m_last_update_ms;
    m_last_update_ms = now_ms;

    float raw;
    if (!fresh_voltage(now_ms, &raw))
    {
        // Nothing to judge by (drives off or not on the bus): no warning, but a cutoff stays
        m_has_voltage = false;
        if (m_state != BatteryState::CUTOFF)
        {
            m_state = BatteryState::UNKNOWN;
        }
        return;
    }

    if (!m_has_voltage)
    {
        m_voltage = raw;
        m_has_voltage = true;
        m_above_warning_ms = now_ms;
        m_above_cutoff_ms = now_ms;
    }
    else
    {
        const float dt_s = dt_ms * 0.001f;
        m_voltage += (raw - m_voltage) * dt_s / (kFilterTau_s + dt_s);
    }

    if (m_state == BatteryState::CUTOFF)
    {
        return;  // latched: the voltage rebounds once the load is off
    }

    if (m_voltage >= kCutoffVoltage)
    {
        m_above_cutoff_ms = now_ms;
    }
    if (m_voltage >= kWarningVoltage)
    {
        m_above_warning_ms = now_ms;
    }

    if (now_ms - m_above_cutoff_ms >= kCutoffDelay_ms)
    {
        m_state = BatteryState::CUTOFF;
        kwarning("Battery %.2f V below %.1f V for %.0f s: the robot stops until a reset", m_voltage,
                 kCutoffVoltage, kCutoffDelay_ms / 1000.0f);
    }
    else if (m_state == BatteryState::LOW)
    {
        if (m_voltage > kWarningVoltage + kWarningHysteresis)
        {
            m_state = BatteryState::OK;
        }
    }
    else if (now_ms - m_above_warning_ms >= kWarningDelay_ms)
    {
        m_state = BatteryState::LOW;
        kwarning("Battery low: %.2f V", m_voltage);
    }
    else
    {
        m_state = BatteryState::OK;
    }
}

bool BatteryMonitor::voltage(float *voltage) const
{
    if (!m_has_voltage)
    {
        return false;
    }
    *voltage = m_voltage;
    return true;
}

}  // namespace devices::battery
