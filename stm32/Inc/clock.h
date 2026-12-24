#ifndef CLOCK_H
#define CLOCK_H

#include <stdint.h>

#define SYSTEM_CLOCK_HZ 8000000UL   /* the internal oscillator, which runs after reset */

void     clock_init(void);          /* also turns on the FPU */
uint32_t clock_ms(void);

#endif
