#ifndef CLOCK_H
#define CLOCK_H

#include "types.h"

extern volatile uint32_t clock_ticks;

/* Install the timer interrupt path, program the PIT for 1 ms ticks, and enable interrupts. */
int clock_init(void);

/* Called by the IRQ0 assembly stub. */
void clkhandler(void);

#endif
