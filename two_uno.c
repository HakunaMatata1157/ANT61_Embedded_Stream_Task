/**
 * @file  two_uno.c
 * @brief Two-Arduino-Uno simulation of the whole system, using simavr.
 *
 * Loads the SAME compiled sketch (.elf) into two simulated ATmega328P
 * chips at 16 MHz and wires them exactly like the TinkerCAD circuit:
 *
 *     A pin 3 (PD3, TX) ---> B pin 2 (PD2, RX)
 *     A pin 2 (PD2, RX) <--- B pin 3 (PD3, TX)
 *
 * Each chip's hardware UART (the Serial Monitor) is connected to this
 * program, which types commands into it and checks what comes back.
 * This runs the real machine code: Arduino core, SoftwareSerial bit timing,
 * pin-change interrupts, millis(), our protocol and evaluator.
 *
 * It also records the LOWEST stack pointer each chip ever reaches, which
 * is the true worst-case stack use, and fails if the stack comes within
 * STACK_MARGIN_MIN bytes of the static data (.data + .bss).
 *
 * Usage:  two_uno <sketch.elf> <bss_end_address> [transcript.txt]
 * (the Makefile in this folder builds the sketch and runs this.)
 */
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <simavr/avr_ioport.h>
#include <simavr/avr_uart.h>
#include <simavr/sim_avr.h>
#include <simavr/sim_elf.h>

#define F_CPU            16000000UL
#define CYCLES_PER_MS    (F_CPU / 1000UL)
#define CONSOLE_BYTE_CYC (F_CPU / 960UL)       /* 9600 baud = 960 bytes/s */
#define STACK_MARGIN_MIN 150                   /* bytes kept free for ISRs */
#define OUT_CAP          65536

typedef struct {
    const char *name;
    avr_t      *avr;
    char        out[OUT_CAP];       /* everything the board printed */
    size_t      out_len;
    size_t      mark;               /* start of output for current step */
    const char *tx;                 /* text still to type into the board */
    avr_cycle_count_t next_tx;
    uint16_t    min_sp;
    char        line[160];          /* transcript line being collected */
    size_t      line_len;
} board_t;

static board_t A = { .name = "A" }, B = { .name = "B" };
static FILE   *transcript;
static int     failures, checks;
static uint16_t bss_end;

/* ---------------- simavr glue ---------------- */
/* Transcript: each board's output is collected per line, so the two
 * boards' text does not interleave character by character. */
static void flush_line(board_t *b)
{
    if (transcript && b->line_len > 0) {
        fprintf(transcript, "[%s] %.*s\n", b->name, (int)b->line_len, b->line);
    }
    b->line_len = 0;
}

static void uart_out_cb(struct avr_irq_t *irq, uint32_t value, void *param)
{
    (void)irq;
    board_t *b = (board_t *)param;
    if (b->out_len + 1 < OUT_CAP) {
        b->out[b->out_len++] = (char)value;
        b->out[b->out_len] = '\0';
    }
    if (value == '\n') { flush_line(b); return; }
    if (value == '\r') { return; }
    if (b->line_len < sizeof b->line) { b->line[b->line_len++] = (char)value; }
}

typedef struct { avr_t *dst; int pin; } wire_t;
static void wire_cb(struct avr_irq_t *irq, uint32_t value, void *param)
{
    (void)irq;
    wire_t *w = (wire_t *)param;
    avr_raise_irq(avr_io_getirq(w->dst, AVR_IOCTL_IOPORT_GETIRQ('D'), w->pin), value ? 1 : 0);
}

static void load(board_t *b, const char *elf)
{
    elf_firmware_t f;
    memset(&f, 0, sizeof f);
    if (elf_read_firmware(elf, &f) != 0) { fprintf(stderr, "cannot read %s\n", elf); exit(2); }
    strcpy(f.mmcu, "atmega328p");
    f.frequency = F_CPU;
    b->avr = avr_make_mcu_by_name(f.mmcu);
    if (!b->avr) { fprintf(stderr, "simavr has no atmega328p\n"); exit(2); }
    avr_init(b->avr);
    avr_load_firmware(b->avr, &f);
    b->avr->log = 0;

    uint32_t flags = 0;                       /* don't echo UART to stdout */
    avr_ioctl(b->avr, AVR_IOCTL_UART_GET_FLAGS('0'), &flags);
    flags &= ~AVR_UART_FLAG_STDIO;
    avr_ioctl(b->avr, AVR_IOCTL_UART_SET_FLAGS('0'), &flags);
    avr_irq_register_notify(avr_io_getirq(b->avr, AVR_IOCTL_UART_GETIRQ('0'), UART_IRQ_OUTPUT),
                            uart_out_cb, b);
    b->min_sp = 0xFFFF;
}

