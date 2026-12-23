/*
 * ANT61 two-board calculator -- single-file Arduino sketch.
 *
 * GENERATED FILE: do not edit. Edit the files in src/ or arduino/sketch_main.cpp,
 * then run:  python tools/build_sketch.py
 *
 * Paste this whole file into the Code panel (Text mode) of BOTH Arduinos
 * in TinkerCAD, or open it in the Arduino IDE for a real Uno.
 */
#include <SoftwareSerial.h>
#include <avr/pgmspace.h>
#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* ===== src/eval.h ===== */
#ifndef EVAL_H
#define EVAL_H

typedef float eval_real_t;

#ifndef EVAL_MAX_EXPR_LEN
#define EVAL_MAX_EXPR_LEN   60u
#endif

#ifndef EVAL_MAX_DEPTH
#define EVAL_MAX_DEPTH      16u
#endif

typedef enum {
    EVAL_OK = 0,
    EVAL_ERR_EMPTY          = 1,
    EVAL_ERR_SYNTAX         = 2,
    EVAL_ERR_BAD_CHAR       = 3,
    EVAL_ERR_PAREN          = 4,
    EVAL_ERR_UNKNOWN_FUNC   = 5,
    EVAL_ERR_DIV_ZERO       = 6,
    EVAL_ERR_DOMAIN         = 7,
    EVAL_ERR_OVERFLOW       = 8,
    EVAL_ERR_TOO_DEEP       = 9,
    EVAL_ERR_TOO_LONG       = 10,
    EVAL_ERR_BAD_NUMBER     = 11,
    EVAL_ERR_COUNT
} eval_status_t;

typedef struct {
    eval_status_t status;
    eval_real_t   value;
    uint16_t      err_pos;
} eval_result_t;

eval_result_t eval_expression(const char *expr, size_t len);

size_t eval_status_text(eval_status_t status, char *buf, size_t size);

#define EVAL_STATUS_TEXT_MAX 32u

#endif

/* ===== src/fmt.h ===== */
#ifndef FMT_H
#define FMT_H

#define FMT_SIG_DIGITS 6

#define FMT_REAL_BUF_SIZE 16u

size_t fmt_real(float v, char *buf, size_t size);

#endif

/* ===== src/proto.h ===== */
#ifndef PROTO_H
#define PROTO_H

#define PROTO_SOF           0x02u

#ifndef PROTO_MAX_PAYLOAD
#define PROTO_MAX_PAYLOAD   64u
#endif
#define PROTO_HEADER_LEN    4u
#define PROTO_OVERHEAD      (PROTO_HEADER_LEN + 2u)
#define PROTO_MAX_FRAME     (PROTO_MAX_PAYLOAD + PROTO_OVERHEAD)

typedef enum {
    PROTO_MSG_EVAL_REQ = 0x01,
    PROTO_MSG_EVAL_RSP = 0x02,
    PROTO_MSG_PING     = 0x05,
    PROTO_MSG_PONG     = 0x06,
    PROTO_MSG_NAK      = 0x15
} proto_msg_t;

typedef enum {
    PROTO_ERR_NONE     = 0,
    PROTO_ERR_CRC      = 1,
    PROTO_ERR_LEN      = 2,
    PROTO_ERR_TYPE     = 3,
    PROTO_ERR_PAYLOAD  = 4,
    PROTO_ERR_TIMEOUT  = 5
} proto_err_t;

#define PROTO_EVAL_RSP_LEN  6u

typedef struct {
    uint8_t        type;
    uint8_t        seq;
    uint8_t        len;
    const uint8_t *payload;
    uint16_t       crc;
} proto_frame_t;

typedef void (*proto_frame_cb)(void *ctx, const proto_frame_t *frame);

typedef void (*proto_error_cb)(void *ctx, proto_err_t err);

typedef struct {
    uint8_t        raw[PROTO_MAX_FRAME];
    size_t         raw_len;
    size_t         expected;
    proto_frame_t  frame;
    proto_frame_cb on_frame;
    proto_error_cb on_error;
    void          *ctx;
} proto_decoder_t;

uint16_t proto_crc16(uint16_t crc, const uint8_t *data, size_t len);
#define PROTO_CRC16_INIT 0xFFFFu

size_t proto_encode(uint8_t type, uint8_t seq,
                    const uint8_t *payload, size_t len,
                    uint8_t *out, size_t out_size);

void proto_decoder_init(proto_decoder_t *d, proto_frame_cb on_frame,
                        proto_error_cb on_error, void *ctx);

void proto_decoder_feed(proto_decoder_t *d, uint8_t byte);

int proto_decoder_reset(proto_decoder_t *d);

int proto_decoder_busy(const proto_decoder_t *d);

void  proto_put_f32(uint8_t *dst, float v);
float proto_get_f32(const uint8_t *src);

#endif

/* ===== src/node.h ===== */
#ifndef NODE_H
#define NODE_H

#define NODE_REPLY_TIMEOUT_MS   500u
#define NODE_MAX_ATTEMPTS       4u
#define NODE_INTERBYTE_TIMEOUT_MS 30u
#define NODE_FAST_RETRY_MS      40u

typedef enum {
    NODE_OK = 0,
    NODE_BUSY,
    NODE_TOO_LONG,
    NODE_BAD_ARG
} node_status_t;

typedef enum {
    NODE_REPLY_RESULT,
    NODE_REPLY_PONG,
    NODE_REPLY_TIMEOUT
} node_reply_kind_t;

