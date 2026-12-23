/**
 * @file  test_fmt.c
 * @brief Tests for the float formatter.
 *
 * fmt.c uses only float and integer arithmetic (as on the ATmega328P), so
 * these tests on the PC check the same rounding behaviour the Arduino has. Besides fixed
 * cases there are two properties over 200,000 random floats:
 *   1. round trip: parsing the text gives back the value to 6 digits
 *   2. accuracy: compared with an exact (double) rounding to 6 digits,
 *      the last digit is never off by more than 1 anywhere, and is ALWAYS
 *      exactly right for 1e-11 <= |v| < 1e24 (the integer path in fmt.c).
 */
#include <stdlib.h>
#include <string.h>

#include "check.h"
#include "fmt.h"

typedef struct { float v; const char *want; } fmt_case_t;

static const fmt_case_t CASES[] = {
    { -6.0f,          "-6.0" },        /* the brief's expected output */
    { 6.0f,           "6.0" },
    { 0.0f,           "0.0" },
    { -0.0f,          "0.0" },
    { 1.5f,           "1.5" },
    { 0.1f,           "0.1" },
    { 0.25f,          "0.25" },
    { 3.5f,           "3.5" },
    { 42.0f,          "42.0" },
    { 100.0f,         "100.0" },
    { 125.0f,         "125.0" },
    { 123456.0f,      "123456.0" },
    { 999999.0f,      "999999.0" },
    { 1234567.0f,     "1.23457e+06" },
    { 1e6f,           "1.0e+06" },
    { 0.0001f,        "0.0001" },
    { 0.00001234f,    "1.234e-05" },
    { 1.0f / 3.0f,    "0.333333" },
    { 2.0f / 3.0f,    "0.666667" },
    { 1.41421356f,    "1.41421" },     /* sqrt(2) */
    { -123.456f,      "-123.456" },
    { 3.4e38f,        "3.4e+38" },
    { 1.99999988f,    "2.0" },         /* rounding carries into next digit */
    { 9.9999995f,     "10.0" },
    { 0.5f,           "0.5" },
};

static void test_table(void)
{
    char buf[FMT_REAL_BUF_SIZE];
    for (size_t i = 0; i < sizeof(CASES) / sizeof(CASES[0]); i++) {
        size_t n = fmt_real(CASES[i].v, buf, sizeof buf);
        CHECK_MSG(strcmp(buf, CASES[i].want) == 0, "%.9g -> \"%s\", want \"%s\"",
                  CASES[i].v, buf, CASES[i].want);
        CHECK(n == strlen(buf));
    }
}

static void test_special(void)
{
    char buf[FMT_REAL_BUF_SIZE];
    fmt_real(NAN, buf, sizeof buf);        CHECK(strcmp(buf, "nan") == 0);
    fmt_real(INFINITY, buf, sizeof buf);   CHECK(strcmp(buf, "inf") == 0);
    fmt_real(-INFINITY, buf, sizeof buf);  CHECK(strcmp(buf, "-inf") == 0);

    /* Too-small buffer: returns 0 and leaves an empty, terminated string */
    char tiny[4];
    CHECK(fmt_real(-123.5f, tiny, sizeof tiny) == 0);
    CHECK(tiny[0] == '\0');
    CHECK(fmt_real(1.0f, NULL, 10) == 0);
    CHECK(fmt_real(1.0f, buf, 0) == 0);
}

static uint64_t rng = 777;
static unsigned rnd32(void)
{
    rng = rng * 6364136223846793005ULL + 1442695040888963407ULL;
    return (unsigned)(rng >> 32);
}

/* Exact 6-significant-digit mantissa of v, computed in double. */
static long exact_mantissa(double a, int *e10)
{
    int e = (int)floor(log10(a));
    long m = lround(a / pow(10.0, e - 5));
    if (m >= 1000000) { e++; m = lround(a / pow(10.0, e - 5)); }
    if (m < 100000)   { e--; m = lround(a / pow(10.0, e - 5)); }
    *e10 = e;
    return m;
}

static void test_random(void)
{
    char buf[FMT_REAL_BUF_SIZE];
    int tested = 0, exact = 0, off_by_more = 0, too_long = 0;
    int in_range = 0, in_range_exact = 0;   /* 1e-11 <= |v| < 1e24 */
    for (int i = 0; i < 200000; i++) {
        unsigned bits = rnd32();
        float v;
        memcpy(&v, &bits, sizeof v);
        if (!isfinite(v) || v == 0) continue;
        if (fabsf(v) < 1e-37f) continue;   /* AVR has no subnormal floats */

        size_t n = fmt_real(v, buf, sizeof buf);
        if (n == 0) { too_long++; continue; }
        tested++;

        /* Compare our 6 digits with the exact rounding, in units of the
         * 6th significant digit */
        double back = strtod(buf, NULL);
        int e_ex;
        long m_ex = exact_mantissa(fabs((double)v), &e_ex);
        double unit = pow(10.0, e_ex - 5);
        long diff = lround(fabs(fabs(back) - (double)m_ex * unit) / unit);
        int realistic = fabsf(v) >= 1e-11f && fabsf(v) < 1e24f;
        if (realistic) { in_range++; if (diff == 0) in_range_exact++; }
        if (diff == 0) exact++;
        else if (diff > 1) {
            if (off_by_more++ < 5) printf("  fmt: %.9g -> \"%s\" (exact %ld e%d)\n", v, buf, m_ex, e_ex);
        }
        if ((back < 0) != (v < 0)) off_by_more++;
    }
    printf("  fmt: %d random floats: %.3f%% exactly rounded overall, "
           "%d of %d in 1e-11..1e24 exactly rounded, %d off by >1 digit\n",
           tested, 100.0 * exact / tested, in_range_exact, in_range, off_by_more);
    CHECK(too_long == 0);
    CHECK(off_by_more == 0);                /* never more than 1 digit out */
    CHECK(in_range > 20000);
    CHECK(in_range_exact == in_range);      /* realistic range: always exact */
}

int main(void)
{
    test_table();
    test_special();
    test_random();
    CHECK_SUMMARY("fmt");
}