static uint16_t sp_of(avr_t *avr) { return (uint16_t)(avr->data[0x5D] | (avr->data[0x5E] << 8)); }

static void step_board(board_t *b)
{
    int st = avr_run(b->avr);
    if (st == cpu_Crashed || st == cpu_Done) {
        fprintf(stderr, "board %s stopped (state %d)\n", b->name, st);
        exit(3);
    }
    uint16_t sp = sp_of(b->avr);
    if (sp < b->min_sp && sp > 0x100) b->min_sp = sp;

    /* type queued console text at 9600 baud */
    if (b->tx && *b->tx && b->avr->cycle >= b->next_tx) {
        avr_raise_irq(avr_io_getirq(b->avr, AVR_IOCTL_UART_GETIRQ('0'), UART_IRQ_INPUT),
                      (uint8_t)*b->tx++);
        b->next_tx = b->avr->cycle + CONSOLE_BYTE_CYC;
    }
}

/* Run both chips in lock-step for ms milliseconds of simulated time. */
static void run_ms(uint32_t ms)
{
    avr_cycle_count_t end = A.avr->cycle + (avr_cycle_count_t)ms * CYCLES_PER_MS;
    while (A.avr->cycle < end) {
        if (A.avr->cycle <= B.avr->cycle) step_board(&A); else step_board(&B);
    }
}

/* ---------------- test scenario helpers ---------------- */
static void type_into(board_t *b, const char *text)
{
    flush_line(&A);
    flush_line(&B);
    b->mark = b->out_len;
    b->tx = text;
    b->next_tx = b->avr->cycle;
    if (transcript) {
        fprintf(transcript, "\n----- typed into %s's Serial Monitor: %s%s", b->name, text,
                (strchr(text, '\n') ? "" : "   (no line ending)\n"));
    }
}

static void expect(board_t *b, const char *needle, const char *what)
{
    checks++;
    if (strstr(b->out + b->mark, needle) == NULL) {
        failures++;
        printf("  FAIL %-42s board %s did not print \"%s\"\n", what, b->name, needle);
    } else {
        printf("  ok   %-42s board %s: \"%s\"\n", what, b->name, needle);
    }
}

static void expect_not(board_t *b, const char *needle, const char *what)
{
    checks++;
    if (strstr(b->out + b->mark, needle) != NULL) {
        failures++;
        printf("  FAIL %-42s board %s printed \"%s\"\n", what, b->name, needle);
    } else {
        printf("  ok   %-42s board %s: no \"%s\"\n", what, b->name, needle);
    }
}

