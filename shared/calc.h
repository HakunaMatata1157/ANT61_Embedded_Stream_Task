/* calc.h - evaluates expressions such as "-sqrt(2+4.25*8)".
 * Plain C with no hardware access, so the same file runs on a PC, an Uno and an STM32. */
#ifndef CALC_H
#define CALC_H

#include <stdint.h>

#define CALC_MAX_DEPTH   10   /* nested brackets; bounds the stack used by recursion */
#define CALC_RESULT_SIZE 20   /* buffer size needed by calc_format() */

typedef enum {
    CALC_OK = 0,
    CALC_ERR_SYNTAX,
    CALC_ERR_BRACKET,
    CALC_ERR_NAME,
    CALC_ERR_DIV_ZERO,
    CALC_ERR_NEG_SQRT,
    CALC_ERR_OVERFLOW,
    CALC_ERR_DEPTH
} CalcStatus;

/* Evaluates null-terminated text. On success *value holds the result.
 * On failure *position holds the index of the character that caused it. */
CalcStatus calc_evaluate(const char *text, float *value, uint8_t *position);

/* Writes value as text: always a decimal point, up to 7 significant digits,
 * e.g. -6.0, 0.3333333, 1.23456e8. Returns the length. */
uint8_t calc_format(float value, char *out);

#endif
