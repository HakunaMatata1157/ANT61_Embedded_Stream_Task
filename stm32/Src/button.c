#include "button.h"
#include "clock.h"
#include "gpio.h"
#include "stm32f303xc.h"

static gpio_pin_t button_pin = {GPIOA, 0, GPIO_MODE_INPUT};
static button_callback_t button_cb = 0;
static uint32_t last_edge_ms = 0;

void button_init(button_callback_t cb)
{
    button_cb = cb;

    gpio_init(&button_pin);

    /* Enable SYSCFG clock */
    RCC->APB2ENR |= RCC_APB2ENR_SYSCFGEN;

    /* Route PA0 to EXTI0 */
    SYSCFG->EXTICR[0] &= ~SYSCFG_EXTICR1_EXTI0;

    /* Unmask EXTI0 */
    EXTI->IMR |= EXTI_IMR_MR0;

    /* Rising trigger */
    EXTI->RTSR |= EXTI_RTSR_TR0;

    /* Optional: disable falling trigger */
    EXTI->FTSR &= ~EXTI_FTSR_TR0;

    /* Enable interrupt in NVIC */
    NVIC_EnableIRQ(EXTI0_IRQn);
}

uint8_t button_read(void)
{
    gpio_state_t state;
    if (gpio_read(&button_pin, &state) != 0) {
        return 0;
    }
    return (uint8_t)state;
}

void EXTI0_IRQHandler(void)
{
    if (EXTI->PR & EXTI_PR_PR0) {
        EXTI->PR = EXTI_PR_PR0;   // clear pending flag

        /* Contact bounce arrives as a burst of edges; only the first one counts. */
        uint32_t now = clock_ms();
        uint8_t is_new_press = (now - last_edge_ms) >= BUTTON_DEBOUNCE_MS;
        last_edge_ms = now;

        if (is_new_press && button_cb != 0) {
            button_cb();
        }
    }
}
