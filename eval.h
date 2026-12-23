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

#include <stddef.h>
#include <stdint.h>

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
