#include "gpio.h"

static int gpio_is_valid_port(GPIO_TypeDef *port)
{
    return (port == GPIOA || port == GPIOB || port == GPIOC ||
            port == GPIOD || port == GPIOE || port == GPIOF);
}

static void gpio_enable_clock(GPIO_TypeDef *port)
{
    if (port == GPIOA) RCC->AHBENR |= RCC_AHBENR_GPIOAEN;
    else if (port == GPIOB) RCC->AHBENR |= RCC_AHBENR_GPIOBEN;
    else if (port == GPIOC) RCC->AHBENR |= RCC_AHBENR_GPIOCEN;
    else if (port == GPIOD) RCC->AHBENR |= RCC_AHBENR_GPIODEN;
    else if (port == GPIOE) RCC->AHBENR |= RCC_AHBENR_GPIOEEN;
    else if (port == GPIOF) RCC->AHBENR |= RCC_AHBENR_GPIOFEN;
}

int gpio_init(const gpio_pin_t *gpio)
{
    if (gpio == 0) return -1;
    if (!gpio_is_valid_port(gpio->port)) return -2;
    if (gpio->pin > 15) return -3;

    gpio_enable_clock(gpio->port);

    /* Clear mode bits first */
    gpio->port->MODER &= ~(0x3U << (2U * gpio->pin));

    if (gpio->mode == GPIO_MODE_OUTPUT) {
        gpio->port->MODER |= (0x1U << (2U * gpio->pin));   // 01 = output

        /* Optional: push-pull, low speed, no pull-up/down */
        gpio->port->OTYPER &= ~(0x1U << gpio->pin);
        gpio->port->OSPEEDR &= ~(0x3U << (2U * gpio->pin));
        gpio->port->PUPDR &= ~(0x3U << (2U * gpio->pin));
    } else {
        /* input mode already set by clearing MODER */
        gpio->port->PUPDR &= ~(0x3U << (2U * gpio->pin));
    }

    return 0;
}

int gpio_write(const gpio_pin_t *gpio, gpio_state_t state)
{
    if (gpio == 0) return -1;
    if (!gpio_is_valid_port(gpio->port)) return -2;
    if (gpio->pin > 15) return -3;

    /* Check pin is configured as output */
    if (((gpio->port->MODER >> (2U * gpio->pin)) & 0x3U) != 0x1U) {
        return -4;
    }

    if (state == GPIO_HIGH) {
        gpio->port->BSRR = (1U << gpio->pin);
    } else {
        gpio->port->BSRR = (1U << (gpio->pin + 16U));
    }

    return 0;
}

int gpio_read(const gpio_pin_t *gpio, gpio_state_t *state)
{
    if (gpio == 0 || state == 0) return -1;
    if (!gpio_is_valid_port(gpio->port)) return -2;
    if (gpio->pin > 15) return -3;

    *state = ((gpio->port->IDR & (1U << gpio->pin)) != 0U) ? GPIO_HIGH : GPIO_LOW;
    return 0;
}

int gpio_toggle(const gpio_pin_t *gpio)
{
    if (gpio == 0) return -1;
    if (!gpio_is_valid_port(gpio->port)) return -2;
    if (gpio->pin > 15) return -3;

    if (((gpio->port->MODER >> (2U * gpio->pin)) & 0x3U) != 0x1U) {
        return -4;
    }

    gpio->port->ODR ^= (1U << gpio->pin);
    return 0;
}
