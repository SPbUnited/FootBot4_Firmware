#pragma once
// TIM7, PF13 and the tick as plain memory; song_test.cpp moves the time and calls the interrupt
#include <stdint.h>
#include <math.h>

struct FakeTim { uint32_t CR1, CNT, PSC, ARR, EGR, SR, DIER; };
struct FakeGpio { uint32_t BSRR; };
struct GPIO_InitTypeDef { uint32_t Pin, Mode, Pull, Speed; };
extern FakeTim fake_tim7;
extern FakeGpio fake_gpiof;
extern bool fake_irq_enabled;
#define TIM7 (&fake_tim7)
#define GPIOF (&fake_gpiof)
#define TIM_CR1_CEN 1U
#define TIM_EGR_UG 1U
#define TIM_DIER_UIE 1U
#define GPIO_PIN_13 0x2000U
#define GPIO_PIN_RESET 0
#define GPIO_MODE_OUTPUT_PP 1
#define GPIO_PULLDOWN 2
#define GPIO_SPEED_FREQ_HIGH 2
#define TIM7_IRQn 55
#define __HAL_RCC_GPIOF_CLK_ENABLE()
#define __HAL_RCC_TIM7_CLK_ENABLE()
uint32_t HAL_GetTick();
inline uint32_t HAL_RCC_GetPCLK1Freq() { return 45000000U; }
inline void HAL_Delay(uint32_t) {}
inline void HAL_GPIO_Init(FakeGpio *, GPIO_InitTypeDef *) {}
inline void HAL_GPIO_TogglePin(FakeGpio *, uint32_t) {}
inline void HAL_GPIO_WritePin(FakeGpio *, uint32_t, int) {}
inline void HAL_NVIC_SetPriority(int, int, int) {}
inline void HAL_NVIC_EnableIRQ(int) { fake_irq_enabled = true; }
inline void HAL_NVIC_DisableIRQ(int) { fake_irq_enabled = false; }
