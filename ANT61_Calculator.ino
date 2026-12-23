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
/**
 * @file    eval.h
 * @brief   Arithmetic expression evaluator (portable C99, no hardware access).
 *
 * Grammar (recursive descent, one function per precedence level):
 *
 *   expr    := term   { ('+' | '-') term }
 *   term    := unary  { ('*' | '/') unary }
 *   unary   := ('+' | '-') unary | power
 *   power   := primary [ '^' unary ]          (right-associative)
 *   primary := NUMBER
 *            | '(' expr ')'
 *            | IDENT '(' expr ')'             (sqrt, abs)
 *
 *   NUMBER  := digits [ '.' digits ] [ ('e'|'E') ['+'|'-'] digits ]
 *              (a leading '.' such as ".5" is also accepted)
 *
 * Because unary minus sits *below* '^', "-2^2" evaluates to -4 (same as
 * maths notation and Python), and "2^-1" is allowed.
 *
 * Required by the ANT61 brief: + - * / sqrt() and round brackets.
 * Extensions: '^' (power), abs(), scientific-notation literals.
 *
 * The module has no global state, so it is re-entrant and can be unit
 * tested on a PC (see tests/). It is plain C99 that also compiles as C++
 * (the Arduino build compiles everything as C++).
 */
#ifndef EVAL_H
#define EVAL_H


/** Numeric type used for evaluation. On the ATmega328P (Arduino Uno)
 *  'double' is the same 32-bit float, so float is the only real option;
 *  using float on the PC too means the tests exercise the same precision.
 *  See docs/DESIGN.md (decision D4). */
typedef float eval_real_t;

/** Maximum accepted expression length (characters, excluding NUL).
 *  Sized for the Uno's 2 KB of RAM (see docs/DESIGN.md, section 5). */
#ifndef EVAL_MAX_EXPR_LEN
#define EVAL_MAX_EXPR_LEN   60u
#endif

/** Maximum nesting depth (brackets, unary signs, functions, powers).
 *  Bounds the recursion so a hostile input cannot overflow the stack:
 *  measured at ~40 bytes of AVR stack per level (docs/TESTING.md). */
#ifndef EVAL_MAX_DEPTH
#define EVAL_MAX_DEPTH      16u
#endif

/** Result codes. Values are sent over the link, so never renumber them. */
typedef enum {
    EVAL_OK = 0,
    EVAL_ERR_EMPTY          = 1,  /**< nothing to evaluate               */
    EVAL_ERR_SYNTAX         = 2,  /**< unexpected token                  */
    EVAL_ERR_BAD_CHAR       = 3,  /**< character not in the language     */
    EVAL_ERR_PAREN          = 4,  /**< missing ')' or stray ')'          */
    EVAL_ERR_UNKNOWN_FUNC   = 5,  /**< identifier is not a function      */
    EVAL_ERR_DIV_ZERO       = 6,  /**< division by zero                  */
    EVAL_ERR_DOMAIN         = 7,  /**< e.g. sqrt(-1), 0^-1, (-8)^0.5     */
    EVAL_ERR_OVERFLOW       = 8,  /**< result not finite                 */
    EVAL_ERR_TOO_DEEP       = 9,  /**< nesting > EVAL_MAX_DEPTH          */
    EVAL_ERR_TOO_LONG       = 10, /**< input > EVAL_MAX_EXPR_LEN         */
    EVAL_ERR_BAD_NUMBER     = 11, /**< malformed literal, e.g. "1.2.3"   */
    EVAL_ERR_COUNT
} eval_status_t;

/** Full result of an evaluation. */
typedef struct {
    eval_status_t status;
    eval_real_t   value;     /**< valid only when status == EVAL_OK      */
    uint16_t      err_pos;   /**< 0-based char index where error found   */
} eval_result_t;

/**
 * Evaluate an expression.
 *
 * @param expr  pointer to the characters (need not be NUL-terminated)
 * @param len   number of characters; evaluation stops at len or at a NUL
 * @return      result struct (never fails to return)
 */
eval_result_t eval_expression(const char *expr, size_t len);

/**
 * Copy the human-readable text for a status code into buf (always
 * NUL-terminated, truncated if needed). The strings are stored in flash
 * on AVR (PROGMEM), so they cost no RAM; hence a copy, not a pointer.
 * @return length of the text written.
 */
size_t eval_status_text(eval_status_t status, char *buf, size_t size);

/** Buffer size that fits every status text. */
#define EVAL_STATUS_TEXT_MAX 32u

#endif /* EVAL_H */

