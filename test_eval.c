/**
 * @file  test_eval.c
 * @brief Unit + property tests for the expression evaluator.
 *
 * 1. Table of hand-written cases (values and errors, incl. the brief's
 *    example).
 * 2. Randomised differential test: random expression trees are printed as
 *    text, their value is computed independently in double precision, and
 *    the evaluator's float result must agree.
 */
#include <stdlib.h>
#include <string.h>

#include "eval.h"
#include "check.h"

typedef struct { const char *expr; double want; } value_case_t;
typedef struct { const char *expr; eval_status_t want; int pos; } error_case_t;

static const value_case_t VALUES[] = {
    /* the example from the ANT61 brief */
    { "-sqrt(2+4.25*8)",      -6.0 },
    /* each required operator */
    { "1+2",                  3 },
    { "5-8",                  -3 },
    { "6*7",                  42 },
    { "7/2",                  3.5 },
    { "sqrt(16)",             4 },
    { "(1+2)*3",              9 },
    /* precedence and associativity */
    { "1+2*3",                7 },
    { "10-4-3",               3 },          /* left-assoc: (10-4)-3 */
    { "100/10/5",             2 },          /* left-assoc           */
    { "2*3+4*5",              26 },
    { "2^3^2",                512 },        /* right-assoc: 2^(3^2) */
    { "-2^2",                 -4 },         /* -(2^2), like maths   */
    { "(-2)^2",               4 },
    { "2^-1",                 0.5 },
    { "(-2)^3",               -8 },         /* negative base, integer exp */
    { "4^0.5",                2 },
    /* unary signs */
    { "--3",                  3 },
    { "-+-3",                 3 },
    { "+5",                   5 },
    { "3--2",                 5 },
    { "3*-2",                 -6 },
    { "-(-(-1))",             -1 },
    /* numbers */
    { "0",                    0 },
    { "007",                  7 },
    { ".5",                   0.5 },
    { "5.",                   5 },
    { "1e3",                  1000 },
    { "2.5E-2",               0.025 },
    { "1e+2",                 100 },
    { "3.14159",              3.14159 },
    /* whitespace and case */
    { "  1 +\t2 ",            3 },
    { "SQRT( 9 )",            3 },
    { "Abs(-2.5)",            2.5 },
    /* functions */
    { "sqrt(0)",              0 },
    { "sqrt(2)",              1.41421356 },
    { "sqrt(sqrt(16))",       2 },
    { "abs(3-10)",            7 },
    { "sqrt(2)*sqrt(2)",      2 },
    /* nesting */
    { "((((((1))))))",        1 },
    { "(1+(2*(3+(4*(5+6)))))", 95 },
    /* -0 is normalised */
    { "-0",                   0 },
    { "0*-1",                 0 },
};

static const error_case_t ERRORS[] = {
    { "",            EVAL_ERR_EMPTY,        0 },
    { "   ",         EVAL_ERR_EMPTY,        0 },
    { "1+",          EVAL_ERR_SYNTAX,       2 },
    { "*2",          EVAL_ERR_SYNTAX,       0 },
    { "1**2",        EVAL_ERR_SYNTAX,       2 },
    { "2 3",         EVAL_ERR_SYNTAX,       2 },
    { "2(3)",        EVAL_ERR_SYNTAX,       1 },  /* no implicit multiply */
    { "1+2$",        EVAL_ERR_BAD_CHAR,     3 },
    { "#",           EVAL_ERR_BAD_CHAR,     0 },
    { "(1+2",        EVAL_ERR_PAREN,        0 },
    { "1+2)",        EVAL_ERR_PAREN,        3 },
    { "()",          EVAL_ERR_PAREN,        1 },
    { "sqrt(4",      EVAL_ERR_PAREN,        4 },
    { "sqr(4)",      EVAL_ERR_UNKNOWN_FUNC, 0 },
    { "x",           EVAL_ERR_UNKNOWN_FUNC, 0 },
    { "sqrt 4",      EVAL_ERR_SYNTAX,       5 },
    { "1/0",         EVAL_ERR_DIV_ZERO,     1 },
    { "1/(2-2)",     EVAL_ERR_DIV_ZERO,     1 },
    { "0^-1",        EVAL_ERR_DIV_ZERO,     1 },
    { "sqrt(-1)",    EVAL_ERR_DOMAIN,       0 },
    { "-sqrt(-0.01)",EVAL_ERR_DOMAIN,       1 },
    { "(-8)^0.5",    EVAL_ERR_DOMAIN,       4 },
    { "1e39",        EVAL_ERR_OVERFLOW,     0 },
    { "1e30*1e30",   EVAL_ERR_OVERFLOW,     4 },
    { "10^40",       EVAL_ERR_OVERFLOW,     2 },
    { "1.2.3",       EVAL_ERR_BAD_NUMBER,   0 },
    { ".",           EVAL_ERR_BAD_NUMBER,   0 },
    { "1e",          EVAL_ERR_BAD_NUMBER,   0 },
    { "1e+",         EVAL_ERR_BAD_NUMBER,   0 },
    { "1,5",         EVAL_ERR_SYNTAX,       1 },
};

