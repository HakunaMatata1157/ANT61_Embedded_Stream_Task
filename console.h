/**
 * @file    console.h
 * @brief   Collects text from a serial monitor into lines (portable, no hardware).
 *
 * Works with every way a serial monitor can end a line:
 *   - CR, LF or CR+LF (Arduino IDE "Newline", PuTTY, ...)
 *   - NO line ending at all (TinkerCAD's Serial Monitor, Arduino IDE
 *     "No line ending"): the line is taken as complete once no new
 *     character has arrived for CONSOLE_IDLE_MS. Those monitors send the
 *     whole text in one burst, so a pause means the line is finished.
 * Backspace and Ctrl-C are handled for real terminals. Characters are not
 * echoed: the application prints the completed line itself.
 */
#ifndef CONSOLE_H
#define CONSOLE_H

#include <stddef.h>
#include <stdint.h>

#define CONSOLE_LINE_MAX 64u
#define CONSOLE_IDLE_MS  150u

typedef struct {
    /** Called with a NUL-terminated line. too_long = 1 means the text was
     *  longer than CONSOLE_LINE_MAX and was discarded (line is empty). */
    void (*on_line)(void *ctx, char *line, size_t len, int too_long);
    void *ctx;
} console_io_t;

typedef struct {
    console_io_t io;
    char         line[CONSOLE_LINE_MAX + 1];
    size_t       len;
    int          pending;       /* characters received since the last line */
    int          last_was_cr;
    int          overflowed;
    uint32_t     last_char_ms;
} console_t;

void console_init(console_t *c, const console_io_t *io);

/** Feed one received character; now_ms = current time in milliseconds. */
void console_feed(console_t *c, char ch, uint32_t now_ms);

/** Call regularly: completes a line that had no line ending. */
void console_poll(console_t *c, uint32_t now_ms);

#endif /* CONSOLE_H */