/* ===== src/fmt.h ===== */
/**
 * @file    fmt.h
 * @brief   Format a float as text, identically on the Arduino and the PC.
 *
 * Why not Serial.print(x, n) / printf("%f")? avr-libc's printf has no %f
 * at all by default, and Serial.print(x, n) prints a fixed number of
 * decimals (e.g. "-6.00", "0.00" for 0.000012) and cannot be unit tested
 * on a PC. This small formatter is tested on the PC with exactly the same
 * float arithmetic the ATmega328P uses.
 *
 * Output style (matches the brief's example "-6.0"):
 *   - up to 6 significant digits. A float holds ~7.2 decimal digits, but
 *     without 'double' (none on AVR) the scaling step itself can be off by
 *     one in the 7th digit, so 6 is the most that is always right.
 *   - trailing zeros trimmed, but at least one digit after the point
 *   - scientific notation when |v| >= 1e6 or 0 < |v| < 1e-4
 *   Examples: 6 -> "6.0", -6 -> "-6.0", 0.1 -> "0.1", 1/3 -> "0.333333",
 *             1234567 -> "1.23457e+06", 0.00001234 -> "1.234e-05"
 */
#ifndef FMT_H
#define FMT_H

/** Significant digits printed. */
#define FMT_SIG_DIGITS 6

/** Recommended buffer size: always enough for any float. */
#define FMT_REAL_BUF_SIZE 16u

/**
 * Write v into buf as NUL-terminated text.
 * @return number of characters written (excluding NUL), or 0 if size is
 *         too small (buf then holds an empty string when size > 0).
 */
size_t fmt_real(float v, char *buf, size_t size);

#endif /* FMT_H */

/* ===== src/proto.h ===== */
/**
 * @file    proto.h
 * @brief   Board-to-board framing protocol (portable C99, no hardware).
 *
 * Frame layout (all fields one byte unless stated):
 *
 *   +-----+------+-----+-----+-------------------+--------+--------+
 *   | SOF | TYPE | SEQ | LEN | PAYLOAD[LEN]      | CRC_HI | CRC_LO |
 *   +-----+------+-----+-----+-------------------+--------+--------+
 *    0x02                      0..PROTO_MAX_PAYLOAD
 *
 *   CRC = CRC-16/CCITT-FALSE over TYPE, SEQ, LEN and PAYLOAD.
 *
 * The frame is length-delimited, not terminator-delimited, so the payload
 * and CRC may contain any byte value (including 0x02, 0x0A, 0x00). The
 * decoder re-synchronises after corruption by rescanning the bytes of a
 * rejected frame for the next SOF, so one bad frame cannot swallow a
 * good frame that follows it. See docs/DESIGN.md (decision D2).
 */
#ifndef PROTO_H
#define PROTO_H


#define PROTO_SOF           0x02u
/* 64 bytes: enough for the longest expression (EVAL_MAX_EXPR_LEN = 60)
 * and small enough for the Uno's 2 KB of RAM. */
#ifndef PROTO_MAX_PAYLOAD
#define PROTO_MAX_PAYLOAD   64u
#endif
#define PROTO_HEADER_LEN    4u                       /* SOF TYPE SEQ LEN */
#define PROTO_OVERHEAD      (PROTO_HEADER_LEN + 2u)  /* + CRC16          */
#define PROTO_MAX_FRAME     (PROTO_MAX_PAYLOAD + PROTO_OVERHEAD)

/** Message types. */
typedef enum {
    PROTO_MSG_EVAL_REQ = 0x01, /**< payload: ASCII expression              */
    PROTO_MSG_EVAL_RSP = 0x02, /**< payload: status, err_pos, float32 (LE) */
    PROTO_MSG_PING     = 0x05, /**< payload: empty                         */
    PROTO_MSG_PONG     = 0x06, /**< payload: empty                         */
    PROTO_MSG_NAK      = 0x15  /**< payload: 1 byte reason (proto_nak_t)   */
} proto_msg_t;

/** Reasons carried in a NAK and reported by the decoder. */
typedef enum {
    PROTO_ERR_NONE     = 0,
    PROTO_ERR_CRC      = 1,   /**< checksum mismatch                       */
    PROTO_ERR_LEN      = 2,   /**< LEN field larger than PROTO_MAX_PAYLOAD */
    PROTO_ERR_TYPE     = 3,   /**< unknown message type                    */
    PROTO_ERR_PAYLOAD  = 4,   /**< payload malformed for its type          */
    PROTO_ERR_TIMEOUT  = 5    /**< frame stopped arriving part-way through */
} proto_err_t;

