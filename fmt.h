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

#include <stddef.h>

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
