#include "buzzer.hpp"

#include "drivers/system_clock/system_clock.hpp"

namespace
{
// BSRR instead of ODR ^=, so the kicker pins on GPIOF never get a read-modify-write
inline void toggle_pin()
{
    GPIOF->BSRR = (GPIOF->ODR & GPIO_PIN_13) ? (uint32_t)GPIO_PIN_13 << 16 : GPIO_PIN_13;
}
}  // namespace

extern "C" void TIM7_IRQHandler(void)
{
    TIM7->SR = ~TIM_SR_UIF;
    toggle_pin();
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
    GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(GPIOF, &GPIO_InitStruct);
    HAL_GPIO_WritePin(GPIOF, GPIO_PIN_13, GPIO_PIN_RESET);

    // APB1 is divided, so its timers run at twice PCLK1
    __HAL_RCC_TIM7_CLK_ENABLE();
    TIM7->PSC = 2 * HAL_RCC_GetPCLK1Freq() / 1000000 - 1;  // 1 MHz
    TIM7->ARR = 1000000 / (2 * kBeepFreq_Hz) - 1;           // update on every half-period
    TIM7->EGR = TIM_EGR_UG;
    TIM7->SR = 0;
    TIM7->DIER = TIM_DIER_UIE;
    HAL_NVIC_SetPriority(TIM7_IRQn, 15, 0);
    HAL_NVIC_EnableIRQ(TIM7_IRQn);
}

void Buzzer::apply()
{
    const uint32_t freq = m_alarm ? kAlarmFreq_Hz : m_beep ? kBeepFreq_Hz : 0;
    if (freq == m_freq_Hz)
    {
        return;
    }
    m_freq_Hz = freq;
    TIM7->CR1 &= ~TIM_CR1_CEN;
    TIM7->SR = 0;
    HAL_NVIC_ClearPendingIRQ(TIM7_IRQn);
    if (freq == 0)
    {
        HAL_GPIO_WritePin(GPIOF, GPIO_PIN_13, GPIO_PIN_RESET);
        return;
    }
    TIM7->ARR = 1000000 / (2 * freq) - 1;
    TIM7->CNT = 0;
    TIM7->CR1 |= TIM_CR1_CEN;
}

void Buzzer::set(bool on)
{
    m_beep = on;
    apply();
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
    m_alarm = active;
    apply();
}

void Buzzer::play_boot_melody()
{
    struct Note
    {
        uint16_t frequency_hz;
        uint16_t duration_ms;
    };
    constexpr Note melody[] = {
        {196, 100}, {494, 100}, {294, 100}, {370, 100}, {392, 100}, {784, 200},
    };

    for (const Note &note : melody)
    {
        const uint32_t half_period = 500000U / note.frequency_hz;
        const uint32_t start = system_clock::micros();
        uint32_t edge = start;
        while (system_clock::micros() - start < note.duration_ms * 1000U)
        {
            toggle_pin();
            while (system_clock::micros() - edge < half_period) {}
            edge += half_period;
        }
        HAL_GPIO_WritePin(GPIOF, GPIO_PIN_13, GPIO_PIN_RESET);
        if (&note != &melody[sizeof(melody) / sizeof(melody[0]) - 1])
            HAL_Delay(20);
    }
}

}  // namespace drivers::buzzer