static void test_table(void)
{
    for (size_t i = 0; i < sizeof(VALUES) / sizeof(VALUES[0]); i++) {
        eval_result_t r = eval_expression(VALUES[i].expr, strlen(VALUES[i].expr));
        CHECK_MSG(r.status == EVAL_OK, "\"%s\": status %d (%s)",
                  VALUES[i].expr, r.status, st_text(r.status));
        CHECK_MSG(close_enough(r.value, VALUES[i].want, 1e-6),
                  "\"%s\": got %.9g want %.9g", VALUES[i].expr, r.value, VALUES[i].want);
    }
    for (size_t i = 0; i < sizeof(ERRORS) / sizeof(ERRORS[0]); i++) {
        eval_result_t r = eval_expression(ERRORS[i].expr, strlen(ERRORS[i].expr));
        CHECK_MSG(r.status == ERRORS[i].want, "\"%s\": status %d (%s), want %d (%s)",
                  ERRORS[i].expr, r.status, st_text(r.status),
                  ERRORS[i].want, st_text(ERRORS[i].want));
        CHECK_MSG(r.err_pos == ERRORS[i].pos, "\"%s\": err_pos %u, want %d",
                  ERRORS[i].expr, r.err_pos, ERRORS[i].pos);
    }
}

static void test_limits(void)
{
    char buf[512];
    eval_result_t r;
    const int D = (int)EVAL_MAX_DEPTH;

    /* Depth limit: D-1 brackets accepted, D rejected without crashing */
    memset(buf, 0, sizeof(buf));
    for (int i = 0; i < D - 1; i++) strcat(buf, "(");
    strcat(buf, "1");
    for (int i = 0; i < D - 1; i++) strcat(buf, ")");
    r = eval_expression(buf, strlen(buf));
    CHECK_MSG(r.status == EVAL_OK && r.value == 1, "%d brackets: %s", D - 1, st_text(r.status));

    memset(buf, 0, sizeof(buf));
    for (int i = 0; i < D; i++) strcat(buf, "(");
    strcat(buf, "1");
    for (int i = 0; i < D; i++) strcat(buf, ")");
    r = eval_expression(buf, strlen(buf));
    CHECK(r.status == EVAL_ERR_TOO_DEEP);

    /* A long chain of unary minus is also depth-limited */
    memset(buf, '-', 40); buf[40] = '1'; buf[41] = '\0';
    r = eval_expression(buf, strlen(buf));
    CHECK(r.status == EVAL_ERR_TOO_DEEP);

    /* So is a long chain of powers (right recursion) */
    buf[0] = '\0';
    for (int i = 0; i < 25; i++) strcat(buf, "1^");
    strcat(buf, "1");
    r = eval_expression(buf, strlen(buf));
    CHECK(r.status == EVAL_ERR_TOO_DEEP);

    /* Length limit */
    memset(buf, '1', EVAL_MAX_EXPR_LEN);
    r = eval_expression(buf, EVAL_MAX_EXPR_LEN);
    CHECK(r.status == EVAL_ERR_OVERFLOW || r.status == EVAL_ERR_BAD_NUMBER);
    memset(buf, '1', EVAL_MAX_EXPR_LEN + 1);
    r = eval_expression(buf, EVAL_MAX_EXPR_LEN + 1);
    CHECK(r.status == EVAL_ERR_TOO_LONG);

    /* Long but valid: 1+1+...+1 exactly at the length limit */
    buf[0] = '\0';
    int ones = (int)(EVAL_MAX_EXPR_LEN + 1) / 2;       /* "1+" * (ones-1) + "1" */
    for (int i = 0; i < ones - 1; i++) strcat(buf, "1+");
    strcat(buf, "1");
    CHECK(strlen(buf) <= EVAL_MAX_EXPR_LEN);
    r = eval_expression(buf, strlen(buf));
    CHECK(r.status == EVAL_OK && r.value == (float)ones);

    /* Not NUL-terminated: only len characters are read */
    r = eval_expression("12+3XXXX", 4);
    CHECK(r.status == EVAL_OK && r.value == 15);

    /* Embedded NUL ends the expression */
    r = eval_expression("2+2\0+9", 6);
    CHECK(r.status == EVAL_OK && r.value == 4);

    /* NULL pointer */
    r = eval_expression(NULL, 5);
    CHECK(r.status == EVAL_ERR_EMPTY);

    /* status text exists for every code, fits the documented buffer size,
     * is truncated safely, and out-of-range codes are safe */
    char t[EVAL_STATUS_TEXT_MAX];
    for (int s = 0; s < EVAL_ERR_COUNT; s++) {
        size_t n = eval_status_text((eval_status_t)s, t, sizeof t);
        CHECK(n > 0 && n < EVAL_STATUS_TEXT_MAX - 1);
    }
    eval_status_text((eval_status_t)99, t, sizeof t);
    CHECK(strcmp(t, "unknown error") == 0);
    char small[5];
    CHECK(eval_status_text(EVAL_ERR_DIV_ZERO, small, sizeof small) == 4);
    CHECK(strcmp(small, "divi") == 0);
    CHECK(eval_status_text(EVAL_OK, NULL, 10) == 0);
}

