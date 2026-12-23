#include "buzzer.hpp"

#include "drivers/driver_manager.hpp"
#include "drivers/system_clock/system_clock.hpp"
#include "song.hpp"

extern "C" void TIM7_IRQHandler()
{
    TIM7->SR = 0;
    drivers::buzzer_drv.timer_irq();
}

namespace drivers::buzzer
{

void Buzzer::init()
{
    __HAL_RCC_GPIOF_CLK_ENABLE();
    GPIO_InitTypeDef GPIO_InitStruct = {0};
    GPIO_InitStruct.Pin = GPIO_PIN_13;
    GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
    GPIO_InitStruct.Pull = GPIO_PULLDOWN;
    GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_HIGH;
    HAL_GPIO_Init(GPIOF, &GPIO_InitStruct);

    __HAL_RCC_TIM7_CLK_ENABLE();
    // APB1 prescaler is 4, so TIM7 runs at twice PCLK1: 1 tick = 1 us
    TIM7->PSC = 2U * HAL_RCC_GetPCLK1Freq() / 1000000U - 1U;
    TIM7->ARR = kRestPoll_us - 1U;
    TIM7->EGR = TIM_EGR_UG;
    TIM7->SR = 0;
    TIM7->DIER = TIM_DIER_UIE;
    HAL_NVIC_SetPriority(TIM7_IRQn, 10, 0);
    HAL_NVIC_EnableIRQ(TIM7_IRQn);
}

// BSRR, not HAL_GPIO_TogglePin: the kicker pins are on GPIOF too and must not see a read-modify-write
void Buzzer::write_pin(bool high)
{
    m_high = high;
    GPIOF->BSRR = high ? (uint32_t)GPIO_PIN_13 : (uint32_t)GPIO_PIN_13 << 16U;
}

void Buzzer::run_timer()
{
    if (!(TIM7->CR1 & TIM_CR1_CEN))
    {
        TIM7->ARR = kRestPoll_us - 1U;
        TIM7->CNT = 0;
        TIM7->CR1 = TIM_CR1_CEN;
    }
}

void Buzzer::stop_timer()
{
    TIM7->CR1 = 0;
    write_pin(false);
}

void Buzzer::timer_irq()
{
    // The song's position moves on under the alarm too
    const Note *note = m_player.update(HAL_GetTick());

    uint32_t next_us = kRestPoll_us;
    if (m_alarm)
    {
        write_pin(!m_high);
        next_us = kAlarmHalfPeriod_us;
    }
    else if (note != nullptr)
    {
        write_pin(!m_high);
        next_us = phase_us(*note, m_high);
    }
    else if (m_player.is_playing())
    {
        write_pin(false);
    }
    else
    {
        stop_timer();
        return;
    }

    TIM7->ARR = next_us - 1U;
    // A higher priority interrupt may have delayed this one past the new period: without the restart
    // the counter would run on to 0xFFFF, 65 ms of silence
    if (TIM7->CNT >= next_us)
    {
        TIM7->EGR = TIM_EGR_UG;
    }
}

void Buzzer::start_song(uint8_t robot_id)
{
    if (m_player.is_playing())
    {
        return;
    }
    HAL_NVIC_DisableIRQ(TIM7_IRQn);
    m_player.start(song_voices[voice_for_robot(robot_id, song_voice_count)], HAL_GetTick());
    run_timer();
    HAL_NVIC_EnableIRQ(TIM7_IRQn);
}

void Buzzer::stop_song()
{
    if (!m_player.is_playing())
    {
        return;
    }
    // The interrupt silences the pin and stops the timer
    HAL_NVIC_DisableIRQ(TIM7_IRQn);
    m_player.stop();
    HAL_NVIC_EnableIRQ(TIM7_IRQn);
}

void Buzzer::set_drive_alarm(bool active)
{
    const uint32_t now = HAL_GetTick();
    if (active)
    {
        m_last_fault_ms = now;
    }
    else if (m_alarm && now - m_last_fault_ms < kAlarmRecovery_ms)
    {
        return;
    }
    if (active == m_alarm)
    {
        return;
    }
    HAL_NVIC_DisableIRQ(TIM7_IRQn);
    m_alarm = active;
    if (active)
    {
        run_timer();
    }
    HAL_NVIC_EnableIRQ(TIM7_IRQn);
}

void Buzzer::play_boot_melody()
{
    struct BootNote
    {
        uint16_t frequency_hz;
        uint16_t duration_ms;
    };
    constexpr BootNote melody[] = {
        {196, 100}, {494, 100}, {294, 100}, {370, 100}, {392, 100}, {784, 200},
    };

    for (const BootNote &note : melody)
    {
        const uint32_t half_period = 500000U / note.frequency_hz;
        const uint32_t start = system_clock::micros();
        uint32_t edge = start;
        while (system_clock::micros() - start < note.duration_ms * 1000U)
        {
            HAL_GPIO_TogglePin(GPIOF, GPIO_PIN_13);
            while (system_clock::micros() - edge < half_period) {}
            edge += half_period;
        }
        HAL_GPIO_WritePin(GPIOF, GPIO_PIN_13, GPIO_PIN_RESET);
        if (&note != &melody[sizeof(melody) / sizeof(melody[0]) - 1])
            HAL_Delay(20);
    }
}

}  // namespace drivers::buzzer
