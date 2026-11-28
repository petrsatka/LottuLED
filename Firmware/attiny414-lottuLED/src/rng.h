// rng.h
#ifndef RNG_H
#define RNG_H

#include <stdint.h>

void     rnd_seed(uint16_t m);
uint16_t rnd(void);
uint8_t  six(void);
uint8_t  dice(void);
uint16_t big(void);

#endif
