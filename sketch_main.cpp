/*
 * sketch_main.cpp -- Arduino-specific part of the ANT61 two-board calculator.
 *
 * NOT compiled on its own: tools/build_sketch.py appends it to the portable
 * modules in src/ to make the single-file sketch
 * arduino/ANT61_Calculator/ANT61_Calculator.ino (TinkerCAD accepts exactly
 * one code file per Arduino).
 *
 * The SAME sketch goes on both Arduinos. Each one is both a requester and a
 * responder (see src/node.h), so whichever one you type into is "Board A":
 *
 *   Serial Monitor -> Arduino A --SoftwareSerial--> Arduino B
 *                     "-sqrt(2+4.25*8)"             evaluates it
 *   Serial Monitor <- Arduino A <--SoftwareSerial-- Arduino B
 *                     "= -6.0"                      returns the result
 *
 * Wiring (TinkerCAD or real boards):
 *   A pin 3 (TX) -> B pin 2 (RX)      A pin 2 (RX) <- B pin 3 (TX)
 *   A GND -------- B GND
 * Optional extras (the sketch works without them):
 *   pin 5 -> 220 ohm -> green LED -> GND   (good result)
 *   pin 6 -> 220 ohm -> red LED   -> GND   (error / timeout)
 *   pin 4 -> push button -> GND            (sends -sqrt(2+4.25*8))
 *   built-in LED pin 13                    (link activity)
 *
 * Serial Monitor commands (9600 baud):
 *   <expression>      send to the other board and print its answer
 *   :local <expr>     evaluate on this board (no link)
 *   :ping             check the link
 *   :selftest         run built-in test vectors through the link
 *   :stats            link counters
 *   :help
 *
 * Memory: the Uno has 2048 bytes of RAM, so every constant string is kept
 * in flash with F() / PROGMEM, and there is no String class and no malloc.
 */
#include <SoftwareSerial.h>
#include <string.h>

#include "console.h"
#include "eval.h"
#include "fmt.h"
#include "node.h"

#define FW_VERSION       "2.0.0-arduino"
#define CONSOLE_BAUD     9600L
#define LINK_BAUD        9600L   /* SoftwareSerial is reliable up to ~38400 on
                                    a 16 MHz Uno; 9600 leaves a wide margin */
#define PIN_LINK_RX      2
#define PIN_LINK_TX      3
#define PIN_BUTTON       4
#define PIN_LED_OK       5
#define PIN_LED_ERR      6
#define PIN_LED_ACT      LED_BUILTIN
#define BUTTON_DEBOUNCE_MS 50u

static SoftwareSerial link_port(PIN_LINK_RX, PIN_LINK_TX);
static node_t    node;
static console_t con;

/* The request in flight, kept for error carets and self-test checks */
static char    pending_expr[EVAL_MAX_EXPR_LEN + 1];
static uint8_t pending_len;

/* ------------------------------------------------------------------ */
/* LEDs: non-blocking flashes                                          */
/* ------------------------------------------------------------------ */
static const uint8_t LED_PINS[3] = { PIN_LED_ACT, PIN_LED_OK, PIN_LED_ERR };
enum { LED_ACT = 0, LED_OK = 1, LED_ERR = 2 };
static uint32_t led_off_at[3];

static void led_flash(uint8_t which, uint16_t ms)
{
    digitalWrite(LED_PINS[which], HIGH);
    uint32_t t = millis() + ms;
    led_off_at[which] = t ? t : 1;           /* 0 means "not flashing" */
}

static void leds_poll(void)
{
    uint32_t now = millis();
    for (uint8_t i = 0; i < 3; i++) {
        if (led_off_at[i] && (int32_t)(now - led_off_at[i]) >= 0) {
            digitalWrite(LED_PINS[i], LOW);
            led_off_at[i] = 0;
        }
    }
}

/* ------------------------------------------------------------------ */
/* Console output helpers                                              */
/* ------------------------------------------------------------------ */
static void prompt(void) { Serial.print(F("> ")); }

