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
#include "eval.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------ */
/* Platform differences                                                */
/* ------------------------------------------------------------------ */
#if defined(__AVR__)
  /* avr-libc: double == float, and the *f() names are not guaranteed to
   * exist in every version, so use the double names. */
  #include <avr/pgmspace.h>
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

/* @hoist-begin  (see tools/build_sketch.py) */
typedef struct {
    const char   *s;       /* input characters                         */
    size_t        len;     /* number of valid characters               */
    size_t        pos;     /* index of next character to read          */
    unsigned      depth;   /* current nesting depth                    */
    eval_status_t status;  /* first error, or EVAL_OK                  */
    size_t        err_pos; /* where the first error was detected       */
} parser_t;
/* @hoist-end */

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
/* @hoist-begin */
typedef enum { FN_SQRT, FN_ABS, FN_NONE } func_t;
/* @hoist-end */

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
