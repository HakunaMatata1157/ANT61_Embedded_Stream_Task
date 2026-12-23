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
#include "fmt.h"

#include <stdint.h>
#include <string.h>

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
/* @hoist-begin  (see tools/build_sketch.py) */
typedef struct { char *buf; size_t size; size_t len; int overflow; } sb_t;
/* @hoist-end */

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