static void print_value(eval_real_t v)
{
    char num[FMT_REAL_BUF_SIZE];
    fmt_real(v, num, sizeof num);
    Serial.print(F("= "));
    Serial.print(num);
}

static void print_status(eval_status_t st)
{
    char text[EVAL_STATUS_TEXT_MAX];
    eval_status_text(st, text, sizeof text);
    Serial.print(text);
}

/* "error: <reason> at position N", then the expression and a caret. */
static void print_eval_error(const eval_result_t *r, const char *expr, size_t len)
{
    Serial.print(F("error: "));
    print_status(r->status);
    if (expr != NULL && len > 0 && r->err_pos < len) {
        Serial.print(F(" at position "));
        Serial.println((unsigned)r->err_pos + 1u);
        Serial.print(F("  "));
        Serial.write((const uint8_t *)expr, len);
        Serial.println();
        Serial.print(F("  "));
        for (unsigned i = 0; i < r->err_pos; i++) { Serial.print(' '); }
        Serial.print('^');
    }
    Serial.println();
}

/* ------------------------------------------------------------------ */
/* Self test: known expressions through the real link                  */
/* ------------------------------------------------------------------ */
static const char SELFTEST[][18] PROGMEM = {
    "-sqrt(2+4.25*8)", "1+2*3", "(1+2)*3", "10-4-3", "7/2", "sqrt(2)",
    "-2^2", "2^3^2", "abs(-3)", "1e3/8", "((((1+1))))", "3*-2",
    "1/0", "sqrt(-1)", "(1+2", "1+", "2$", "foo(1)", "1e39",
};
#define N_SELFTEST (sizeof(SELFTEST) / sizeof(SELFTEST[0]))

static uint8_t st_active, st_index, st_pass, st_fail;

static void send_expr(const char *expr, size_t len);

static void selftest_next(void)
{
    if (st_index >= N_SELFTEST) {
        Serial.print(F("selftest: "));
        Serial.print(st_pass);
        Serial.print(F(" passed, "));
        Serial.print(st_fail);
        Serial.println(st_fail ? F(" failed -> FAIL") : F(" failed -> PASS"));
        st_active = 0;
        prompt();
        return;
    }
    char e[sizeof(SELFTEST[0])];
    strcpy_P(e, SELFTEST[st_index]);
    Serial.print('[');
    Serial.print(st_index + 1);
    Serial.print(F("] "));
    Serial.print(e);
    Serial.print(F("  "));
    send_expr(e, strlen(e));
}

/* ------------------------------------------------------------------ */
/* Node callbacks                                                      */
/* ------------------------------------------------------------------ */
static void link_write(void *ctx, const uint8_t *d, size_t n)
{
    (void)ctx;
    led_flash(LED_ACT, 60);
    link_port.write(d, n);     /* SoftwareSerial: blocks ~1 ms per byte */
}

static uint32_t now_ms(void *ctx) { (void)ctx; return millis(); }

