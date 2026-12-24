#ifndef BUTTON_H
#define BUTTON_H

#include <stdint.h>

#define BUTTON_DEBOUNCE_MS 50

typedef void (*button_callback_t)(void);

/* The callback runs inside the interrupt, so it should only set a flag. */
void button_init(button_callback_t cb);
uint8_t button_read(void);

#endif