int main(int argc, char **argv)
{
    if (argc < 3) { fprintf(stderr, "usage: %s sketch.elf bss_end_hex [transcript]\n", argv[0]); return 2; }
    bss_end = (uint16_t)strtoul(argv[2], NULL, 16);
    if (argc > 3) transcript = fopen(argv[3], "w");

    load(&A, argv[1]);
    load(&B, argv[1]);

    static wire_t a_to_b, b_to_a;
    a_to_b.dst = B.avr; a_to_b.pin = 2;
    b_to_a.dst = A.avr; b_to_a.pin = 2;
    avr_irq_register_notify(avr_io_getirq(A.avr, AVR_IOCTL_IOPORT_GETIRQ('D'), 3), wire_cb, &a_to_b);
    avr_irq_register_notify(avr_io_getirq(B.avr, AVR_IOCTL_IOPORT_GETIRQ('D'), 3), wire_cb, &b_to_a);
    /* idle levels: link lines high, button (pin 4, pull-up) not pressed */
    avr_raise_irq(avr_io_getirq(A.avr, AVR_IOCTL_IOPORT_GETIRQ('D'), 2), 1);
    avr_raise_irq(avr_io_getirq(B.avr, AVR_IOCTL_IOPORT_GETIRQ('D'), 2), 1);
    avr_raise_irq(avr_io_getirq(A.avr, AVR_IOCTL_IOPORT_GETIRQ('D'), 4), 1);
    avr_raise_irq(avr_io_getirq(B.avr, AVR_IOCTL_IOPORT_GETIRQ('D'), 4), 1);

    printf("Two simulated Arduino Unos (ATmega328P @ 16 MHz), same sketch on both\n");

    run_ms(500);
    expect(&A, "ANT61 two-board calculator", "A boots and prints banner");
    expect(&B, "ANT61 two-board calculator", "B boots and prints banner");

    /* 1. The example from the brief, sent with NO line ending (TinkerCAD) */
    type_into(&A, "-sqrt(2+4.25*8)");
    B.mark = B.out_len;
    run_ms(800);
    expect(&A, "= -6.0", "brief example, no line ending");
    expect(&A, "1 attempt", "  ... first attempt");
    expect(&B, "[peer asked] -sqrt(2+4.25*8)  = -6.0", "  ... B evaluated it");

    /* 2. With a newline (Arduino IDE / PuTTY style) */
    type_into(&A, "(1+2)*3\n");
    run_ms(600);
    expect(&A, "= 9.0", "newline-terminated input");

    /* 3. Error reporting with position */
    type_into(&A, "1/(3-3)\n");
    run_ms(600);
    expect(&A, "error: division by zero at position 2", "division by zero");
    type_into(&A, "sqrt(-1)\n");
    run_ms(600);
    expect(&A, "error: math domain error", "sqrt of negative");

    /* 4. Symmetric firmware: B asks A */
    type_into(&B, "2*21\n");
    A.mark = A.out_len;
    run_ms(600);
    expect(&B, "= 42.0", "B as requester");
    expect(&A, "[peer asked] 2*21", "  ... A evaluated it");

    /* 5. Worst-case stack: maximum nesting evaluated by B via the link */
    type_into(&A, "(((((((((((((((1)))))))))))))))\n");        /* 15 levels: allowed */
    run_ms(800);
    expect(&A, "= 1.0", "15 nested brackets over the link");
    type_into(&A, "((((((((((((((((1))))))))))))))))\n");      /* 16: rejected */
    run_ms(800);
    expect(&A, "nested too deeply", "16 nested brackets rejected");
    type_into(&A, "----------------------------------------1\n");
    run_ms(800);
    expect(&A, "nested too deeply", "40 unary minus rejected");
    type_into(&A, "sqrt(sqrt(sqrt(sqrt(sqrt(sqrt(sqrt(65536^2)))))))\n");
    run_ms(800);
    expect(&A, "= 1.18921", "nested functions and power");   /* 2^(32/128) */

    /* 6. Ping, self test and counters */
    type_into(&A, ":ping\n");
    run_ms(500);
    expect(&A, "pong", "ping");
    type_into(&A, ":selftest\n");
    run_ms(8000);
    expect(&A, "selftest: 19 passed, 0 failed -> PASS", "on-target self test (19 vectors)");
    type_into(&A, ":stats\n");
    run_ms(800);
    expect(&A, "errors crc 0", "no CRC errors on a clean link");
    expect(&A, "failed 0", "no failed requests");

    /* 7. Too-long input is refused cleanly */
    type_into(&A, "1+1+1+1+1+1+1+1+1+1+1+1+1+1+1+1+1+1+1+1+1+1+1+1+1+1+1+1+1+1+1\n");
    run_ms(500);
    expect(&A, "error: expression longer than 60", "61-character expression refused");

    /* 8. Cut the link: B is disconnected (its RX held idle), A times out */
    avr_irq_unregister_notify(avr_io_getirq(A.avr, AVR_IOCTL_IOPORT_GETIRQ('D'), 3), wire_cb, &a_to_b);
    type_into(&A, "5*5\n");
    run_ms(3000);
    expect(&A, "error: no reply after 4 attempts", "link cut -> clean timeout");
    /* reconnect: works again without a reset */
    avr_irq_register_notify(avr_io_getirq(A.avr, AVR_IOCTL_IOPORT_GETIRQ('D'), 3), wire_cb, &a_to_b);
    type_into(&A, "5*5\n");
    run_ms(800);
    expect(&A, "= 25.0", "link restored -> works again");
    expect_not(&A, "busy", "  ... no stuck state");

    /* ---- stack report ---- */
    int free_a = (int)A.min_sp - (int)bss_end, free_b = (int)B.min_sp - (int)bss_end;
    printf("\nRAM: static data ends at 0x%04X. Lowest stack pointer: A 0x%04X, B 0x%04X\n",
           bss_end, A.min_sp, B.min_sp);
    printf("     => peak stack use A %d bytes, B %d bytes; free at worst A %d, B %d bytes\n",
           0x8FF - A.min_sp, 0x8FF - B.min_sp, free_a, free_b);
    checks++;
    if (free_a < STACK_MARGIN_MIN || free_b < STACK_MARGIN_MIN) {
        failures++;
        printf("  FAIL stack margin below %d bytes\n", STACK_MARGIN_MIN);
    } else {
        printf("  ok   stack margin >= %d bytes on both boards\n", STACK_MARGIN_MIN);
    }

    flush_line(&A);
    flush_line(&B);
    if (transcript) fclose(transcript);
    printf("\nsim: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
