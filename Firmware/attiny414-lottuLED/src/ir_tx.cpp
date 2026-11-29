#include <Arduino.h>
#include "ir_protocol.h"
#include "ir_tx.h"

// Transmitter of the IR pulse sequences, carrier 38.2 kHz on PA3 (IR LED).
//
// transmitPulses() gets an array of pulse durations in us, always
// alternating: HIGH = carrier burst length, LOW = silence length. The
// element count must be even (HIGH, LOW, HIGH, LOW, ...). The sequence is
// transmitted once; when the array ends with silence, a repetition
// continues with the same interval.

#define IR_EMIT_PIN  PIN_PA3   // IR LED (constant from Pins_Arduino.h)

// TCA0.SPLIT clock = F_CPU(10 MHz) / CLKSEL_DIV2 = 5 MHz.
// One 38.2 kHz period = 5 MHz x 26.25 us = 131.25 ticks -> HPER=130.
#define IR_TCA_HPER    130    // 131 ticks @ 5 MHz = 26.2 us = 38.2 kHz
#define IR_TCA_HCMP0   65     // ~50% duty cycle

// The carrier runs from init continuously. It is turned on/off via the
// HCMP0 duty cycle: IR_TCA_HCMP0 (~50 %) = HIGH, 0 = LED off. A write to
// HCMP0 is buffered and takes effect at the beginning of the next carrier
// period (at the latest ~26 us), so the burst durations are quantized to
// whole carrier periods. The pad is always driven by the comparator, it
// cannot freeze in the HIGH state and no waiting loop is needed when
// switching off.
void irTxInit() {
  PORTA.DIRSET = digitalPinToBitMask(IR_EMIT_PIN); // PA3 as output - without
                                                  // DIR=1 the WO3 never
                                                  // reaches the pad
  TCA0.SPLIT.CTRLB = TCA_SPLIT_HCMP0EN_bm;    // WO3 = HCMP0 output (-> PA3)
  TCA0.SPLIT.HPER  = IR_TCA_HPER;
  TCA0.SPLIT.HCMP0 = 0;                       // 0 % duty cycle = LED off
  TCA0.SPLIT.CTRLA = TCA_SPLIT_CLKSEL_DIV2_gc | TCA_SPLIT_ENABLE_bm;
}

static void irCarrierOn() {
  TCA0.SPLIT.HCMP0 = IR_TCA_HCMP0;       // ~50 % duty cycle - carrier runs
}

static void irCarrierOff() {
  TCA0.SPLIT.HCMP0 = 0;                  // 0 % duty cycle - LED off
}

// Frame = preamble + action code; as many RAM elements suffice.
static uint16_t frame[FRAME_LEN];

// Assembles the frame: preamble + 4-bit code (MSB first) + final gap.
static void buildFrame(uint8_t code) {
  uint8_t n = 0;
  for (uint8_t i = 0; i < PREAMBLE_LEN; i++) frame[n++] = PREAMBLE[i];
  for (uint8_t b = 0; b < CODE_BITS; b++) {
    uint8_t bit = (code >> (CODE_BITS - 1 - b)) & 1;
    frame[n++] = bit ? PULSE_L : PULSE_S;
    frame[n++] = (b == CODE_BITS - 1) ? GAP_END : GAP_BIT;
  }
}

// Transmits a pulse sequence: array of pulse durations (us), alternating
// HIGH = carrier burst and LOW = silence, the element count must be even.
// The receiver is not affected in any way - the caller must have it
// disabled during transmission (irRxDisable).
static void transmitPulses(const uint16_t* pulses, uint8_t count) {
  for (uint8_t i = 0; i + 1 < count; i += 2) {
    irCarrierOn();
    delayMicroseconds(pulses[i]);         // HIGH = carrier burst
    irCarrierOff();
    delayMicroseconds(pulses[i + 1]);     // LOW = silence
  }
}

// Assembles the frame (preamble + action code) and transmits it.
void irTxSend(uint8_t code) {
  buildFrame(code);
  transmitPulses(frame, FRAME_LEN);
}
