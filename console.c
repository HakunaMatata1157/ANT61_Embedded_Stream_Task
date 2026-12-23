/**
 * @file    console.c
 * @brief   Line collector implementation (see console.h).
 */
#include "console.h"

#include <string.h>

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
