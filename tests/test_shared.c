/* Runs the shared code on a PC:  make test  */
#include "calc.h"
#include "requester.h"
#include "responder.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int checks, failures;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { failures++; \
    printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

/* ---------- Calculator ---------- */
static void expect(const char *text, const char *want)
{
    float v = 0; uint8_t pos; char out[CALC_RESULT_SIZE] = "";
    CalcStatus s = calc_evaluate(text, &v, &pos);
    if (s == CALC_OK) calc_format(v, out);
    CHECK(s == CALC_OK && !strcmp(out, want), "%s gave %s (status %d), wanted %s", text, out, s, want);
}
static void expect_error(const char *text, CalcStatus want, int want_pos)
{
    float v; uint8_t pos = 0;
    CalcStatus s = calc_evaluate(text, &v, &pos);
    CHECK(s == want && pos == want_pos, "'%s' gave status %d at %d, wanted %d at %d", text, s, pos, want, want_pos);
}

static void test_calculator(void)
{
    expect("-sqrt(2+4.25*8)", "-6.0");              /* the example in the brief */
    expect("1+2*3", "7.0");       expect("(1+2)*3", "9.0");
    expect("10-4-3", "3.0");      expect("100/10/5", "2.0");
    expect("2--3", "5.0");        expect("2*-3", "-6.0");
    expect("-----5", "-5.0");     expect("-(2+3)", "-5.0");
    expect("sqrt(sqrt(16))", "2.0"); expect("SQRT( 9 )", "3.0");
    expect(" 1 + 2 ", "3.0");     expect(".5+5.", "5.5");
    expect("1/3", "0.3333333");   expect("0.1+0.2", "0.3");
    expect("0*-1", "0.0");        expect("sqrt(0)", "0.0");
    expect("1234567+1", "1234568.0"); expect("1.99999999", "2.0");
    expect("0.00125", "0.00125"); expect("0.09999999", "0.09999999");
    expect("123456*1000", "1.23456e8"); expect("1.5e-7", "1.5e-7");
    expect("2e3", "2000.0");      expect("3e38/10", "3.0e37");
    expect("999999.96", "1000000.0");   /* seven digits */
    expect("((((((((((7))))))))))", "7.0");         /* exactly CALC_MAX_DEPTH */

    expect_error("", CALC_ERR_SYNTAX, 0);           expect_error("2+", CALC_ERR_SYNTAX, 2);
    expect_error("*2", CALC_ERR_SYNTAX, 0);         expect_error("2 3", CALC_ERR_SYNTAX, 2);
    expect_error("2(3)", CALC_ERR_SYNTAX, 1);       expect_error("1.2.3", CALC_ERR_SYNTAX, 3);
    expect_error(".", CALC_ERR_SYNTAX, 0);          expect_error("()", CALC_ERR_SYNTAX, 1);
    expect_error("2e", CALC_ERR_SYNTAX, 2);         expect_error("2$3", CALC_ERR_SYNTAX, 1);
    expect_error("(1+2", CALC_ERR_BRACKET, 4);      expect_error("1+2)", CALC_ERR_BRACKET, 3);
    expect_error("cos(1)", CALC_ERR_NAME, 0);       expect_error("sqr(4)", CALC_ERR_NAME, 0);
    expect_error("sqrt 4", CALC_ERR_SYNTAX, 5);
    expect_error("1/0", CALC_ERR_DIV_ZERO, 1);      expect_error("1/(2-2)", CALC_ERR_DIV_ZERO, 1);
    expect_error("2+sqrt(-1)", CALC_ERR_NEG_SQRT, 2);
    expect_error("1e38*10", CALC_ERR_OVERFLOW, 4);  expect_error("1e99", CALC_ERR_OVERFLOW, 0);
    expect_error("(((((((((((7)))))))))))", CALC_ERR_DEPTH, 10);
}

/* Builds a random expression as text while working out the answer in double. */
static double random_expr(char **out, int depth)
{
    int kind = depth <= 0 ? 0 : rand() % 7;
    double a, b;
    char *start;
    if (kind <= 1) {
        a = (rand() % 100000) / 100.0;
        *out += sprintf(*out, "%.2f", a);
        return a;
    }
    if (kind == 2) { *out += sprintf(*out, "-("); a = random_expr(out, depth - 1); *out += sprintf(*out, ")"); return -a; }
    if (kind == 3) {
        *out += sprintf(*out, "sqrt("); start = *out;
        a = random_expr(out, depth - 1);
        if (a < 0) { *out = start; a = 2; *out += sprintf(*out, "2"); }
        *out += sprintf(*out, ")"); return sqrt(a);
    }
    *out += sprintf(*out, "("); a = random_expr(out, depth - 1);
    **out = "+*/"[kind - 4]; (*out)++;
    b = random_expr(out, depth - 1); *out += sprintf(*out, ")");
    return kind == 4 ? a + b : kind == 5 ? a * b : a / b;
}