typedef struct {
    node_reply_kind_t kind;
    eval_result_t     result;
    uint8_t           seq;
    uint8_t           attempts;
    uint32_t          rtt_ms;
} node_reply_t;

typedef struct {
    void     (*write)(void *ctx, const uint8_t *data, size_t len);
    uint32_t (*now_ms)(void *ctx);
    void     (*on_reply)(void *ctx, const node_reply_t *reply);

    void     (*on_served)(void *ctx, const char *expr, size_t len,
                          const eval_result_t *result);
    void     *ctx;
} node_io_t;

typedef struct {
    uint32_t frames_rx;
    uint32_t frames_tx;
    uint32_t crc_errors;
    uint32_t len_errors;
    uint32_t partial_timeouts;
    uint32_t retransmits;
    uint32_t naks_tx;
    uint32_t naks_rx;
    uint32_t duplicates_served;
    uint32_t stale_replies;
    uint32_t requests_served;
    uint32_t requests_ok;
    uint32_t requests_failed;
} node_stats_t;

typedef struct {
    node_io_t       io;
    proto_decoder_t dec;
    node_stats_t    stats;
    uint8_t         next_seq;
    uint32_t        last_rx_ms;
    uint32_t        last_nak_ms;
    int             nak_sent;

    struct {
        int      active;
        uint8_t  seq;
        uint8_t  expect_type;
        uint8_t  attempts;
        uint32_t first_sent_ms;
        uint32_t deadline_ms;
        int      fast_armed;
        uint8_t  frame[PROTO_MAX_FRAME];
        size_t   frame_len;
    } pend;

    struct {
        int      valid;
        uint8_t  req_type;
        uint8_t  req_seq;
        uint16_t req_crc;
        uint8_t  frame[PROTO_OVERHEAD + PROTO_EVAL_RSP_LEN];
        size_t   frame_len;
    } cache;
} node_t;

void node_init(node_t *n, const node_io_t *io, uint8_t first_seq);

void node_rx_bytes(node_t *n, const uint8_t *data, size_t len);

void node_poll(node_t *n);

node_status_t node_request_eval(node_t *n, const char *expr, size_t len);
node_status_t node_request_ping(node_t *n);

int node_busy(const node_t *n);
const node_stats_t *node_get_stats(const node_t *n);

#endif

/* ===== src/console.h ===== */
#ifndef CONSOLE_H
#define CONSOLE_H

#define CONSOLE_LINE_MAX 64u
#define CONSOLE_IDLE_MS  150u

typedef struct {

    void (*on_line)(void *ctx, char *line, size_t len, int too_long);
    void *ctx;
} console_io_t;

typedef struct {
    console_io_t io;
    char         line[CONSOLE_LINE_MAX + 1];
    size_t       len;
    int          pending;
    int          last_was_cr;
    int          overflowed;
    uint32_t     last_char_ms;
} console_t;

void console_init(console_t *c, const console_io_t *io);

void console_feed(console_t *c, char ch, uint32_t now_ms);

void console_poll(console_t *c, uint32_t now_ms);

#endif

/* ===== private types of the modules below (hoisted) ===== */
/* from eval.c */
typedef struct {
    const char   *s;       /* input characters                         */
    size_t        len;     /* number of valid characters               */
    size_t        pos;     /* index of next character to read          */
    unsigned      depth;   /* current nesting depth                    */
    eval_status_t status;  /* first error, or EVAL_OK                  */
    size_t        err_pos; /* where the first error was detected       */
} parser_t;

/* from eval.c */
typedef enum { FN_SQRT, FN_ABS, FN_NONE } func_t;

/* from fmt.c */
typedef struct { char *buf; size_t size; size_t len; int overflow; } sb_t;

/* ===== src/eval.c ===== */
#if defined(__AVR__)

  #define R_SQRT(x)       ((eval_real_t)sqrt(x))
  #define R_POW(x, y)     ((eval_real_t)pow((x), (y)))
  #define R_FABS(x)       ((eval_real_t)fabs(x))
  #define R_FLOOR(x)      ((eval_real_t)floor(x))
  #define R_STRTO(s)      ((eval_real_t)strtod((s), NULL))
  #define EVAL_FLASH      PROGMEM
  #define FLASH_STRCPY(d, s, n) do { strncpy_P((d), (s), (n)); } while (0)
  #define FLASH_PTR(p)    ((const char *)pgm_read_word(&(p)))
#else
  #define R_SQRT(x)       sqrtf(x)
  #define R_POW(x, y)     powf((x), (y))
  #define R_FABS(x)       fabsf(x)
  #define R_FLOOR(x)      floorf(x)
  #define R_STRTO(s)      strtof((s), NULL)
  #define EVAL_FLASH
  #define FLASH_STRCPY(d, s, n) do { strncpy((d), (s), (n)); } while (0)
  #define FLASH_PTR(p)    (p)
#endif

#if defined(__GNUC__)
  #define EVAL_NOINLINE __attribute__((noinline))
#else
  #define EVAL_NOINLINE
#endif

static int is_finite(eval_real_t v) { return (v - v) == (eval_real_t)0; }

