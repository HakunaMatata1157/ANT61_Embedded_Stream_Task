/**
 * @file  check.h
 * @brief Minimal unit-test helpers (no external framework needed).
 */
#ifndef CHECK_H
#define CHECK_H

#include <math.h>
#include <stdint.h>
#include <stdio.h>

static int g_checks __attribute__((unused)) = 0;
static int g_failures = 0;

#define CHECK(cond) do {                                                   \
    g_checks++;                                                            \
    if (!(cond)) {                                                         \
        g_failures++;                                                      \
        printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);           \
    }                                                                      \
} while (0)

#define CHECK_MSG(cond, ...) do {                                          \
    g_checks++;                                                            \
    if (!(cond)) {                                                         \
        g_failures++;                                                      \
        printf("  FAIL %s:%d: ", __FILE__, __LINE__);                      \
        printf(__VA_ARGS__);                                               \
        printf("\n");                                                      \
    }                                                                      \
} while (0)

/* Relative tolerance comparison suitable for single-precision results. */
static inline int close_enough(double got, double want, double rel_tol)
{
    double diff = fabs(got - want);
    double scale = fabs(want) > 1.0 ? fabs(want) : 1.0;
    return diff <= rel_tol * scale;
}

/* eval_status_text() copies into a buffer; rotate 4 buffers so a printf
 * can show several statuses at once. Only defined where eval.h is used. */
#ifdef EVAL_H
static inline const char *st_text(eval_status_t s)
{
    static char bufs[4][EVAL_STATUS_TEXT_MAX];
    static unsigned k;
    char *b = bufs[k++ % 4];
    eval_status_text(s, b, EVAL_STATUS_TEXT_MAX);
    return b;
}
#endif

#define CHECK_SUMMARY(name) do {                                           \
    printf("%-12s %d checks, %d failures\n", name, g_checks, g_failures);  \
    return g_failures ? 1 : 0;                                             \
} while (0)

#endif