static void on_reply(void *ctx, const node_reply_t *r)
{
    (void)ctx;
    if (r->kind == NODE_REPLY_TIMEOUT) {
        led_flash(LED_ERR, 500);
        Serial.print(F("error: no reply after "));
        Serial.print(r->attempts);
        Serial.print(F(" attempts ("));
        Serial.print(r->rtt_ms);
        Serial.println(F(" ms). Check pin 3 -> pin 2, pin 2 <- pin 3 and GND."));
        if (st_active) { st_fail++; st_index++; selftest_next(); return; }
        prompt();
        return;
    }
    if (r->kind == NODE_REPLY_PONG) {
        led_flash(LED_OK, 200);
        Serial.print(F("pong ("));
        Serial.print(r->rtt_ms);
        Serial.print(F(" ms, "));
        Serial.print(r->attempts);
        Serial.println(r->attempts == 1 ? F(" attempt)") : F(" attempts)"));
        prompt();
        return;
    }

    if (st_active) {
        /* Both boards run the same evaluator, so the remote answer must
         * match a local evaluation bit for bit. */
        eval_result_t local = eval_expression(pending_expr, pending_len);
        bool ok = (local.status == r->result.status) &&
                  (local.status != EVAL_OK || local.value == r->result.value);
        if (r->result.status == EVAL_OK) { print_value(r->result.value); }
        else { Serial.print('('); print_status(r->result.status); Serial.print(')'); }
        Serial.println(ok ? F("  PASS") : F("  FAIL"));
        if (ok) { st_pass++; } else { st_fail++; }
        st_index++;
        selftest_next();
        return;
    }

    if (r->result.status == EVAL_OK) {
        led_flash(LED_OK, 300);
        print_value(r->result.value);
        Serial.print(F("   [seq "));
        Serial.print(r->seq);
        Serial.print(F(", "));
        Serial.print(r->attempts);
        Serial.print(r->attempts == 1 ? F(" attempt, ") : F(" attempts, "));
        Serial.print(r->rtt_ms);
        Serial.println(F(" ms]"));
    } else {
        led_flash(LED_ERR, 300);
        print_eval_error(&r->result, pending_expr, pending_len);
    }
    prompt();
}

/* This board evaluated something for the other board. */
static void on_served(void *ctx, const char *expr, size_t len, const eval_result_t *r)
{
    (void)ctx;
    Serial.print(F("\n[peer asked] "));
    Serial.write((const uint8_t *)expr, len);
    Serial.print(F("  "));
    if (r->status == EVAL_OK) { print_value(r->value); }
    else                      { Serial.print(F("-> error: ")); print_status(r->status); }
    Serial.println();
    if (!node_busy(&node) && !st_active) { prompt(); }
}

/* ------------------------------------------------------------------ */
/* Commands                                                            */
/* ------------------------------------------------------------------ */
static void send_expr(const char *expr, size_t len)
{
    node_status_t st = node_request_eval(&node, expr, len);
    if (st == NODE_OK) {
        memcpy(pending_expr, expr, len);
        pending_expr[len] = '\0';
        pending_len = (uint8_t)len;
    } else if (st == NODE_BUSY) {
        Serial.println(F("busy: still waiting for the previous answer"));
    } else if (st == NODE_TOO_LONG) {
        Serial.print(F("error: expression longer than "));
        Serial.print((unsigned)EVAL_MAX_EXPR_LEN);
        Serial.println(F(" characters"));
        prompt();
    } else {
        Serial.println(F("error: could not send"));
        prompt();
    }
}

static void print_counter(const __FlashStringHelper *label, uint32_t v)
{
    Serial.print(label);
    Serial.print(v);
}

static void print_stats(void)
{
    const node_stats_t *s = node_get_stats(&node);
    print_counter(F("frames rx "), s->frames_rx);
    print_counter(F("  tx "), s->frames_tx);
    print_counter(F("\nerrors crc "), s->crc_errors);
    print_counter(F("  len "), s->len_errors);
    print_counter(F("  partial "), s->partial_timeouts);
    print_counter(F("\nrequester ok "), s->requests_ok);
    print_counter(F("  failed "), s->requests_failed);
    print_counter(F("  retransmits "), s->retransmits);
    print_counter(F("  naks rx "), s->naks_rx);
    print_counter(F("  stale "), s->stale_replies);
    print_counter(F("\nresponder served "), s->requests_served);
    print_counter(F("  duplicates "), s->duplicates_served);
    print_counter(F("  naks tx "), s->naks_tx);
    print_counter(F("\nlink rx overflow "), link_port.overflow() ? 1 : 0);
    Serial.println();
}

static void print_help(void)
{
    Serial.println(F("Type an expression and press Send/Enter: the OTHER board evaluates it."));
    Serial.println(F("  operators + - * / ^   brackets ( )   functions sqrt() abs()"));
    Serial.println(F("  :local <expr>  evaluate here    :ping  link check"));
    Serial.println(F("  :selftest      test vectors     :stats counters"));
    Serial.println(F("  button (pin 4) sends -sqrt(2+4.25*8)"));
}

