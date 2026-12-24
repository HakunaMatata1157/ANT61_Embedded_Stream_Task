#include "led.h"
#include "gpio.h"

#define LED_COUNT 8

static gpio_pin_t leds[LED_COUNT] = {
    {GPIOE, 8,  GPIO_MODE_OUTPUT},
    {GPIOE, 9,  GPIO_MODE_OUTPUT},
    {GPIOE, 10, GPIO_MODE_OUTPUT},
    {GPIOE, 11, GPIO_MODE_OUTPUT},
    {GPIOE, 12, GPIO_MODE_OUTPUT},
    {GPIOE, 13, GPIO_MODE_OUTPUT},
    {GPIOE, 14, GPIO_MODE_OUTPUT},
    {GPIOE, 15, GPIO_MODE_OUTPUT}
};

/* Private state */
static uint8_t current_led_state = 0x00;
static uint8_t pending_led_state = 0x00;

/* Advanced rate limiting */
static uint32_t led_interval_ms = 0;
static uint32_t led_elapsed_ms = 0;

void led_init(void)
{
    for (uint8_t i = 0; i < LED_COUNT; i++) {
        gpio_init(&leds[i]);
        gpio_write(&leds[i], GPIO_LOW);
    }

    current_led_state = 0x00;
    pending_led_state = 0x00;
    led_interval_ms = 0;
    led_elapsed_ms = 0;
}

static void led_apply_mask(uint8_t mask)
{
    for (uint8_t i = 0; i < LED_COUNT; i++) {
        uint8_t bit = (mask >> i) & 0x1U;
        gpio_write(&leds[i], bit ? GPIO_HIGH : GPIO_LOW);
    }
    current_led_state = mask;
}

void led_set(uint8_t led_index, uint8_t on)
{
    if (led_index >= LED_COUNT) return;

    if (on) pending_led_state |= (1U << led_index);
    else    pending_led_state &= ~(1U << led_index);

    /* No rate limit: update immediately */
    if (led_interval_ms == 0) {
        led_apply_mask(pending_led_state);
    }
}

void led_toggle(uint8_t led_index)
{
    if (led_index >= LED_COUNT) return;

    pending_led_state ^= (1U << led_index);

    if (led_interval_ms == 0) {
        led_apply_mask(pending_led_state);
    }
}

uint8_t led_get(uint8_t led_index)
{
    if (led_index >= LED_COUNT) return 0;
    return (current_led_state >> led_index) & 0x1U;
}

void led_set_all(uint8_t mask)
{
    pending_led_state = mask;

    if (led_interval_ms == 0) {
        led_apply_mask(pending_led_state);
    }
}

uint8_t led_get_all(void)
{
    return current_led_state;
}

void led_set_rate_limit(uint32_t interval_ms)
{
    led_interval_ms = interval_ms;
    led_elapsed_ms = 0;
}

/* Call this every 1 ms from a timer interrupt */
void led_task_1ms(void)
{
    if (led_interval_ms == 0) return;

    led_elapsed_ms++;
    if (led_elapsed_ms >= led_interval_ms) {
        led_elapsed_ms = 0;

        if (pending_led_state != current_led_state) {
            led_apply_mask(pending_led_state);
        }
    }
}
