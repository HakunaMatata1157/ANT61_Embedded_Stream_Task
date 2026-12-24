/* blinker.h - flashes an LED a few times without a delay, so the link keeps running. */
#ifndef BLINKER_H
#define BLINKER_H

#include <stdint.h>

#define BLINK_MS 500    /* on time and off time, as in the MTRX2700 integration task */

typedef struct {
    uint8_t  flashes;
    uint32_t start_ms;
} Blinker;

void    blinker_start(Blinker *b, uint8_t flashes, uint32_t now_ms);
uint8_t blinker_level(Blinker *b, uint32_t now_ms);   /* 1 while the LED should be on */

#endif