static int is_digit(char c) { return c >= '0' && c <= '9'; }
static int is_alpha(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
static int is_space(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }
static char to_lower(char c) { return (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c; }

static void fail(parser_t *p, eval_status_t st, size_t at)
{
    if (p->status == EVAL_OK) {
        p->status  = st;
        p->err_pos = at;
    }
}

static char peek(parser_t *p)
{
    while (p->pos < p->len && is_space(p->s[p->pos])) {
        p->pos++;
    }
    return (p->pos < p->len) ? p->s[p->pos] : '\0';
}

static int enter(parser_t *p)
{
    if (++p->depth > EVAL_MAX_DEPTH) {
        fail(p, EVAL_ERR_TOO_DEEP, p->pos);
        return 0;
    }
    return 1;
}
static void leave(parser_t *p) { p->depth--; }

static void fail_unexpected(parser_t *p)
{
    char c = peek(p);
    if (c == '\0') {
        fail(p, EVAL_ERR_SYNTAX, p->pos);
    } else if (c == ')') {
        fail(p, EVAL_ERR_PAREN, p->pos);
    } else if (strchr("+-*/^.,", c) != NULL) {
        fail(p, EVAL_ERR_SYNTAX, p->pos);
    } else {
        fail(p, EVAL_ERR_BAD_CHAR, p->pos);
    }
}

static eval_real_t parse_expr(parser_t *p);
static eval_real_t parse_unary(parser_t *p);

static EVAL_NOINLINE eval_real_t parse_number(parser_t *p)
{
    char   buf[24];
    size_t start = p->pos;
    size_t i     = p->pos;
    int    digits = 0;

    while (i < p->len && is_digit(p->s[i])) { i++; digits++; }
    if (i < p->len && p->s[i] == '.') {
        i++;
        while (i < p->len && is_digit(p->s[i])) { i++; digits++; }
    }
    if (digits == 0) {
        fail(p, EVAL_ERR_BAD_NUMBER, start);
        return 0;
    }
    if (i < p->len && (p->s[i] == 'e' || p->s[i] == 'E')) {
        size_t j = i + 1;
        int exp_digits = 0;
        if (j < p->len && (p->s[j] == '+' || p->s[j] == '-')) { j++; }
        while (j < p->len && is_digit(p->s[j])) { j++; exp_digits++; }
        if (exp_digits == 0) {
            fail(p, EVAL_ERR_BAD_NUMBER, start);
            return 0;
        }
        i = j;
    }

    if (i < p->len && (p->s[i] == '.' || is_digit(p->s[i]))) {
        fail(p, EVAL_ERR_BAD_NUMBER, start);
        return 0;
    }
    if (i - start >= sizeof(buf)) {
        fail(p, EVAL_ERR_BAD_NUMBER, start);
        return 0;
    }
    memcpy(buf, &p->s[start], i - start);
    buf[i - start] = '\0';
    p->pos = i;

    eval_real_t v = R_STRTO(buf);
    if (!is_finite(v)) {
        fail(p, EVAL_ERR_OVERFLOW, start);
        return 0;
    }
    return v;
}

static func_t lookup_func(const char *name, size_t n)
{
    static const struct { const char *name; func_t fn; } table[] = {
        { "sqrt", FN_SQRT },
        { "abs",  FN_ABS  },
    };
    for (size_t k = 0; k < sizeof(table) / sizeof(table[0]); k++) {
        size_t m = strlen(table[k].name);
        if (m != n) { continue; }
        size_t c = 0;
        while (c < n && to_lower(name[c]) == table[k].name[c]) { c++; }
        if (c == n) { return table[k].fn; }
    }
    return FN_NONE;
}

static EVAL_NOINLINE eval_real_t parse_function(parser_t *p)
{
    size_t start = p->pos;
    while (p->pos < p->len && is_alpha(p->s[p->pos])) { p->pos++; }

    func_t fn = lookup_func(&p->s[start], p->pos - start);
    if (fn == FN_NONE) {
        fail(p, EVAL_ERR_UNKNOWN_FUNC, start);
        return 0;
    }
    if (peek(p) != '(') {
        fail(p, EVAL_ERR_SYNTAX, p->pos);
        return 0;
    }
    size_t open = p->pos++;
    eval_real_t arg = parse_expr(p);
    if (p->status != EVAL_OK) { return 0; }
    if (peek(p) != ')') {
        fail(p, EVAL_ERR_PAREN, open);
        return 0;
    }
    p->pos++;

    switch (fn) {
    case FN_SQRT:
        if (arg < 0) {
            fail(p, EVAL_ERR_DOMAIN, start);
            return 0;
        }
        return R_SQRT(arg);
    case FN_ABS:
        return R_FABS(arg);
    default:
        return 0;
    }
}

static eval_real_t parse_primary(parser_t *p)
{
    char c = peek(p);

    if (is_digit(c) || c == '.') {
        return parse_number(p);
    }
    if (c == '(') {
        size_t open = p->pos++;
        eval_real_t v = parse_expr(p);
        if (p->status != EVAL_OK) { return 0; }
        if (peek(p) != ')') {
            fail(p, EVAL_ERR_PAREN, open);
            return 0;
        }
        p->pos++;
        return v;
    }
    if (is_alpha(c)) {
        return parse_function(p);
    }
    fail_unexpected(p);
    return 0;
}

static eval_real_t parse_power(parser_t *p)
{
    eval_real_t base = parse_primary(p);
    if (p->status != EVAL_OK) { return 0; }

    if (peek(p) != '^') {
        return base;
    }
    size_t op = p->pos++;
    if (!enter(p)) { return 0; }
    eval_real_t ex = parse_unary(p);
    leave(p);
    if (p->status != EVAL_OK) { return 0; }

    if (base == 0 && ex < 0) {
        fail(p, EVAL_ERR_DIV_ZERO, op);
        return 0;
    }
    if (base < 0 && R_FLOOR(ex) != ex) {
        fail(p, EVAL_ERR_DOMAIN, op);
        return 0;
    }
    eval_real_t r = R_POW(base, ex);
    if (!is_finite(r)) {
        fail(p, EVAL_ERR_OVERFLOW, op);
        return 0;
    }
    return r;
}

static eval_real_t parse_unary(parser_t *p)
{
    char c = peek(p);
    if (c == '+' || c == '-') {
        p->pos++;
        if (!enter(p)) { return 0; }
        eval_real_t v = parse_unary(p);
        leave(p);
        return (c == '-') ? -v : v;
    }
    return parse_power(p);
}

static eval_real_t parse_term(parser_t *p)
{
    eval_real_t acc = parse_unary(p);

    while (p->status == EVAL_OK) {
        char c = peek(p);
        if (c != '*' && c != '/') { break; }
        size_t op = p->pos++;
        eval_real_t rhs = parse_unary(p);
        if (p->status != EVAL_OK) { break; }

        if (c == '*') {
            acc *= rhs;
        } else {
            if (rhs == 0) {
                fail(p, EVAL_ERR_DIV_ZERO, op);
                break;
            }
            acc /= rhs;
        }
        if (!is_finite(acc)) {
            fail(p, EVAL_ERR_OVERFLOW, op);
        }
    }
    return acc;
}

static eval_real_t parse_expr(parser_t *p)
{
    if (!enter(p)) { return 0; }

    eval_real_t acc = parse_term(p);
    while (p->status == EVAL_OK) {
        char c = peek(p);
        if (c != '+' && c != '-') { break; }
        size_t op = p->pos++;
        eval_real_t rhs = parse_term(p);
        if (p->status != EVAL_OK) { break; }
        acc = (c == '+') ? acc + rhs : acc - rhs;
        if (!is_finite(acc)) {
            fail(p, EVAL_ERR_OVERFLOW, op);
        }
    }
    leave(p);
    return acc;
}

eval_result_t eval_expression(const char *expr, size_t len)
{
    eval_result_t res = { EVAL_OK, 0, 0 };
    parser_t p;

    if (expr == NULL) {
        res.status = EVAL_ERR_EMPTY;
        return res;
    }

    size_t n = 0;
    while (n < len && expr[n] != '\0') { n++; }

    if (n > EVAL_MAX_EXPR_LEN) {
        res.status  = EVAL_ERR_TOO_LONG;
        res.err_pos = (uint16_t)EVAL_MAX_EXPR_LEN;
        return res;
    }

    p.s = expr; p.len = n; p.pos = 0; p.depth = 0;
    p.status = EVAL_OK; p.err_pos = 0;

    if (peek(&p) == '\0') {
        res.status = EVAL_ERR_EMPTY;
        return res;
    }

    eval_real_t v = parse_expr(&p);

    if (p.status == EVAL_OK && peek(&p) != '\0') {
        char c = peek(&p);
        if (c == ')')                         fail(&p, EVAL_ERR_PAREN, p.pos);
        else if (is_digit(c) || c == '.' ||
                 is_alpha(c) || c == '(')     fail(&p, EVAL_ERR_SYNTAX, p.pos);
        else if (strchr("+-*/^,", c) != NULL) fail(&p, EVAL_ERR_SYNTAX, p.pos);
        else                                  fail(&p, EVAL_ERR_BAD_CHAR, p.pos);
    }

    res.status  = p.status;
    res.err_pos = (uint16_t)p.err_pos;
    if (p.status == EVAL_OK) {
        res.value = (v == 0) ? 0 : v;
    }
    return res;
}

static const char T_OK[]       EVAL_FLASH = "ok";
static const char T_EMPTY[]    EVAL_FLASH = "empty expression";
static const char T_SYNTAX[]   EVAL_FLASH = "syntax error";
static const char T_CHAR[]     EVAL_FLASH = "invalid character";
static const char T_PAREN[]    EVAL_FLASH = "mismatched bracket";
static const char T_FUNC[]     EVAL_FLASH = "unknown function";
static const char T_DIV0[]     EVAL_FLASH = "division by zero";
static const char T_DOMAIN[]   EVAL_FLASH = "math domain error";
static const char T_RANGE[]    EVAL_FLASH = "result out of range";
static const char T_DEEP[]     EVAL_FLASH = "expression nested too deeply";
static const char T_LONG[]     EVAL_FLASH = "expression too long";
static const char T_NUMBER[]   EVAL_FLASH = "malformed number";
static const char T_UNKNOWN[]  EVAL_FLASH = "unknown error";

static const char *const STATUS_TEXT[EVAL_ERR_COUNT] EVAL_FLASH = {
    T_OK, T_EMPTY, T_SYNTAX, T_CHAR, T_PAREN, T_FUNC, T_DIV0,
    T_DOMAIN, T_RANGE, T_DEEP, T_LONG, T_NUMBER,
};

size_t eval_status_text(eval_status_t status, char *buf, size_t size)
{
    if (buf == NULL || size == 0) { return 0; }
    const char *src = ((unsigned)status < EVAL_ERR_COUNT)
                    ? FLASH_PTR(STATUS_TEXT[status]) : T_UNKNOWN;
    FLASH_STRCPY(buf, src, size - 1);
    buf[size - 1] = '\0';
    return strlen(buf);
}

/* ===== src/fmt.c ===== */
#define SIG FMT_SIG_DIGITS

static const uint32_t M_MIN = 100000uL;
static const uint32_t M_MAX = 1000000uL;

static int exact_scale(float a, int k, uint32_t *out)
{
    uint32_t bits;
    memcpy(&bits, &a, sizeof bits);
    int exp = (int)((bits >> 23) & 0xFFu);
    if (exp == 0 || exp == 0xFF) { return 0; }
    uint64_t num = (uint64_t)((bits & 0x7FFFFFuL) | 0x800000uL);
    uint64_t den = 1;
    int shift = exp - 127 - 23;

    if (k >= 0) {
        if (k > 16) { return 0; }
        for (int i = 0; i < k; i++) { num *= 5u; }
    } else {
        if (k < -26) { return 0; }
        for (int i = 0; i < -k; i++) { den *= 5u; }
    }
    shift += k;

    if (shift >= 0) {
        if (shift > 62 || num > ((UINT64_MAX >> 1) >> shift)) { return 0; }
        num <<= shift;
    } else {
        int sh = -shift;
        if (sh > 62 || den > ((UINT64_MAX >> 1) >> sh)) { return 0; }
        den <<= sh;
    }
    uint64_t q = (num + den / 2u) / den;
    if (q > 0xFFFFFFFFu) { return 0; }
    *out = (uint32_t)q;
    return 1;
}

static float pow10f_pos(int k)
{
    float r = 1.0f;
    while (k-- > 0) { r *= 10.0f; }
    return r;
}

static float scale10(float a, int k)
{
    while (k > 10)  { a *= 1e10f; k -= 10; }
    while (k < -10) { a /= 1e10f; k += 10; }
    return (k >= 0) ? a * pow10f_pos(k) : a / pow10f_pos(-k);
}

static void sb_putc(sb_t *sb, char c)
{
    if (sb->len + 1 < sb->size) {
        sb->buf[sb->len++] = c;
        sb->buf[sb->len] = '\0';
    } else {
        sb->overflow = 1;
    }
}

static void sb_puts(sb_t *sb, const char *s)
{
    while (*s) { sb_putc(sb, *s++); }
}

size_t fmt_real(float v, char *buf, size_t size)
{
    sb_t sb = { buf, size, 0, 0 };
    if (buf == NULL || size == 0) { return 0; }
    buf[0] = '\0';

    if (v != v)                { sb_puts(&sb, "nan"); }
    else if (v - v != 0.0f)    { sb_puts(&sb, (v > 0) ? "inf" : "-inf"); }
    else if (v == 0.0f)        { sb_puts(&sb, "0.0"); }
    else {
        float a = (v < 0) ? -v : v;

        int e10 = 0;
        float x = a;
        while (x >= 10.0f) { x /= 10.0f; e10++; }
        while (x <  1.0f)  { x *= 10.0f; e10--; }

        uint32_t m = 0;
        for (int tries = 0; tries < 3; tries++) {
            if (!exact_scale(a, SIG - 1 - e10, &m)) {
                float scaled = scale10(a, SIG - 1 - e10);
                m = (uint32_t)(scaled + 0.5f);
            }
            if (m >= M_MAX) { e10++; continue; }
            if (m <  M_MIN) { e10--; continue; }
            break;
        }
        if (m >= M_MAX) { m /= 10u; }

        char d[SIG];
        for (int i = SIG - 1; i >= 0; i--) {
            d[i] = (char)('0' + (int)(m % 10u));
            m /= 10u;
        }
        int last = SIG - 1;
        while (last > 0 && d[last] == '0') { last--; }

        if (v < 0) { sb_putc(&sb, '-'); }

        if (e10 >= -4 && e10 < SIG) {

            if (e10 >= 0) {
                for (int i = 0; i <= e10; i++) { sb_putc(&sb, d[i]); }
                sb_putc(&sb, '.');
                if (last <= e10) {
                    sb_putc(&sb, '0');
                } else {
                    for (int i = e10 + 1; i <= last; i++) { sb_putc(&sb, d[i]); }
                }
            } else {
                sb_puts(&sb, "0.");
                for (int i = 0; i < -e10 - 1; i++) { sb_putc(&sb, '0'); }
                for (int i = 0; i <= last; i++)    { sb_putc(&sb, d[i]); }
            }
        } else {

            sb_putc(&sb, d[0]);
            sb_putc(&sb, '.');
            if (last == 0) {
                sb_putc(&sb, '0');
            } else {
                for (int i = 1; i <= last; i++) { sb_putc(&sb, d[i]); }
            }
            sb_putc(&sb, 'e');
            sb_putc(&sb, (e10 < 0) ? '-' : '+');
            int ae = (e10 < 0) ? -e10 : e10;
            sb_putc(&sb, (char)('0' + ae / 10));
            sb_putc(&sb, (char)('0' + ae % 10));
        }
    }

    if (sb.overflow) {
        buf[0] = '\0';
        return 0;
    }
    return sb.len;
}

/* ===== src/proto.c ===== */
uint16_t proto_crc16(uint16_t crc, const uint8_t *data, size_t len)
{

    for (size_t i = 0; i < len; i++) {
        crc ^= (uint16_t)((uint16_t)data[i] << 8);
        for (int b = 0; b < 8; b++) {
            if (crc & 0x8000u) {
                crc = (uint16_t)((crc << 1) ^ 0x1021u);
            } else {
                crc = (uint16_t)(crc << 1);
            }
        }
    }
    return crc;
}

size_t proto_encode(uint8_t type, uint8_t seq,
                    const uint8_t *payload, size_t len,
                    uint8_t *out, size_t out_size)
{
    if (len > PROTO_MAX_PAYLOAD || out == NULL ||
        out_size < len + PROTO_OVERHEAD || (len > 0 && payload == NULL)) {
        return 0;
    }
    out[0] = PROTO_SOF;
    out[1] = type;
    out[2] = seq;
    out[3] = (uint8_t)len;
    if (len > 0) {
        memcpy(&out[PROTO_HEADER_LEN], payload, len);
    }
    uint16_t crc = proto_crc16(PROTO_CRC16_INIT, &out[1], 3u + len);
    out[PROTO_HEADER_LEN + len]      = (uint8_t)(crc >> 8);
    out[PROTO_HEADER_LEN + len + 1u] = (uint8_t)(crc & 0xFFu);
    return len + PROTO_OVERHEAD;
}

void proto_decoder_init(proto_decoder_t *d, proto_frame_cb on_frame,
                        proto_error_cb on_error, void *ctx)
{
    memset(d, 0, sizeof(*d));
    d->on_frame = on_frame;
    d->on_error = on_error;
    d->ctx      = ctx;
}

int proto_decoder_reset(proto_decoder_t *d)
{
    int was_busy = (d->raw_len > 0);
    d->raw_len  = 0;
    d->expected = 0;
    return was_busy;
}

int proto_decoder_busy(const proto_decoder_t *d)
{
    return d->raw_len > 0;
}

void proto_decoder_feed(proto_decoder_t *d, uint8_t byte)
{
    uint8_t work[PROTO_MAX_FRAME];
    size_t  n = 0, i = 0;

    work[n++] = byte;

    while (i < n) {
        uint8_t b = work[i++];
        proto_err_t err = PROTO_ERR_NONE;

        if (d->raw_len == 0) {
            if (b == PROTO_SOF) {
                d->raw[0]  = b;
                d->raw_len = 1;
            }
            continue;
        }

        d->raw[d->raw_len++] = b;

        if (d->raw_len == PROTO_HEADER_LEN) {
            if (b > PROTO_MAX_PAYLOAD) {
                err = PROTO_ERR_LEN;
            } else {
                d->expected = (size_t)b + PROTO_OVERHEAD;
            }
        } else if (d->raw_len > PROTO_HEADER_LEN && d->raw_len == d->expected) {
            size_t   len  = d->raw[3];
            uint16_t calc = proto_crc16(PROTO_CRC16_INIT, &d->raw[1], 3u + len);

            uint16_t recv = (uint16_t)(((uint16_t)d->raw[PROTO_HEADER_LEN + len] << 8) |
                                        (uint16_t)d->raw[PROTO_HEADER_LEN + len + 1u]);
            if (calc == recv) {
                d->frame.type = d->raw[1];
                d->frame.seq  = d->raw[2];
                d->frame.len  = (uint8_t)len;
                d->frame.crc  = recv;
                d->frame.payload = &d->raw[PROTO_HEADER_LEN];
                d->raw_len  = 0;
                d->expected = 0;
                if (d->on_frame) { d->on_frame(d->ctx, &d->frame); }
                continue;
            }
            err = PROTO_ERR_CRC;
        }

        if (err != PROTO_ERR_NONE) {
            if (d->on_error) { d->on_error(d->ctx, err); }

            size_t k = 1;
            while (k < d->raw_len && d->raw[k] != PROTO_SOF) { k++; }
            size_t tail = d->raw_len - k;
            size_t rest = n - i;
            memmove(&work[tail], &work[i], rest);
            memcpy(work, &d->raw[k], tail);
            n = tail + rest;
            i = 0;
            d->raw_len  = 0;
            d->expected = 0;
        }
    }
}

void proto_put_f32(uint8_t *dst, float v)
{
    uint32_t u;
    memcpy(&u, &v, sizeof(u));
    dst[0] = (uint8_t)(u);
    dst[1] = (uint8_t)(u >> 8);
    dst[2] = (uint8_t)(u >> 16);
    dst[3] = (uint8_t)(u >> 24);
}

float proto_get_f32(const uint8_t *src)
{
    uint32_t u = (uint32_t)src[0] | ((uint32_t)src[1] << 8) |
                 ((uint32_t)src[2] << 16) | ((uint32_t)src[3] << 24);
    float v;
    memcpy(&v, &u, sizeof(v));
    return v;
}

/* ===== src/node.c ===== */
#define NAK_MIN_INTERVAL_MS 50u

static void link_send(node_t *n, const uint8_t *frame, size_t len)
{
    n->io.write(n->io.ctx, frame, len);
    n->stats.frames_tx++;
}

static void send_pending(node_t *n)
{
    n->pend.attempts++;
    n->pend.deadline_ms = n->io.now_ms(n->io.ctx) + NODE_REPLY_TIMEOUT_MS;
    n->pend.fast_armed  = 0;
    link_send(n, n->pend.frame, n->pend.frame_len);
}

static void arm_fast_retry(node_t *n)
{
    if (n->pend.fast_armed) { return; }
    uint32_t soon = n->io.now_ms(n->io.ctx) + NODE_FAST_RETRY_MS;
    if ((int32_t)(soon - n->pend.deadline_ms) < 0) {
        n->pend.deadline_ms = soon;
    }
    n->pend.fast_armed = 1;
}

static void send_nak(node_t *n, uint8_t seq, proto_err_t reason)
{

    uint32_t now = n->io.now_ms(n->io.ctx);
    if (n->nak_sent && (uint32_t)(now - n->last_nak_ms) < NAK_MIN_INTERVAL_MS) {
        return;
    }
    n->nak_sent    = 1;
    n->last_nak_ms = now;

    uint8_t frame[PROTO_OVERHEAD + 1];
    uint8_t r = (uint8_t)reason;
    size_t len = proto_encode(PROTO_MSG_NAK, seq, &r, 1, frame, sizeof(frame));
    link_send(n, frame, len);
    n->stats.naks_tx++;
}

static void retry_or_fail(node_t *n)
{
    if (n->pend.attempts < NODE_MAX_ATTEMPTS) {
        n->stats.retransmits++;
        send_pending(n);
        return;
    }
    node_reply_t rep;
    memset(&rep, 0, sizeof(rep));
    rep.kind     = NODE_REPLY_TIMEOUT;
    rep.seq      = n->pend.seq;
    rep.attempts = n->pend.attempts;
    rep.rtt_ms   = n->io.now_ms(n->io.ctx) - n->pend.first_sent_ms;
    n->pend.active = 0;
    n->stats.requests_failed++;
    if (n->io.on_reply) { n->io.on_reply(n->io.ctx, &rep); }
}

static void handle_request(node_t *n, const proto_frame_t *f)
{

    if (n->cache.valid && n->cache.req_type == f->type &&
        n->cache.req_seq == f->seq && n->cache.req_crc == f->crc) {
        n->stats.duplicates_served++;
        link_send(n, n->cache.frame, n->cache.frame_len);
        return;
    }

    size_t len = 0;
    if (f->type == PROTO_MSG_EVAL_REQ) {
        const char   *expr = (const char *)f->payload;
        eval_result_t res  = eval_expression(expr, f->len);

        uint8_t body[PROTO_EVAL_RSP_LEN];
        body[0] = (uint8_t)res.status;
        body[1] = (uint8_t)(res.err_pos > 255u ? 255u : res.err_pos);
        proto_put_f32(&body[2], res.value);
        len = proto_encode(PROTO_MSG_EVAL_RSP, f->seq, body, sizeof(body),
                           n->cache.frame, sizeof(n->cache.frame));
        n->stats.requests_served++;
        if (n->io.on_served) { n->io.on_served(n->io.ctx, expr, f->len, &res); }
    } else {
        len = proto_encode(PROTO_MSG_PONG, f->seq, NULL, 0,
                           n->cache.frame, sizeof(n->cache.frame));
    }

    n->cache.valid     = 1;
    n->cache.req_type  = f->type;
    n->cache.req_seq   = f->seq;
    n->cache.req_crc   = f->crc;
    n->cache.frame_len = len;
    link_send(n, n->cache.frame, len);
}

static void handle_reply(node_t *n, const proto_frame_t *f)
{
    if (!n->pend.active || f->seq != n->pend.seq || f->type != n->pend.expect_type) {
        n->stats.stale_replies++;
        return;
    }
    if (f->type == PROTO_MSG_EVAL_RSP && f->len != PROTO_EVAL_RSP_LEN) {
        n->stats.stale_replies++;
        return;
    }

    node_reply_t rep;
    memset(&rep, 0, sizeof(rep));
    rep.seq      = f->seq;
    rep.attempts = n->pend.attempts;
    rep.rtt_ms   = n->io.now_ms(n->io.ctx) - n->pend.first_sent_ms;
    if (f->type == PROTO_MSG_EVAL_RSP) {
        rep.kind           = NODE_REPLY_RESULT;
        rep.result.status  = (eval_status_t)f->payload[0];
        rep.result.err_pos = f->payload[1];
        rep.result.value   = proto_get_f32(&f->payload[2]);
    } else {
        rep.kind = NODE_REPLY_PONG;
    }
    n->pend.active = 0;
    n->stats.requests_ok++;
    if (n->io.on_reply) { n->io.on_reply(n->io.ctx, &rep); }
}

static void on_frame(void *ctx, const proto_frame_t *f)
{
    node_t *n = (node_t *)ctx;
    n->stats.frames_rx++;

    switch (f->type) {
    case PROTO_MSG_EVAL_REQ:
    case PROTO_MSG_PING:
        handle_request(n, f);
        break;
    case PROTO_MSG_EVAL_RSP:
    case PROTO_MSG_PONG:
        handle_reply(n, f);
        break;
    case PROTO_MSG_NAK:
        n->stats.naks_rx++;
        if (n->pend.active) { arm_fast_retry(n); }
        break;
    default:
        send_nak(n, f->seq, PROTO_ERR_TYPE);
        break;
    }
}

static void on_error(void *ctx, proto_err_t err)
{
    node_t *n = (node_t *)ctx;
    if (err == PROTO_ERR_CRC) { n->stats.crc_errors++; }
    else                      { n->stats.len_errors++; }

    if (n->pend.active) {

        arm_fast_retry(n);
    } else {

        send_nak(n, 0, err);
    }
}

void node_init(node_t *n, const node_io_t *io, uint8_t first_seq)
{
    memset(n, 0, sizeof(*n));
    n->io       = *io;
    n->next_seq = first_seq;
    proto_decoder_init(&n->dec, on_frame, on_error, n);
}

void node_rx_bytes(node_t *n, const uint8_t *data, size_t len)
{
    if (len == 0) { return; }
    n->last_rx_ms = n->io.now_ms(n->io.ctx);
    for (size_t i = 0; i < len; i++) {
        proto_decoder_feed(&n->dec, data[i]);
    }
}

void node_poll(node_t *n)
{
    uint32_t now = n->io.now_ms(n->io.ctx);

    if (proto_decoder_busy(&n->dec) &&
        (uint32_t)(now - n->last_rx_ms) > NODE_INTERBYTE_TIMEOUT_MS) {
        proto_decoder_reset(&n->dec);
        n->stats.partial_timeouts++;
    }
    if (n->pend.active && (int32_t)(now - n->pend.deadline_ms) >= 0) {
        retry_or_fail(n);
    }
}

static node_status_t start_request(node_t *n, uint8_t type, uint8_t expect,
                                   const uint8_t *payload, size_t len)
{
    if (n->pend.active) { return NODE_BUSY; }

    n->pend.seq         = n->next_seq++;
    n->pend.expect_type = expect;
    n->pend.attempts    = 0;
    n->pend.frame_len   = proto_encode(type, n->pend.seq, payload, len,
                                       n->pend.frame, sizeof(n->pend.frame));
    if (n->pend.frame_len == 0) { return NODE_BAD_ARG; }

    n->pend.active        = 1;
    n->pend.first_sent_ms = n->io.now_ms(n->io.ctx);
    send_pending(n);
    return NODE_OK;
}

node_status_t node_request_eval(node_t *n, const char *expr, size_t len)
{
    if (expr == NULL) { return NODE_BAD_ARG; }
    if (len > EVAL_MAX_EXPR_LEN) { return NODE_TOO_LONG; }
    return start_request(n, PROTO_MSG_EVAL_REQ, PROTO_MSG_EVAL_RSP,
                         (const uint8_t *)expr, len);
}

node_status_t node_request_ping(node_t *n)
{
    return start_request(n, PROTO_MSG_PING, PROTO_MSG_PONG, NULL, 0);
}

int node_busy(const node_t *n) { return n->pend.active; }

const node_stats_t *node_get_stats(const node_t *n) { return &n->stats; }

/* ===== src/console.c ===== */
void console_init(console_t *c, const console_io_t *io)
{
    memset(c, 0, sizeof(*c));
    c->io = *io;
}

static void finish_line(console_t *c)
{
    int too_long = c->overflowed;
    if (too_long) { c->len = 0; }
    c->line[c->len] = '\0';
    size_t n = c->len;
    c->len = 0;
    c->overflowed = 0;
    c->pending = 0;
    if (c->io.on_line) { c->io.on_line(c->io.ctx, c->line, n, too_long); }
}

void console_feed(console_t *c, char ch, uint32_t now_ms)
{
    c->last_char_ms = now_ms;

    if (ch == '\n' && c->last_was_cr) {
        c->last_was_cr = 0;
        return;
    }
    c->last_was_cr = (ch == '\r');

    if (ch == '\r' || ch == '\n') {
        finish_line(c);
        return;
    }
    if (ch == '\b' || ch == 0x7F) {
        if (c->len > 0) { c->len--; }
        return;
    }
    if (ch == 0x03) {
        c->len = 0;
        c->overflowed = 0;
        c->pending = 0;
        return;
    }
    if ((unsigned char)ch < 0x20 || (unsigned char)ch > 0x7E) {
        return;
    }
    c->pending = 1;
    if (c->len < CONSOLE_LINE_MAX) {
        c->line[c->len++] = ch;
    } else {
        c->overflowed = 1;
    }
}

void console_poll(console_t *c, uint32_t now_ms)
{
    if (c->pending && (uint32_t)(now_ms - c->last_char_ms) >= CONSOLE_IDLE_MS) {
        finish_line(c);
    }
}

/* ===== arduino/sketch_main.cpp ===== */
#define FW_VERSION       "2.0.0-arduino"
#define CONSOLE_BAUD     9600L
#define LINK_BAUD        9600L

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

static char    pending_expr[EVAL_MAX_EXPR_LEN + 1];
static uint8_t pending_len;

static const uint8_t LED_PINS[3] = { PIN_LED_ACT, PIN_LED_OK, PIN_LED_ERR };
enum { LED_ACT = 0, LED_OK = 1, LED_ERR = 2 };
static uint32_t led_off_at[3];

static void led_flash(uint8_t which, uint16_t ms)
{
    digitalWrite(LED_PINS[which], HIGH);
    uint32_t t = millis() + ms;
    led_off_at[which] = t ? t : 1;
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

static void link_write(void *ctx, const uint8_t *d, size_t n)
{
    (void)ctx;
    led_flash(LED_ACT, 60);
    link_port.write(d, n);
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

void setup()
{
    Serial.begin(CONSOLE_BAUD);
    link_port.begin(LINK_BAUD);

    for (uint8_t i = 0; i < 3; i++) {
        pinMode(LED_PINS[i], OUTPUT);
        digitalWrite(LED_PINS[i], LOW);
    }
    pinMode(PIN_BUTTON, INPUT_PULLUP);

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
