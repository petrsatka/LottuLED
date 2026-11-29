#ifndef IR_PROTOCOL_H
#define IR_PROTOCOL_H

#include <stdint.h>

// Common protocol definition shared by the transmitter (ir_tx) and the
// receiver (ir_rx). The receiver decodes symbol lengths directly from
// these nominals, so any change here automatically applies to both sides.
//
// Frame = identification preamble + 4-bit action code.
//
// Note: a HIGH (burst) longer than ~600 us can wake up the AGC of the TSOP
// receiver; a longer HIGH must be split into several bursts with a pause
// of ~1.4 ms between them.

// Symbols (us):
//   short burst = 300 us -> bit 0 (~12 carrier periods)
//   long burst  = 600 us -> bit 1 (~23 periods, maximum safe for the AGC)
//   gap between bits = 1400 us (TSOP AGC stays idle, minimum ~840 us)
//   gap after a section = 4400 us
//   gap at the end = 5400 us (separates the individual transmissions)
#define PULSE_S      300
#define PULSE_L      600
#define GAP_BIT      1400
#define GAP_SECTION  4400
#define GAP_END      5400

// Identification preamble: 3x (long burst, long gap). It means "starting
// transmission". The preamble wakes up the receiver; it is longer and
// unusual compared to the action code so it cannot be confused with the
// data bits.
#define PREAMBLE_LEN   6
static const uint16_t PREAMBLE[PREAMBLE_LEN] = {
  PULSE_L, GAP_SECTION,
  PULSE_L, GAP_SECTION,
  PULSE_L, GAP_SECTION,
};

// Action codes: 4 bits MSB first. Bit 0 = short burst, bit 1 = long burst,
// with a GAP_BIT pause between the bits and a GAP_END pause after the
// last bit.
static const uint8_t CMD_DICE  = 0b1010;  // DICE code
static const uint8_t CMD_MORSE = 0b0101;  // MORSE code
static const uint8_t CMD_LIGHT = 0b1100;  // LIGHT code
static const uint8_t CMD_TIMER = 0b0011;  // TIMER code
static const uint8_t CODE_BITS = 4;

// Frame = preamble + action code; this is how many elements one pulse
// duration array has.
#define FRAME_LEN   (PREAMBLE_LEN + 2 * CODE_BITS)

#endif  // IR_PROTOCOL_H