static void test_random_expressions(void)
{
    int done = 0;
    while (done < 100000) {
        char text[4096], *end = text, printed[CALC_RESULT_SIZE];
        double want = random_expr(&end, 4); float v = 0; uint8_t pos;
        CalcStatus s;
        *end = '\0';
        if (end - text > 250 || !isfinite(want) || fabs(want) > 1e30 || (want != 0 && fabs(want) < 1e-20)) continue;
        s = calc_evaluate(text, &v, &pos);
        if (s == CALC_ERR_DIV_ZERO) continue;    /* 0.00 as a divisor */
        done++;
        CHECK(s == CALC_OK && fabs(v - want) <= 1e-4 * fabs(want) + 1e-3, "%s = %g, wanted %g (status %d)", text, v, want, s);
        calc_format(v, printed);
        CHECK(strlen(printed) < CALC_RESULT_SIZE && fabs(atof(printed) - v) <= (strchr(printed, 'e') ? 5.1e-6 : 5.1e-7) * fabs(v),
              "format of %.9g gave %s", v, printed);
    }
}

/* Any bytes at all must produce a status, never a crash (run with sanitizers). */
static void test_random_garbage(void)
{
    static const char set[] = "0123456789.+-*/()sqrte \t$";
    for (int i = 0; i < 300000; i++) {
        char text[FRAME_MAX_PAYLOAD + 1]; float v; uint8_t pos; char out[CALC_RESULT_SIZE];
        int n = rand() % FRAME_MAX_PAYLOAD;
        for (int j = 0; j < n; j++) text[j] = (i & 1) ? set[rand() % (sizeof set - 1)] : (char)(1 + rand() % 255);
        text[n] = '\0';
        if (calc_evaluate(text, &v, &pos) == CALC_OK) CHECK(calc_format(v, out) < CALC_RESULT_SIZE, "long output");
        else CHECK(pos <= n, "position %d past end %d", pos, n);
    }
}

/* ---------- Frames ---------- */
static FrameEvent feed(FrameReceiver *rx, const uint8_t *d, int n)
{
    FrameEvent last = FRAME_NONE;
    for (int i = 0; i < n; i++) { FrameEvent e = frame_receive(rx, d[i], 0); if (e != FRAME_NONE) last = e; }
    return last;
}

static void test_frames(void)
{
    FrameReceiver rx; uint8_t f[FRAME_MAX_SIZE], n, body[FRAME_MAX_PAYLOAD];
    uint16_t crc = 0xFFFF;
    for (const char *c = "123456789"; *c; c++) crc = frame_crc(crc, (uint8_t)*c);
    CHECK(crc == 0x29B1, "CRC check value was %04X", crc);     /* published check value */

    for (int i = 0; i < FRAME_MAX_PAYLOAD; i++) body[i] = (uint8_t)(i % 5);  /* includes STX and ETX */
    frame_reset(&rx);
    for (int len = 0; len <= FRAME_MAX_PAYLOAD; len++) {
        n = frame_build(f, MSG_RESULT, (uint8_t)len, body, (uint8_t)len);
        CHECK(feed(&rx, f, n) == FRAME_GOOD && rx.length == len && !memcmp(rx.payload, body, len), "length %d", len);
    }
    CHECK(frame_build(f, 1, 1, body, FRAME_MAX_PAYLOAD + 1) == 0, "oversized payload accepted");

    /* Every single and double bit error in a real frame must be caught. */
    n = frame_build(f, MSG_EVALUATE, 7, (const uint8_t *)"-sqrt(2+4.25*8)", 15);
    for (int a = 0; a < n * 8; a++) for (int b = a; b < n * 8; b++) {
        uint8_t g[FRAME_MAX_SIZE]; memcpy(g, f, n);
        g[a / 8] ^= 1 << (a % 8); if (b != a) g[b / 8] ^= 1 << (b % 8);
        frame_reset(&rx);
        CHECK(feed(&rx, g, n) != FRAME_GOOD, "bits %d and %d not caught", a, b);
    }

    /* A length byte bigger than the buffer is refused at once. */
    frame_reset(&rx);
    CHECK(feed(&rx, (const uint8_t[]){FRAME_STX, 81}, 2) == FRAME_BAD, "length 81 accepted");
    /* A half frame is abandoned after a gap, and the next frame is received. */
    frame_reset(&rx); feed(&rx, f, 6);
    CHECK(frame_check_gap(&rx, FRAME_GAP_MS) == FRAME_NONE, "gave up early");
    CHECK(frame_check_gap(&rx, FRAME_GAP_MS + 1) == FRAME_BAD, "never gave up");
    CHECK(feed(&rx, f, n) == FRAME_GOOD, "did not recover");
}