/** Length of an EVAL_RSP payload. */
#define PROTO_EVAL_RSP_LEN  6u

/** A decoded frame. The payload is NOT copied: it points into the
 *  decoder's receive buffer and is valid only during the on_frame callback
 *  (saves 64 bytes of the Uno's RAM). Copy it if you need it later. */
typedef struct {
    uint8_t        type;
    uint8_t        seq;
    uint8_t        len;
    const uint8_t *payload;
    uint16_t       crc;     /**< received CRC, handy for duplicate detection */
} proto_frame_t;

/** Called for each valid frame. */
typedef void (*proto_frame_cb)(void *ctx, const proto_frame_t *frame);
/** Called for each rejected frame (CRC or LEN error). */
typedef void (*proto_error_cb)(void *ctx, proto_err_t err);

/** Byte-at-a-time decoder state. Treat fields as private. */
typedef struct {
    uint8_t        raw[PROTO_MAX_FRAME];  /* bytes of the frame so far  */
    size_t         raw_len;
    size_t         expected;              /* total length once LEN known */
    proto_frame_t  frame;
    proto_frame_cb on_frame;
    proto_error_cb on_error;
    void          *ctx;
} proto_decoder_t;

/** CRC-16/CCITT-FALSE (poly 0x1021, init 0xFFFF). "123456789" -> 0x29B1. */
uint16_t proto_crc16(uint16_t crc, const uint8_t *data, size_t len);
#define PROTO_CRC16_INIT 0xFFFFu

/**
 * Build a frame into out.
 * @return frame length, or 0 if payload too long or out too small.
 */
size_t proto_encode(uint8_t type, uint8_t seq,
                    const uint8_t *payload, size_t len,
                    uint8_t *out, size_t out_size);

void proto_decoder_init(proto_decoder_t *d, proto_frame_cb on_frame,
                        proto_error_cb on_error, void *ctx);

/** Feed one received byte. May invoke on_frame/on_error zero or more times. */
void proto_decoder_feed(proto_decoder_t *d, uint8_t byte);

/** Discard a partially received frame (e.g. after an inter-byte timeout).
 *  @return 1 if a partial frame was discarded, 0 if the decoder was idle. */
int proto_decoder_reset(proto_decoder_t *d);

/** 1 if the decoder is part-way through a frame. */
int proto_decoder_busy(const proto_decoder_t *d);

/* Helpers for the 32-bit float in EVAL_RSP (explicit little-endian, so the
 * wire format does not depend on the CPU's byte order). */
void  proto_put_f32(uint8_t *dst, float v);
float proto_get_f32(const uint8_t *src);

#endif /* PROTO_H */

/* ===== src/node.h ===== */
/**
 * @file    node.h
 * @brief   Request/response layer: reliable "evaluate this" over a link.
 *
 * Every board runs the same node, which plays BOTH roles at once:
 *
 *  - Requester: node_request_eval() sends EVAL_REQ, waits for the matching
 *    EVAL_RSP (same SEQ), and retransmits on timeout or NAK up to
 *    NODE_MAX_ATTEMPTS times. Exactly one on_reply() call is made per
 *    request: a result, or NODE_REPLY_TIMEOUT.
 *
 *  - Responder: on EVAL_REQ, evaluates the expression and replies. The
 *    last reply is cached; if the same request arrives again (its reply
 *    was lost, so the requester retried) the cached reply is re-sent
 *    instead of evaluating again.
 *
 * The node knows nothing about UARTs or timers: all I/O goes through the
 * node_io_t function pointers. On the Arduino they are SoftwareSerial and
 * millis(); in tests/ they are an in-memory simulated link with injected
 * faults.
 *
 * Threading: call every node_* function from the same context (the main
 * loop). Do NOT call node_rx_bytes() from an interrupt handler; the ISR
 * should only queue bytes in a ring buffer.
 */
#ifndef NODE_H
#define NODE_H


/* Timing for a 9600-baud link (~1.04 ms per byte). The longest exchange
 * is a 66-byte request + 12-byte reply = ~81 ms on the wire. */
#define NODE_REPLY_TIMEOUT_MS   500u  /**< wait per attempt               */
#define NODE_MAX_ATTEMPTS       4u    /**< 1 send + 3 retries             */
#define NODE_INTERBYTE_TIMEOUT_MS 30u /**< gap that aborts a partial frame */
#define NODE_FAST_RETRY_MS      40u   /**< retry delay after NAK / garbage */

typedef enum {
    NODE_OK = 0,
    NODE_BUSY,        /**< a request is already waiting for its reply */
    NODE_TOO_LONG,    /**< expression longer than EVAL_MAX_EXPR_LEN   */
    NODE_BAD_ARG
} node_status_t;