static void on_line(void *ctx, char *line, size_t len, int too_long)
{
    (void)ctx;
    if (too_long) {
        Serial.println(F("error: line too long, ignored"));
        prompt();
        return;
    }
    while (len > 0 && line[0] == ' ') { line++; len--; }
    while (len > 0 && line[len - 1] == ' ') { line[--len] = '\0'; }

    /* Serial monitors do not show what was sent, so echo it */
    Serial.println(line);

    if (len == 0)                      { prompt(); return; }
    if (st_active)                     { Serial.println(F("busy: selftest running")); return; }
    if (strcmp_P(line, PSTR(":help")) == 0)  { print_help(); prompt(); return; }
    if (strcmp_P(line, PSTR(":stats")) == 0) { print_stats(); prompt(); return; }
    if (strcmp_P(line, PSTR(":ping")) == 0) {
        if (node_request_ping(&node) != NODE_OK) { Serial.println(F("busy")); }
        return;
    }
    if (strcmp_P(line, PSTR(":selftest")) == 0) {
        if (node_busy(&node)) { Serial.println(F("busy")); return; }
        st_active = 1; st_index = 0; st_pass = 0; st_fail = 0;
        selftest_next();
        return;
    }
    if (strncmp_P(line, PSTR(":local "), 7) == 0) {
        const char *e = line + 7;
        size_t n = len - 7;
        eval_result_t r = eval_expression(e, n);
        if (r.status == EVAL_OK) { print_value(r.value); Serial.println(F("   [local]")); }
        else                     { print_eval_error(&r, e, n); }
        prompt();
        return;
    }
    if (line[0] == ':') {
        Serial.println(F("unknown command, try :help"));
        prompt();
        return;
    }
    send_expr(line, len);
}

/* ------------------------------------------------------------------ */
/* Arduino entry points                                                */
/* ------------------------------------------------------------------ */
void setup()
{
    Serial.begin(CONSOLE_BAUD);
    link_port.begin(LINK_BAUD);

    for (uint8_t i = 0; i < 3; i++) {
        pinMode(LED_PINS[i], OUTPUT);
        digitalWrite(LED_PINS[i], LOW);
    }
    pinMode(PIN_BUTTON, INPUT_PULLUP);   /* button to GND: pressed = LOW */

    node_io_t nio;
    nio.write     = link_write;
    nio.now_ms    = now_ms;
    nio.on_reply  = on_reply;
    nio.on_served = on_served;
    nio.ctx       = NULL;
    node_init(&node, &nio, 0);

    console_io_t cio;
    cio.on_line = on_line;
    cio.ctx     = NULL;
    console_init(&con, &cio);

    Serial.println();
    Serial.println(F("ANT61 two-board calculator v" FW_VERSION
                     "  (link: SoftwareSerial pins 2/3 @ 9600)"));
    print_help();
    prompt();
}

void loop()
{
    static uint8_t  last_button = HIGH;
    static uint32_t last_button_ms;

    while (link_port.available() > 0) {
        uint8_t b = (uint8_t)link_port.read();
        node_rx_bytes(&node, &b, 1);
    }
    while (Serial.available() > 0) {
        console_feed(&con, (char)Serial.read(), millis());
    }
    console_poll(&con, millis());

    /* Button: act on the HIGH -> LOW edge, ignoring bounces */
    uint8_t b = (uint8_t)digitalRead(PIN_BUTTON);
    if (b != last_button && (uint32_t)(millis() - last_button_ms) >= BUTTON_DEBOUNCE_MS) {
        last_button_ms = millis();
        last_button = b;
        if (b == LOW && !st_active) {
            static const char demo[] = "-sqrt(2+4.25*8)";
            Serial.println(demo);
            send_expr(demo, sizeof demo - 1);
        }
    }

    node_poll(&node);
    leds_poll();
}