/* ---------- Both boards joined by a simulated, lossy wire ---------- */
static uint32_t now_ms;
static uint8_t  wire_ab[65536], wire_ba[65536];
static uint16_t ab_in, ab_out, ba_in, ba_out;
static int      loss_per_1000, flip_per_1000;
static uint32_t clock_now(void) { return now_ms; }
static void put(uint8_t *wire, uint16_t *in, const uint8_t *d, uint8_t n)
{
    while (n--) {
        uint8_t b = *d++;
        if (rand() % 1000 < loss_per_1000) continue;
        if (rand() % 1000 < flip_per_1000) b ^= 1 << (rand() % 8);
        wire[(*in)++] = b;
    }
}
static void a_send(const uint8_t *d, uint8_t n) { put(wire_ab, &ab_in, d, n); }
static void b_send(const uint8_t *d, uint8_t n) { put(wire_ba, &ba_in, d, n); }

static RequestState run(Requester *a, Responder *b, const char *text, int b_present)
{
    RequestState s;
    CHECK(requester_start(a, text, (uint8_t)strlen(text)), "start refused");
    while ((s = requester_poll(a)) == REQUEST_WAITING) {   /* 1 byte per ms, about 9600 baud */
        now_ms++;
        if (ab_out != ab_in) { uint8_t c = wire_ab[ab_out++]; if (b_present) responder_receive(b, c, now_ms); }
        if (ba_out != ba_in) requester_receive(a, wire_ba[ba_out++]);
        responder_poll(b, now_ms);
    }
    return s;
}

static void test_link(void)
{
    Requester a; Responder b; uint32_t start;
    requester_init(&a, a_send, clock_now); responder_init(&b, b_send);

    CHECK(run(&a, &b, "-sqrt(2+4.25*8)", 1) == REQUEST_RESULT && !strcmp((char *)a.rx.payload, "-6.0"), "clean link");
    CHECK(a.attempts == 1, "%d attempts", a.attempts);
    CHECK(run(&a, &b, "1/0", 1) == REQUEST_REFUSED && a.rx.payload[0] == CALC_ERR_DIV_ZERO && a.attempts == 1, "error reply");

    a.fault = FAULT_CORRUPT; start = now_ms;
    CHECK(run(&a, &b, "1+1", 1) == REQUEST_RESULT && a.attempts == 2, "corrupt");
    CHECK(now_ms - start < REPLY_TIMEOUT_MS, "NAK should beat the timeout");
    a.fault = FAULT_DROP;
    CHECK(run(&a, &b, "1+1", 1) == REQUEST_RESULT && a.attempts == 2, "drop");

    CHECK(run(&a, &b, "1+1", 0) == REQUEST_FAILED && a.attempts == MAX_ATTEMPTS, "missing board");
    CHECK(run(&a, &b, "2+2", 1) == REQUEST_RESULT && !strcmp((char *)a.rx.payload, "4.0"), "recovery");

    /* A late reply to an old request must not be taken as the answer to a new one. */
    { uint8_t old[32], n = frame_build(old, MSG_RESULT, (uint8_t)a.sequence, (const uint8_t *)"9.9", 3);
      b_send(old, n);
      CHECK(run(&a, &b, "3+3", 1) == REQUEST_RESULT && !strcmp((char *)a.rx.payload, "6.0"), "stale reply used"); }

    /* Noisy wire: some requests may fail, but no answer may ever be wrong. */
    { int ok = 0, failed = 0, wrong = 0, retried = 0;
      loss_per_1000 = 5; flip_per_1000 = 5;
      for (int i = 0; i < 20000; i++) {
          char text[32], want[CALC_RESULT_SIZE]; int x = rand() % 1000, y = rand() % 1000;
          sprintf(text, "%d+%d", x, y); sprintf(want, "%d.0", x + y);
          RequestState s = run(&a, &b, text, 1);
          if (s == REQUEST_RESULT && !strcmp((char *)a.rx.payload, want)) ok++;
          else if (s == REQUEST_FAILED) failed++;
          else wrong++;
          if (a.attempts > 1) retried++;
      }
      loss_per_1000 = flip_per_1000 = 0;
      printf("noisy link (1%% of bytes lost or changed): %d right, %d needed a retry, %d gave up, %d wrong\n", ok, retried, failed, wrong);
      CHECK(wrong == 0, "%d wrong answers", wrong);
      CHECK(ok > 19900, "only %d answered", ok); }
}

int main(void)
{
    srand(61);
    test_calculator(); test_random_expressions(); test_random_garbage(); test_frames(); test_link();
    printf("%d checks, %d failures\n", checks, failures);
    return failures != 0;
}
