#ifndef LED_H
#define LED_H

#include <stdint.h>

void led_init(void);
void led_set(uint8_t led_index, uint8_t on);
void led_toggle(uint8_t led_index);
uint8_t led_get(uint8_t led_index);

/* Optional helper for all 8 LEDs at once */
void led_set_all(uint8_t mask);
uint8_t led_get_all(void);

/* Advanced feature support */
void led_task_1ms(void);   // call from timer ISR or 1 ms tick
void led_set_rate_limit(uint32_t interval_ms);

#endif
