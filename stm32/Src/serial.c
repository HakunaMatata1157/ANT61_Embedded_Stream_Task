#include "serial.h"

#include "clock.h"
#include "stm32f303xc.h"

#define BUFFER_SIZE 128u               /* must be a power of two */
#define NEXT(i)     (((i) + 1u) & (BUFFER_SIZE - 1u))

struct _SerialPort {
    /* Fixed hardware details */
    USART_TypeDef *UART;
    GPIO_TypeDef  *GPIO;
    volatile uint32_t *clock_register;
    uint32_t       clock_bit;
    uint32_t       gpio_clock_bit;
    uint8_t        tx_pin;
    uint8_t        rx_pin;
    IRQn_Type      irq;

    /* Queues. One side only writes head, the other only writes tail. */
    volatile uint32_t rx_head, rx_tail, tx_head, tx_tail;
    volatile uint32_t lost_bytes;
    uint8_t rx_buffer[BUFFER_SIZE];
    uint8_t tx_buffer[BUFFER_SIZE];
};

SerialPort CONSOLE_PORT = {
    .UART = USART1, .GPIO = GPIOC,
    .clock_register = &RCC->APB2ENR, .clock_bit = RCC_APB2ENR_USART1EN,
    .gpio_clock_bit = RCC_AHBENR_GPIOCEN,
    .tx_pin = 4, .rx_pin = 5, .irq = USART1_IRQn
};

SerialPort LINK_PORT = {
    .UART = USART3, .GPIO = GPIOC,
    .clock_register = &RCC->APB1ENR, .clock_bit = RCC_APB1ENR_USART3EN,
    .gpio_clock_bit = RCC_AHBENR_GPIOCEN,
    .tx_pin = 10, .rx_pin = 11, .irq = USART3_IRQn
};

/* Both ports use alternate function 7 on their pins. */
static void configure_pin(GPIO_TypeDef *gpio, uint8_t pin, uint32_t pull)
{
    uint32_t two_bits = 2u * pin;
    uint32_t af_shift = 4u * (pin % 8u);

    gpio->AFR[pin / 8u] = (gpio->AFR[pin / 8u] & ~(0xFu << af_shift)) | (7u << af_shift);
    gpio->PUPDR   = (gpio->PUPDR & ~(3u << two_bits)) | (pull << two_bits);
    gpio->OSPEEDR |= 3u << two_bits;
    gpio->MODER   = (gpio->MODER & ~(3u << two_bits)) | (2u << two_bits);
}

void SerialInitialise(uint32_t baud, SerialPort *port)
{
    RCC->AHBENR |= port->gpio_clock_bit;
    *port->clock_register |= port->clock_bit;

    configure_pin(port->GPIO, port->tx_pin, 0);
    configure_pin(port->GPIO, port->rx_pin, 1);   /* pull-up: an unplugged wire reads as idle */

    /* Both UARTs run from the 8 MHz system clock here. Rounded to the nearest divider. */
    port->UART->BRR = (SYSTEM_CLOCK_HZ + baud / 2u) / baud;
    port->UART->CR1 = USART_CR1_RXNEIE | USART_CR1_TE | USART_CR1_RE | USART_CR1_UE;
    NVIC_EnableIRQ(port->irq);
}

void sendBytes(const uint8_t *data, uint32_t length, SerialPort *port)
{
    while (length--) {
        uint32_t next = NEXT(port->tx_head);
        while (next == port->tx_tail) {            /* full: the interrupt will make room */
        }
        port->tx_buffer[port->tx_head] = *data++;
        port->tx_head = next;

        /* The interrupt also changes CR1, so this update must not be interrupted. */
        __disable_irq();
        port->UART->CR1 |= USART_CR1_TXEIE;
        __enable_irq();
    }
}

void sendString(const char *text, SerialPort *port)
{
    uint32_t length = 0;
    while (text[length] != '\0') length++;
    sendBytes((const uint8_t *)text, length, port);
}

uint8_t SerialRead(SerialPort *port, uint8_t *byte)
{
    if (port->rx_tail == port->rx_head) return 0;
    *byte = port->rx_buffer[port->rx_tail];
    port->rx_tail = NEXT(port->rx_tail);
    return 1;
}

uint32_t SerialLostBytes(const SerialPort *port)
{
    return port->lost_bytes;
}

static void handle_interrupt(SerialPort *port)
{
    uint32_t flags = port->UART->ISR;

    /* An overrun keeps requesting this interrupt until it is cleared here,
     * which would stop the main loop from ever running again. */
    if (flags & (USART_ISR_ORE | USART_ISR_FE | USART_ISR_NE)) {
        if (flags & USART_ISR_ORE) port->lost_bytes++;
        port->UART->ICR = USART_ICR_ORECF | USART_ICR_FECF | USART_ICR_NCF;
    }

    if (flags & USART_ISR_RXNE) {
        uint8_t  byte = (uint8_t)port->UART->RDR;   /* reading clears the flag */
        uint32_t next = NEXT(port->rx_head);
        if (next != port->rx_tail) {
            port->rx_buffer[port->rx_head] = byte;
            port->rx_head = next;
        } else {
            port->lost_bytes++;
        }
    }

    if ((flags & USART_ISR_TXE) && (port->UART->CR1 & USART_CR1_TXEIE)) {
        if (port->tx_tail != port->tx_head) {
            port->UART->TDR = port->tx_buffer[port->tx_tail];
            port->tx_tail = NEXT(port->tx_tail);
        } else {
            port->UART->CR1 &= ~USART_CR1_TXEIE;
        }
    }
}

void USART1_EXTI25_IRQHandler(void) { handle_interrupt(&CONSOLE_PORT); }
void USART3_EXTI28_IRQHandler(void) { handle_interrupt(&LINK_PORT); }