typedef enum {
    NODE_REPLY_RESULT,   /**< result is valid (may itself be an eval error) */
    NODE_REPLY_PONG,     /**< answer to node_request_ping()                 */
    NODE_REPLY_TIMEOUT   /**< no valid reply after NODE_MAX_ATTEMPTS         */
} node_reply_kind_t;

typedef struct {
    node_reply_kind_t kind;
    eval_result_t     result;    /**< for NODE_REPLY_RESULT        */
    uint8_t           seq;
    uint8_t           attempts;  /**< frames sent for this request */
    uint32_t          rtt_ms;    /**< time from first send to reply */
} node_reply_t;

/** Platform hooks. write and now_ms are required; the others are optional. */
typedef struct {
    void     (*write)(void *ctx, const uint8_t *data, size_t len);
    uint32_t (*now_ms)(void *ctx);
    void     (*on_reply)(void *ctx, const node_reply_t *reply);
    /** Responder side: called after this node evaluated a request. */
    void     (*on_served)(void *ctx, const char *expr, size_t len,
                          const eval_result_t *result);
    void     *ctx;
} node_io_t;

/** Counters for diagnostics and tests. */
typedef struct {
    uint32_t frames_rx;
    uint32_t frames_tx;
    uint32_t crc_errors;
    uint32_t len_errors;
    uint32_t partial_timeouts;
    uint32_t retransmits;
    uint32_t naks_tx;
    uint32_t naks_rx;
    uint32_t duplicates_served;  /**< cached reply re-sent           */
    uint32_t stale_replies;      /**< reply with an unexpected SEQ   */
    uint32_t requests_served;
    uint32_t requests_ok;        /**< requester: replies received    */
    uint32_t requests_failed;    /**< requester: gave up             */
} node_stats_t;

/** Node state. Treat as opaque; it is public only so it can be
 *  allocated statically without malloc. */