/* ---------- randomised differential test ---------- */

static uint64_t rng_state = 12345;
static unsigned rnd(unsigned n)
{
    rng_state = rng_state * 6364136223846793005ULL + 1442695040888963407ULL;
    return (unsigned)((rng_state >> 33) % n);
}

/* Build a random expression into s, return its exact value (double).
 * Only operations whose float result stays close to the double result are
 * generated: small integer/decimal literals, + - * and division by values
 * that are kept away from zero, sqrt of non-negative values. */
static double gen(char *s, size_t cap, int depth)
{
    char a[256], b[256];
    unsigned k = depth <= 0 ? 0 : rnd(7);
    switch (k) {
    case 0: {                                    /* literal */
        int whole = (int)rnd(100);
        int frac  = (int)rnd(4) * 25;            /* .00 .25 .50 .75: exact */
        if (frac) snprintf(s, cap, "%d.%02d", whole, frac);
        else      snprintf(s, cap, "%d", whole);
        return whole + frac / 100.0;
    }
    case 1: { double x = gen(a, sizeof a, depth - 1), y = gen(b, sizeof b, depth - 1);
              snprintf(s, cap, "(%s+%s)", a, b); return x + y; }
    case 2: { double x = gen(a, sizeof a, depth - 1), y = gen(b, sizeof b, depth - 1);
              snprintf(s, cap, "(%s-%s)", a, b); return x - y; }
    case 3: { double x = gen(a, sizeof a, depth - 1), y = gen(b, sizeof b, depth - 1);
              snprintf(s, cap, "%s*%s", a, b); return x * y; }
    case 4: { double x = gen(a, sizeof a, depth - 1);
              int d = 1 + (int)rnd(9);
              snprintf(s, cap, "%s/%d", a, d); return x / d; }
    case 5: { double x = gen(a, sizeof a, depth - 1);
              snprintf(s, cap, "sqrt(abs(%s))", a); return sqrt(fabs(x)); }
    default:{ double x = gen(a, sizeof a, depth - 1);
              snprintf(s, cap, "-(%s)", a); return -x; }
    }
}

static void test_random(void)
{
    char expr[256];
    int n = 40000, mismatches = 0, tested = 0;
    for (int i = 0; i < n; i++) {
        double want = gen(expr, sizeof expr, 3);
        size_t len = strlen(expr);
        if (len > EVAL_MAX_EXPR_LEN) continue;   /* skip: too long to send */
        tested++;
        eval_result_t r = eval_expression(expr, len);
        /* float has ~7 significant digits; allow for rounding that
         * accumulates over a few operations */
        if (r.status != EVAL_OK || !close_enough(r.value, want, 2e-5)) {
            if (mismatches++ < 5)
                printf("  random mismatch: %s -> %d %.9g, want %.9g\n",
                       expr, r.status, r.value, want);
        }
    }
    printf("  random: %d expressions compared with double precision\n", tested);
    CHECK(tested > 10000);
    CHECK_MSG(mismatches == 0, "%d random mismatches", mismatches);
}

/* Fuzz: random strings over the expression alphabet (and some junk) must
 * never crash, read out of bounds (ASan), hit undefined behaviour (UBSan),
 * or return an out-of-range status / error position. */
static void test_fuzz(void)
{
    static const char alphabet[] = "0123456789..++--**//^^(((())))sqrtabSQe E\t$#";
    char buf[160];
    int bad = 0;
    for (int i = 0; i < 300000; i++) {
        size_t len = rnd(EVAL_MAX_EXPR_LEN + 10);
        for (size_t k = 0; k < len; k++) buf[k] = alphabet[rnd(sizeof alphabet - 1)];
        eval_result_t r = eval_expression(buf, len);
        if ((unsigned)r.status >= EVAL_ERR_COUNT) bad++;
        if (r.status != EVAL_OK && r.status != EVAL_ERR_TOO_LONG && r.err_pos > len) bad++;
        if (r.status == EVAL_OK && !isfinite(r.value)) bad++;
    }
    CHECK_MSG(bad == 0, "%d fuzz anomalies", bad);
}

int main(void)
{
    test_table();
    test_limits();
    test_random();
    test_fuzz();
    CHECK_SUMMARY("eval");
}
