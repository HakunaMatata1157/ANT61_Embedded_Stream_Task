/* Board B (STM32F3 Discovery): receives an expression from Board A,
 * evaluates it and sends back the answer.
 *
 * The LEDs count answered requests in binary, and all flash three times
 * after a damaged frame. The PC terminal shows a log. */
#include "blinker.h"
#include "clock.h"
#include "led.h"
#include "responder.h"
#include "serial.h"

#define CONSOLE_BAUD 115200
#define LINK_BAUD    38400

static Responder responder;
static Blinker   blinker;
static uint8_t   answered = 0;

static void send_to_a(const uint8_t *data, uint8_t length) { sendBytes(data, length, &LINK_PORT); }
static void print(const char *text) { sendString(text, &CONSOLE_PORT); }

/* The reply is already queued by now, so logging cannot delay it. */
static void report(ResponderEvent event)
{
    switch (event) {
    case RESPONDER_NOTHING:
        return;
    case RESPONDER_ANSWERED:
        answered++;
        print((const char *)responder.rx.payload);
        print(" = ");
        print(responder.result);
        break;
    case RESPONDER_REFUSED:
        print((const char *)responder.rx.payload);
        print(" : error");
        break;
    case RESPONDER_NAKED:
        print("Damaged frame, asked for a resend");
        blinker_start(&blinker, 3, clock_ms());
        break;
    }
    print("\r\n");
}

int main(void)
{
    uint8_t byte;

    clock_init();
    led_init();
    SerialInitialise(CONSOLE_BAUD, &CONSOLE_PORT);
    SerialInitialise(LINK_BAUD, &LINK_PORT);
    responder_init(&responder, send_to_a);
    print("Board B ready\r\n");

    while (1) {
        while (SerialRead(&LINK_PORT, &byte)) report(responder_receive(&responder, byte, clock_ms()));
        report(responder_poll(&responder, clock_ms()));

        if (blinker.flashes) led_set_all(blinker_level(&blinker, clock_ms()) ? 0xFF : 0x00);
        else led_set_all(answered);
    }
}
