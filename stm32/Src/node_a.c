/* Board A (STM32F3 Discovery): takes an expression from the PC terminal,
 * sends it to Board B and prints the answer.
 *
 * The blue button sends the example from the brief.
 * All LEDs flash three times if Board B does not answer.
 * Demo commands: !crc damages the next request, !drop loses it. */
#include "blinker.h"
#include "button.h"
#include "clock.h"
#include "led.h"
#include "requester.h"
#include "serial.h"
#include "status_text.h"

#include <string.h>

#define CONSOLE_BAUD 115200
#define LINK_BAUD    38400
#define EXAMPLE      "-sqrt(2+4.25*8)"

static Requester requester;
static Blinker   blinker;
static char      line[FRAME_MAX_PAYLOAD + 1];
static uint8_t   line_length = 0;
static uint32_t  request_ms;
static volatile uint8_t button_pressed = 0;

static void on_button(void) { button_pressed = 1; }
static void send_to_b(const uint8_t *data, uint8_t length) { sendBytes(data, length, &LINK_PORT); }
static void print(const char *text) { sendString(text, &CONSOLE_PORT); }

static void print_number(uint32_t n)
{
    char digits[11];
    uint8_t i = sizeof digits - 1;

    digits[i] = '\0';
    do {
        digits[--i] = (char)('0' + n % 10);
        n /= 10;
    } while (n);
    print(&digits[i]);
}

static void handle_line(void)
{
    line[line_length] = '\0';
    if (strcmp(line, "!crc") == 0) {
        requester.fault = FAULT_CORRUPT;
        print("Next request will be damaged\r\n");
    } else if (strcmp(line, "!drop") == 0) {
        requester.fault = FAULT_DROP;
        print("Next request will be lost\r\n");
    } else if (line_length > 0) {
        request_ms = clock_ms();
        requester_start(&requester, line, line_length);
    }
    line_length = 0;
}

/* Unlike the Arduino Serial Monitor, a terminal sends each key as it is typed,
 * so this echoes it and supports backspace. */
static void read_console(void)
{
    uint8_t c;

    if (button_pressed) {
        button_pressed = 0;
        strcpy(line, EXAMPLE);
        line_length = sizeof EXAMPLE - 1;
        print(EXAMPLE "\r\n");
        handle_line();
        return;
    }
    if (!SerialRead(&CONSOLE_PORT, &c)) return;
    if (c == '\r' || c == '\n') {
        if (line_length > 0) print("\r\n");
        handle_line();
    } else if ((c == '\b' || c == 0x7F) && line_length > 0) {
        line_length--;
        print("\b \b");
    } else if (c >= ' ' && c < 0x7F && line_length < FRAME_MAX_PAYLOAD) {
        line[line_length++] = (char)c;
        sendBytes(&c, 1, &CONSOLE_PORT);
    }
}

static void print_attempts(void)
{
    print("   (");
    print_number(requester.attempts);
    print(requester.attempts == 1 ? " attempt, " : " attempts, ");
    print_number(clock_ms() - request_ms);
    print(" ms)\r\n");
}

int main(void)
{
    uint8_t byte;

    clock_init();
    led_init();
    button_init(on_button);
    SerialInitialise(CONSOLE_BAUD, &CONSOLE_PORT);
    SerialInitialise(LINK_BAUD, &LINK_PORT);
    requester_init(&requester, send_to_b, clock_ms);
    print("Board A ready. Type an expression, e.g. " EXAMPLE "\r\n");

    while (1) {
        while (SerialRead(&LINK_PORT, &byte)) requester_receive(&requester, byte);

        switch (requester_poll(&requester)) {
        case REQUEST_IDLE:
            read_console();
            break;
        case REQUEST_WAITING:
            break;
        case REQUEST_RESULT:
            print("= ");
            print((const char *)requester.rx.payload);
            print_attempts();
            break;
        case REQUEST_REFUSED:
            print("Error: ");
            print(calc_status_text(requester.rx.payload[0]));
            print(" at character ");
            print_number(requester.rx.payload[1] + 1u);
            print_attempts();
            break;
        case REQUEST_FAILED:
            print("No reply from Board B");
            print_attempts();
            blinker_start(&blinker, 3, clock_ms());
            break;
        }
        led_set_all(blinker_level(&blinker, clock_ms()) ? 0xFF : 0x00);
    }
}