typedef struct {
    node_io_t       io;
    proto_decoder_t dec;
    node_stats_t    stats;
    uint8_t         next_seq;
    uint32_t        last_rx_ms;
    uint32_t        last_nak_ms;
    int             nak_sent;

    /* requester */
    struct {
        int      active;
        uint8_t  seq;
        uint8_t  expect_type;
        uint8_t  attempts;
        uint32_t first_sent_ms;
        uint32_t deadline_ms;    /* when to retry if no reply         */
        int      fast_armed;     /* deadline already brought forward  */
        uint8_t  frame[PROTO_MAX_FRAME];
        size_t   frame_len;
    } pend;

    /* responder: cache of the last reply, for duplicate requests. Replies
     * are at most 12 bytes (EVAL_RSP), so the cache is sized for that. */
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

/** Feed bytes received from the link. */
void node_rx_bytes(node_t *n, const uint8_t *data, size_t len);

/** Call often (every main-loop pass): handles timeouts and retries. */
void node_poll(node_t *n);

node_status_t node_request_eval(node_t *n, const char *expr, size_t len);
node_status_t node_request_ping(node_t *n);

int node_busy(const node_t *n);
const node_stats_t *node_get_stats(const node_t *n);

#endif /* NODE_H */

/* ===== src/console.h ===== */
/**
 * @file    console.h
 * @brief   Collects text from a serial monitor into lines (portable, no hardware).
 *
 * Works with every way a serial monitor can end a line:
 *   - CR, LF or CR+LF (Arduino IDE "Newline", PuTTY, ...)
 *   - NO line ending at all (TinkerCAD's Serial Monitor, Arduino IDE
 *     "No line ending"): the line is taken as complete once no new
 *     character has arrived for CONSOLE_IDLE_MS. Those monitors send the
 *     whole text in one burst, so a pause means the line is finished.
 * Backspace and Ctrl-C are handled for real terminals. Characters are not
 * echoed: the application prints the completed line itself.
 */
#ifndef CONSOLE_H
#define CONSOLE_H


#define CONSOLE_LINE_MAX 64u
#define CONSOLE_IDLE_MS  150u

typedef struct {
    /** Called with a NUL-terminated line. too_long = 1 means the text was
     *  longer than CONSOLE_LINE_MAX and was discarded (line is empty). */
    void (*on_line)(void *ctx, char *line, size_t len, int too_long);
    void *ctx;
} console_io_t;

typedef struct {
    console_io_t io;
    char         line[CONSOLE_LINE_MAX + 1];
    size_t       len;
    int          pending;       /* characters received since the last line */
    int          last_was_cr;
    int          overflowed;
    uint32_t     last_char_ms;
} console_t;

void console_init(console_t *c, const console_io_t *io);

/** Feed one received character; now_ms = current time in milliseconds. */
void console_feed(console_t *c, char ch, uint32_t now_ms);

/** Call regularly: completes a line that had no line ending. */
void console_poll(console_t *c, uint32_t now_ms);

#endif /* CONSOLE_H */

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
/**
 * @file    eval.c
 * @brief   Recursive-descent arithmetic expression evaluator.
 *
 * Parsing and evaluation happen in one pass: every parse_* function
 * returns the value of the sub-expression it consumed. No token list or
 * syntax tree is built, so memory use is O(nesting depth) on the stack
 * and nothing is allocated on the heap.
 *
 * Error handling: the first error found is recorded in the parser and
 * every function returns early once p->status != EVAL_OK. The caller
 * receives the error code and the character position.
 */



/* ------------------------------------------------------------------ */
/* Platform differences                                                */
/* ------------------------------------------------------------------ */
#if defined(__AVR__)
  /* avr-libc: double == float, and the *f() names are not guaranteed to
   * exist in every version, so use the double names. */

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

/* Keep a function out of line so its locals are not added to the frame of
 * the recursive parse functions (measured: parse_number's number buffer
 * inlined into parse_unary made EVERY nesting level 58 bytes on AVR). */
#if defined(__GNUC__)
  #define EVAL_NOINLINE __attribute__((noinline))
#else
  #define EVAL_NOINLINE
#endif

/* isfinite() is missing from some avr-libc versions. v - v is 0 for every
 * finite v, and NaN for +/-inf and NaN. */
static int is_finite(eval_real_t v) { return (v - v) == (eval_real_t)0; }

/* (private types moved to the top of the sketch) */

/* ------------------------------------------------------------------ */
/* Character helpers (locale-independent, unlike <ctype.h>)            */
/* ------------------------------------------------------------------ */
static int is_digit(char c) { return c >= '0' && c <= '9'; }
static int is_alpha(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
static int is_space(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }
static char to_lower(char c) { return (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c; }

static void fail(parser_t *p, eval_status_t st, size_t at)
{
    if (p->status == EVAL_OK) {      /* keep the FIRST error only */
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

/* Depth guard: every recursive path goes through enter()/leave(). */
static int enter(parser_t *p)
{
    if (++p->depth > EVAL_MAX_DEPTH) {
        fail(p, EVAL_ERR_TOO_DEEP, p->pos);
        return 0;
    }
    return 1;
}
static void leave(parser_t *p) { p->depth--; }

/* Report the right error for a character that cannot start an operand. */
static void fail_unexpected(parser_t *p)
{
    char c = peek(p);
    if (c == '\0') {
        fail(p, EVAL_ERR_SYNTAX, p->pos);            /* ran out of input  */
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

/* ------------------------------------------------------------------ */
/* NUMBER                                                              */
/* ------------------------------------------------------------------ */
/* The lexeme is validated here (so "1.2.3", "1e" and hex/inf/nan forms
 * are rejected), then converted with strtof/strtod for correct rounding. */
static EVAL_NOINLINE eval_real_t parse_number(parser_t *p)
{
    char   buf[24];          /* longest sensible literal, e.g. 1.23456789e-30 */
    size_t start = p->pos;
    size_t i     = p->pos;
    int    digits = 0;

    while (i < p->len && is_digit(p->s[i])) { i++; digits++; }
    if (i < p->len && p->s[i] == '.') {
        i++;
        while (i < p->len && is_digit(p->s[i])) { i++; digits++; }
    }
    if (digits == 0) {                                /* lone "."          */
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
    /* "1.2.3" or "2.5x": a number glued to more number-ish characters */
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

/* ------------------------------------------------------------------ */
/* Functions                                                           */
/* ------------------------------------------------------------------ */
/* (private types moved to the top of the sketch) */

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
    if (peek(p) != '(') {                     /* "sqrt 4" is not allowed */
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

/* ------------------------------------------------------------------ */
/* primary := NUMBER | '(' expr ')' | IDENT '(' expr ')'               */
/* ------------------------------------------------------------------ */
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

/* ------------------------------------------------------------------ */
/* power := primary [ '^' unary ]   (right-associative)                */
/* ------------------------------------------------------------------ */
static eval_real_t parse_power(parser_t *p)
{
    eval_real_t base = parse_primary(p);
    if (p->status != EVAL_OK) { return 0; }

    if (peek(p) != '^') {
        return base;
    }
    size_t op = p->pos++;
    if (!enter(p)) { return 0; }
    eval_real_t ex = parse_unary(p);   /* unary -> power, so 2^3^2 = 2^9 */
    leave(p);
    if (p->status != EVAL_OK) { return 0; }

    if (base == 0 && ex < 0) {
        fail(p, EVAL_ERR_DIV_ZERO, op);
        return 0;
    }
    if (base < 0 && R_FLOOR(ex) != ex) {     /* (-8)^0.5 is not real   */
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

/* ------------------------------------------------------------------ */
/* unary := ('+'|'-') unary | power                                    */
/* ------------------------------------------------------------------ */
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

/* ------------------------------------------------------------------ */
/* term := unary { ('*'|'/') unary }                                   */
/* ------------------------------------------------------------------ */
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

/* ------------------------------------------------------------------ */
/* expr := term { ('+'|'-') term }                                     */
/* ------------------------------------------------------------------ */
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

/* ------------------------------------------------------------------ */
/* Public API                                                          */
/* ------------------------------------------------------------------ */
eval_result_t eval_expression(const char *expr, size_t len)
{
    eval_result_t res = { EVAL_OK, 0, 0 };
    parser_t p;

    if (expr == NULL) {
        res.status = EVAL_ERR_EMPTY;
        return res;
    }
    /* Honour an embedded NUL: treat it as the end of the string. */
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

    /* Anything left over is an error: "2)" or "2 3" or "2$" */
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
        res.value = (v == 0) ? 0 : v;         /* normalise -0 to 0 */
    }
    return res;
}

/* Each string is its own array so that, on AVR, both the strings and the
 * table of pointers live in flash. */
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
/**
 * @file    fmt.c
 * @brief   Float-to-text formatter (see fmt.h for the output rules).
 *
 * Method: round |v| to a 6-digit integer mantissa m (100000..999999) and a
 * decimal exponent e10, so that |v| ~= m * 10^(e10 - 5). The digits of m
 * are then placed around a decimal point (fixed notation) or written as
 * d.ddddd e+XX (scientific).
 *
 * The scaling a * 10^k is the delicate step. A float is exactly
 * M * 2^E (24-bit integer M), so for any magnitude a calculator will
 * realistically produce (1e-11 <= a < 1e24, measured) it is done EXACTLY with
 * 64-bit integers (exact_scale), giving correctly rounded digits. Only for
 * extreme magnitudes does it fall back to float arithmetic (the only real
 * type on the ATmega328P), which can be 1 off in the last digit.
 * Measured by tests/test_fmt.c over 200,000 random floats.
 */


#define SIG FMT_SIG_DIGITS

static const uint32_t M_MIN = 100000uL;    /* 10^(SIG-1) */
static const uint32_t M_MAX = 1000000uL;   /* 10^SIG     */

/* round(a * 10^k) computed exactly, for a > 0, using
 *     a * 10^k = M * 2^E * 5^k * 2^k = (M * 5^k) * 2^(E + k)
 * so only the 5^k part needs multiplying (it grows 2.3 bits per step
 * instead of 3.3), and the power of two is a shift. Returns 0 if the
 * numbers do not fit in 64 bits; the caller then uses the float path. */
static int exact_scale(float a, int k, uint32_t *out)
{
    uint32_t bits;
    memcpy(&bits, &a, sizeof bits);
    int exp = (int)((bits >> 23) & 0xFFu);
    if (exp == 0 || exp == 0xFF) { return 0; }        /* subnormal / inf / nan */
    uint64_t num = (uint64_t)((bits & 0x7FFFFFuL) | 0x800000uL);  /* M < 2^24 */
    uint64_t den = 1;
    int shift = exp - 127 - 23;                        /* a = M * 2^shift */

    if (k >= 0) {
        if (k > 16) { return 0; }                      /* 2^24 * 5^16 < 2^62 */
        for (int i = 0; i < k; i++) { num *= 5u; }
    } else {
        if (k < -26) { return 0; }                     /* 5^26 < 2^61 */
        for (int i = 0; i < -k; i++) { den *= 5u; }
    }
    shift += k;                                        /* the 2^k part */

    if (shift >= 0) {
        if (shift > 62 || num > ((UINT64_MAX >> 1) >> shift)) { return 0; }
        num <<= shift;
    } else {
        int sh = -shift;
        if (sh > 62 || den > ((UINT64_MAX >> 1) >> sh)) { return 0; }
        den <<= sh;
    }
    uint64_t q = (num + den / 2u) / den;               /* round half up */
    if (q > 0xFFFFFFFFu) { return 0; }
    *out = (uint32_t)q;
    return 1;
}

/* 10^k for k >= 0 (exact up to k = 10). */
static float pow10f_pos(int k)
{
    float r = 1.0f;
    while (k-- > 0) { r *= 10.0f; }
    return r;
}

/* a * 10^k with a single rounding step whenever |k| <= 10. Larger |k|
 * (only for extreme magnitudes) is split into two steps. */
static float scale10(float a, int k)
{
    while (k > 10)  { a *= 1e10f; k -= 10; }
    while (k < -10) { a /= 1e10f; k += 10; }
    return (k >= 0) ? a * pow10f_pos(k) : a / pow10f_pos(-k);
}

/* Small bounded string builder: never writes past size-1. */
/* (private types moved to the top of the sketch) */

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

    /* Special values: v != v only for NaN; v - v != 0 only for +/-inf */
    if (v != v)                { sb_puts(&sb, "nan"); }
    else if (v - v != 0.0f)    { sb_puts(&sb, (v > 0) ? "inf" : "-inf"); }
    else if (v == 0.0f)        { sb_puts(&sb, "0.0"); }
    else {
        float a = (v < 0) ? -v : v;

        /* 1. Estimate the decimal exponent: 10^e10 <= a < 10^(e10+1) */
        int e10 = 0;
        float x = a;
        while (x >= 10.0f) { x /= 10.0f; e10++; }
        while (x <  1.0f)  { x *= 10.0f; e10--; }

        /* 2. Round to a 6-digit integer mantissa, fixing an off-by-one
         *    estimate or a carry such as 999999.7 -> 1000000. */
        uint32_t m = 0;
        for (int tries = 0; tries < 3; tries++) {
            if (!exact_scale(a, SIG - 1 - e10, &m)) {
                float scaled = scale10(a, SIG - 1 - e10);   /* fallback */
                m = (uint32_t)(scaled + 0.5f);
            }
            if (m >= M_MAX) { e10++; continue; }
            if (m <  M_MIN) { e10--; continue; }
            break;
        }
        if (m >= M_MAX) { m /= 10u; }          /* belt and braces */

        char d[SIG];
        for (int i = SIG - 1; i >= 0; i--) {
            d[i] = (char)('0' + (int)(m % 10u));
            m /= 10u;
        }
        int last = SIG - 1;                    /* index of last non-zero */
        while (last > 0 && d[last] == '0') { last--; }

        if (v < 0) { sb_putc(&sb, '-'); }

        if (e10 >= -4 && e10 < SIG) {
            /* ---- fixed notation ---- */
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
            /* ---- scientific notation ---- */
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
/**
 * @file    proto.c
 * @brief   Frame encoder / decoder and CRC-16 (see proto.h).
 */

uint16_t proto_crc16(uint16_t crc, const uint8_t *data, size_t len)
{
    /* Bit-wise implementation: no 512-byte lookup table (a quarter of the
     * Uno's RAM if it were not in flash). At 9600 baud a byte arrives
     * every ~1 ms, far longer than 8 shift steps take. */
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

/*
 * Feeding works on a small "work list" of bytes. Normally that list is
 * just the one new byte. When a frame is rejected, every byte of it after
 * its SOF is put back at the front of the work list, starting from the
 * next SOF, so a real frame hidden inside the bad one is still found.
 *
 * Bound: bytes held in raw[] plus bytes left in work[] never exceed
 * PROTO_MAX_FRAME (each byte is either in raw, in work, or dropped), so
 * the fixed-size arrays below cannot overflow.
 */
void proto_decoder_feed(proto_decoder_t *d, uint8_t byte)
{
    uint8_t work[PROTO_MAX_FRAME];
    size_t  n = 0, i = 0;

    work[n++] = byte;

    while (i < n) {
        uint8_t b = work[i++];
        proto_err_t err = PROTO_ERR_NONE;

        if (d->raw_len == 0) {
            if (b == PROTO_SOF) {           /* hunting for start of frame */
                d->raw[0]  = b;
                d->raw_len = 1;
            }
            continue;                       /* noise between frames: drop */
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
            /* Cast BEFORE shifting: on AVR 'int' is 16 bits, so a uint8_t
             * promoted to int and shifted by 8 can overflow signed int. */
            uint16_t recv = (uint16_t)(((uint16_t)d->raw[PROTO_HEADER_LEN + len] << 8) |
                                        (uint16_t)d->raw[PROTO_HEADER_LEN + len + 1u]);
            if (calc == recv) {
                d->frame.type = d->raw[1];
                d->frame.seq  = d->raw[2];
                d->frame.len  = (uint8_t)len;
                d->frame.crc  = recv;
                d->frame.payload = &d->raw[PROTO_HEADER_LEN];  /* no copy */
                d->raw_len  = 0;
                d->expected = 0;
                if (d->on_frame) { d->on_frame(d->ctx, &d->frame); }
                continue;
            }
            err = PROTO_ERR_CRC;
        }

        if (err != PROTO_ERR_NONE) {
            if (d->on_error) { d->on_error(d->ctx, err); }

            /* Re-scan: tail of the rejected frame (from its next SOF)
             * followed by whatever was still waiting in work[]. Done in
             * place (no second buffer): move the waiting bytes up, then
             * put the tail in front of them. */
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
    memcpy(&u, &v, sizeof(u));          /* well-defined type pun */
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
/**
 * @file    node.c
 * @brief   Request/response layer with retries and duplicate suppression.
 */

#define NAK_MIN_INTERVAL_MS 50u   /* stop two nodes NAKing each other fast */

/* ------------------------------------------------------------------ */
/* Sending                                                             */
/* ------------------------------------------------------------------ */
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

/* A NAK or a garbled frame arrived while we wait for a reply. Retry soon
 * instead of waiting for the full timeout, but only ONCE per attempt:
 * one corrupted reply can produce several decode errors (the decoder
 * rescans it), and each must not burn a retry. The short delay lets the
 * rest of a garbled burst arrive before we transmit again. */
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
    /* Rate limit: a burst of line noise should cause one NAK, not dozens,
     * and two nodes must never be able to NAK each other in a fast loop. */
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

/* Give up or try again after a timeout / NAK / garbled reply. */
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
    n->pend.active = 0;                 /* clear BEFORE callback: it may */
    n->stats.requests_failed++;         /* start the next request        */
    if (n->io.on_reply) { n->io.on_reply(n->io.ctx, &rep); }
}

/* ------------------------------------------------------------------ */
/* Responder                                                           */
/* ------------------------------------------------------------------ */
static void handle_request(node_t *n, const proto_frame_t *f)
{
    /* Same request again? Its reply was probably lost: re-send it. */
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
    } else { /* PING */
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

/* ------------------------------------------------------------------ */
/* Requester                                                           */
/* ------------------------------------------------------------------ */
static void handle_reply(node_t *n, const proto_frame_t *f)
{
    if (!n->pend.active || f->seq != n->pend.seq || f->type != n->pend.expect_type) {
        n->stats.stale_replies++;       /* late duplicate of an old reply */
        return;
    }
    if (f->type == PROTO_MSG_EVAL_RSP && f->len != PROTO_EVAL_RSP_LEN) {
        n->stats.stale_replies++;       /* malformed: let the timer retry */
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

/* ------------------------------------------------------------------ */
/* Decoder callbacks                                                   */
/* ------------------------------------------------------------------ */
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
        if (n->pend.active) { arm_fast_retry(n); }  /* never NAK a NAK */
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
        /* We are waiting for a reply and got garbage: most likely it WAS
         * the reply. Retrying soon is faster than waiting for the timeout. */
        arm_fast_retry(n);
    } else {
        /* We are idle, so the garbage was probably a request: ask the
         * peer to resend. SEQ is unknown (frame was corrupt) so send 0. */
        send_nak(n, 0, err);
    }
}

/* ------------------------------------------------------------------ */
/* Public API                                                          */
/* ------------------------------------------------------------------ */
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
        proto_decoder_reset(&n->dec);   /* sender stopped mid-frame */
        n->stats.partial_timeouts++;
    }
    if (n->pend.active && (int32_t)(now - n->pend.deadline_ms) >= 0) {
        retry_or_fail(n);   /* wrap-safe comparison of uint32 times */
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
/**
 * @file    console.c
 * @brief   Line collector implementation (see console.h).
 */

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

    /* CR+LF counts as one line ending */
    if (ch == '\n' && c->last_was_cr) {
        c->last_was_cr = 0;
        return;
    }
    c->last_was_cr = (ch == '\r');

    if (ch == '\r' || ch == '\n') {
        finish_line(c);
        return;
    }
    if (ch == '\b' || ch == 0x7F) {                 /* Backspace / DEL */
        if (c->len > 0) { c->len--; }
        return;
    }
    if (ch == 0x03) {                                /* Ctrl-C: discard */
        c->len = 0;
        c->overflowed = 0;
        c->pending = 0;
        return;
    }
    if ((unsigned char)ch < 0x20 || (unsigned char)ch > 0x7E) {
        return;                                      /* other control / non-ASCII */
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
