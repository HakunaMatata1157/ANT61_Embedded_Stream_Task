/**
 * @file  test_misc.c
 * @brief Tests for the console line collector, including serial monitors
 *        that send no line ending (TinkerCAD).
 */
#include <string.h>

#include "check.h"
#include "console.h"

static char lines[16][CONSOLE_LINE_MAX + 1];
static int  n_lines, n_too_long;

static void cap_line(void *ctx, char *line, size_t len, int too_long)
{
    (void)ctx;
    if (too_long) { n_too_long++; return; }
    if (n_lines < 16) { memcpy(lines[n_lines], line, len + 1); n_lines++; }
}

static uint32_t now;

/* Send text the way a serial monitor does: one burst, 1 ms per char */
static void send(console_t *c, const char *s)
{
    while (*s) { console_feed(c, *s++, now); now++; console_poll(c, now); }
}
static void wait_ms(console_t *c, uint32_t ms)
{
    for (uint32_t i = 0; i < ms; i++) { now++; console_poll(c, now); }
}

static void test_line_endings(void)
{
    console_t c;
    console_io_t io = { cap_line, NULL };
    console_init(&c, &io);
    n_lines = 0;

    send(&c, "1+2\r");     CHECK(n_lines == 1 && strcmp(lines[0], "1+2") == 0);
    send(&c, "3*4\r\n");   CHECK(n_lines == 2 && strcmp(lines[1], "3*4") == 0);
    wait_ms(&c, 500);      CHECK(n_lines == 2);   /* CRLF is ONE line, no extra */
    send(&c, "5/6\n");     CHECK(n_lines == 3 && strcmp(lines[2], "5/6") == 0);
    send(&c, "\n");        CHECK(n_lines == 4 && strcmp(lines[3], "") == 0);
}

static void test_no_line_ending(void)
{
    console_t c;
    console_io_t io = { cap_line, NULL };
    console_init(&c, &io);
    n_lines = 0;

    /* TinkerCAD: text arrives with no CR/LF at all */
    send(&c, "-sqrt(2+4.25*8)");
    CHECK(n_lines == 0);                         /* not yet: still arriving */
    wait_ms(&c, CONSOLE_IDLE_MS - 5);
    CHECK(n_lines == 0);
    wait_ms(&c, 10);
    CHECK(n_lines == 1 && strcmp(lines[0], "-sqrt(2+4.25*8)") == 0);
    wait_ms(&c, 1000);
    CHECK(n_lines == 1);                         /* no repeat */

    /* two separate sends */
    send(&c, "1+1"); wait_ms(&c, 300);
    send(&c, "2+2"); wait_ms(&c, 300);
    CHECK(n_lines == 3 && strcmp(lines[1], "1+1") == 0 && strcmp(lines[2], "2+2") == 0);

    /* millis() wrap-around during a line */
    now = 0xFFFFFFF0u;
    send(&c, "7*7"); wait_ms(&c, 300);
    CHECK(n_lines == 4 && strcmp(lines[3], "7*7") == 0);
}

static void test_editing(void)
{
    console_t c;
    console_io_t io = { cap_line, NULL };
    console_init(&c, &io);
    n_lines = 0; n_too_long = 0;

    send(&c, "5-x\b6\r");          CHECK(n_lines == 1 && strcmp(lines[0], "5-6") == 0);
    send(&c, "\x7f\x7f" "7\r");    CHECK(n_lines == 2 && strcmp(lines[1], "7") == 0);
    send(&c, "junk\x03" "8\r");    CHECK(n_lines == 3 && strcmp(lines[2], "8") == 0);
    send(&c, "9\x01\x1b\r");       CHECK(n_lines == 4 && strcmp(lines[3], "9") == 0);

    /* overlong line is rejected as a whole, not truncated */
    for (unsigned i = 0; i < CONSOLE_LINE_MAX + 10; i++) console_feed(&c, '1', now);
    console_feed(&c, '\r', now);
    CHECK(n_lines == 4 && n_too_long == 1);
    send(&c, "ok\r");              CHECK(n_lines == 5 && strcmp(lines[4], "ok") == 0);

    /* overlong without line ending: also rejected after the idle time */
    for (unsigned i = 0; i < CONSOLE_LINE_MAX + 10; i++) console_feed(&c, '2', now);
    wait_ms(&c, 300);
    CHECK(n_too_long == 2 && n_lines == 5);
}

int main(void)
{
    test_line_endings();
    test_no_line_ending();
    test_editing();
    CHECK_SUMMARY("misc");
}
