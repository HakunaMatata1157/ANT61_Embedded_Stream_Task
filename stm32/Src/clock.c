#include "clock.h"

#include "stm32f303xc.h"

static volatile uint32_t milliseconds = 0;

void SysTick_Handler(void)
{
    milliseconds++;
}

void clock_init(void)
{
    SCB->CPACR |= (3UL << (10 * 2)) | (3UL << (11 * 2));
    __DSB();
    __ISB();
    SysTick_Config(SYSTEM_CLOCK_HZ / 1000);
}

uint32_t clock_ms(void)
{
    return milliseconds;
}
