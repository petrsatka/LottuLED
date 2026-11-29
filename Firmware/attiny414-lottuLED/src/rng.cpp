#include "rng.h"

// rng.c (Petr) - minimal 16-bit xorshift RNG replacing the core Arduino
// random(): rnd_seed() keeps the state nonzero, rnd() is xorshift
// (shifts 7/9/8), dice() maps 1..6 and big() maps 3000..~9000 without
// modulo division.

static uint16_t s;

void rnd_seed(uint16_t m) {
    s = m ? m : 0xACE1;
}   // the state must not be 0

uint16_t rnd(void) {
    s ^= s << 7;
    s ^= s >> 9;
    s ^= s << 8;
    return s;
}

// 0..5 without modulo: (hi_byte * 6) >> 8 (LED index 0..5)
uint8_t six(void) {
    return ((uint8_t)(rnd() >> 8)) * 6 >> 8;
}

// 1..6 = six() + 1 (dice)
uint8_t dice(void) {
    return six() + 1;
}

// 3000..~9000: 256 values * 23 = 0..5865 -> 3000..8865
uint16_t big(void) {
    return 3000 + (uint8_t)(rnd() >> 8) * 23;
}
