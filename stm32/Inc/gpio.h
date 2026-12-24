#ifndef GPIO_H
#define GPIO_H

#include <stdint.h>
#include "stm32f303xc.h"

typedef enum {
    GPIO_MODE_INPUT = 0,
    GPIO_MODE_OUTPUT = 1
} gpio_mode_t;

typedef enum {
    GPIO_LOW = 0,
    GPIO_HIGH = 1
} gpio_state_t;

typedef struct {
    GPIO_TypeDef *port;
    uint8_t pin;
    gpio_mode_t mode;
} gpio_pin_t;

int gpio_init(const gpio_pin_t *gpio);
int gpio_write(const gpio_pin_t *gpio, gpio_state_t state);
int gpio_read(const gpio_pin_t *gpio, gpio_state_t *state);
int gpio_toggle(const gpio_pin_t *gpio);

#endif
