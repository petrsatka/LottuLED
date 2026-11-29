#include <Arduino.h>
#include <util/atomic.h>
#include "ir_protocol.h"
#include "ir_rx.h"

// Receiver part: TSOP38438 on PA2 (PIN_PA2).
//
// The TSOP holds its input LOW while it receives the carrier; without a
// carrier the input is HIGH. Each level on PA2 corresponds to exactly one
// element of the transmitted array: even index (carrier burst) lands on a
// LOW level, odd index (pause) on a HIGH level. The silence before the
// first burst does not belong to the array, it only serves to synchronize
// the beginning of a frame:
//
//   array: ... | burst | pause | burst | pause | burst | ...
//   PA2:  HIGH   LOW     HIGH    LOW     HIGH    LOW     HIGH ...
//   element: (sync)  0       1       2       3       4    (onward)
//
// The interrupt is triggered on both edges; each edge ends one level and
// thus one element. The handlers are therefore split according to the
// level of PA2 that just ended ("low"/"high" = the level on PA2, not the
// protocol symbol):
//   a pause ended (PA2 HIGH -> LOW)  -> rxOnGapEnd(dur)
//   a burst ended  (PA2 LOW -> HIGH) -> rxOnBurstEnd(dur)
//
// The decoder knows no fixed windows. The index rxIndex tells which
// element of the frame is being received and it checks its length directly
// against the transmitter's data:
//   rxIndex < PREAMBLE_LEN       : match with PREAMBLE[rxIndex] (preamble)
//   odd rxIndex (pause)          : match with GAP_BIT (gap between code bits)
//   even rxIndex >= PREAMBLE_LEN : classification PULSE_S = bit 0 / PULSE_L = bit 1
// all within the RX_TOL_PCT tolerance. After receiving CODE_BITS bits the
// ISR sets rxCodeReady; the code is picked up by the main loop via
// irRxGetCommand(), so delay() and other long operations can run in the
// handler. The final GAP_END pause at the end of a frame is not checked -
// it is covered by the synchronization before the next frame (for a sane
// protocol GAP_END must be longer than all pauses inside a frame).

#define IR_RX_PIN   PIN_PA2   // TSOP input (constant from Pins_Arduino.h)
#define RX_TOL_PCT 30         // allowed length deviation (+/- % of the nominal)
// Consistent with RX_TOL_PCT = 30: the PULSE_S (210..390) and PULSE_L
// (420..780) bands are disjoint, the bit boundary lies exactly between
// them.

#define RX_IDLE FRAME_LEN // rxIndex == RX_IDLE: outside a frame, waiting for a new one
#define RX_FIRST 0        // rxIndex == RX_FIRST: the next edge ends the first burst

// One frame element = one level on PA2. rxIndex has the same meaning as
// the index of the transmitted array: it tells which frame element we are
// currently receiving.
static volatile uint8_t  rxIndex      = RX_IDLE;
static volatile uint8_t  rxBits       = 0;   // received code, shifted MSB first
static volatile uint8_t  rxCode       = 0;
static volatile uint8_t  rxCodeReady  = 0;
static volatile uint8_t  rxMuted      = 1;   // 1 = interrupts from the TSOP are ignored
static volatile uint32_t rxLastEdgeUs = 0;
static volatile uint16_t rxSyncGapUs  = 0;   // pause required before the start of a frame

// Internal reception control: tx and rx use it; enabling always resets the
// decoder, disabling discards the frame in progress (details at the
// definitions below).
static void rxEnable();
static void rxDisable();

// Bitmask of PA2 in port A (PORT_INT2_bm), for the ISR and for reading the
// level from VPORTA. Computed from the IR_RX_PIN constant, so a pin change
// propagates here automatically.
#define IR_RX_bm  digitalPinToBitMask(IR_RX_PIN)

// From the largest pause inside a frame (the PREAMBLE pauses and the GAP_BIT
// gaps between code bits) and from the final GAP_END pause it computes the
// threshold pause for synchronizing the frame start (halfway between the
// two). Called from irRxInit().
static void rxComputeSyncGap() {
  uint16_t innerMax = GAP_BIT;               // gap between code bits
  for (uint8_t i = 1; i < PREAMBLE_LEN; i += 2) {
    if (PREAMBLE[i] > innerMax) innerMax = PREAMBLE[i];
  }
  rxSyncGapUs = ((uint32_t)innerMax + GAP_END) / 2;
}

// True when the measured length matches the nominal length within the
// RX_TOL_PCT tolerance.
static bool rxWithinTol(uint32_t dur, uint16_t nominal) {
  uint32_t tol = ((uint32_t)nominal * RX_TOL_PCT) / 100;
  return dur + tol >= nominal && dur <= nominal + tol;
}

// A pause ended (PA2 HIGH -> LOW; dur is the pause length). The first
// pause in silence marks the frame start, every further pause verifies the
// length of the corresponding odd element of the array.
static void rxOnGapEnd(uint32_t dur) {
  if (rxIndex == RX_IDLE) {
    if (dur >= rxSyncGapUs) {                // long silence -> frame start
      rxBits  = 0;
      rxIndex = RX_FIRST;                    // the next edge verifies the first burst
    }
    return;
  }
  uint16_t expect = (rxIndex < PREAMBLE_LEN) ? PREAMBLE[rxIndex] : GAP_BIT;
  if (rxWithinTol(dur, expect)) {
    rxIndex++;
  } else {                                   // unexpected length -> discard
    rxIndex = RX_IDLE;
  }
}

// A burst ended (PA2 LOW -> HIGH; dur is the burst length). The preamble
// bursts are verified against PREAMBLE, from then on these are data bits:
// the shorter PULSE_S = 0, the longer PULSE_L = 1.
static void rxOnBurstEnd(uint32_t dur) {
  if (rxIndex == RX_IDLE) return;

  if (rxIndex < PREAMBLE_LEN) {              // still the preamble
    if (rxWithinTol(dur, PREAMBLE[rxIndex])) {
      rxIndex++;
    } else {                                 // unexpected length -> discard
      rxIndex = RX_IDLE;
    }
    return;
  }

  bool isOne = rxWithinTol(dur, PULSE_L);
  if (!isOne && !rxWithinTol(dur, PULSE_S)) {
    rxIndex = RX_IDLE;                       // TSOP echo / disturbance, discard
    return;
  }
  rxBits = (rxBits << 1) | (isOne ? 1 : 0);
  if ((rxIndex - PREAMBLE_LEN) / 2 + 1 == CODE_BITS) {  // code complete
    rxCode      = rxBits;
    rxCodeReady = 1;
    rxIndex     = RX_IDLE; // the pause behind the code merges with the silence before the next frame
    return;
  }
  rxIndex++;                                 // next element (gap between bits)
}

// Enabling reception: reset the decoder (rxIndex = RX_IDLE, rxLastEdgeUs =
// current time), so nothing that "arrived" during the disabled reception
// gets processed.
static void rxEnable() {
  ATOMIC_BLOCK(ATOMIC_RESTORESTATE) {
    rxLastEdgeUs = micros();
    rxIndex = RX_IDLE;         // after the silence of our own transmission we wait
    rxMuted = 0;               // for a new sync gap from the next transmitter
  }
}

// Disabling reception: the TSOP ISR returns right after clearing the flag,
// no edge is processed. The frame in progress is discarded - rxLastEdgeUs
// stops matching the real time.
static void rxDisable() {
  ATOMIC_BLOCK(ATOMIC_RESTORESTATE) {
    rxMuted = 1;
    rxIndex = RX_IDLE;
  }
}

// Receiving during our own transmission is always disabled (called by the
// ir_tx module, see transmitPulses()). The disabling lasts until the call
// of irRxEnable(), so during continuous transmission (morse) the reception
// stays disabled between the frames too and the module does not receive
// its own frames nor the frames of the counterpart.
void irRxDisable() {
  rxDisable();
}

// Re-enable on demand - after continuous transmission, otherwise the module
// would not receive its own transmission nor the counterpart signal.
void irRxEnable() {
  rxEnable();
}

// Idle on the TSOP input: at least `us` us have passed since the last edge
// AND the input of the TSOP is in the idle HIGH state (read directly from
// VPORTA, an analogue of ledWrite - the digitalRead wrapper would break
// out of the image). The level condition ensures that (1) a signal pulling
// the input LOW is never counted as idle and (2) a freshly enabled
// reception cannot flicker - rxEnable() plants a synthetic "last edge"
// timestamp (boot / end of own transmission), by which a clean-air first
// GAP_END would otherwise look like a signal just ended (the DETECTOR
// blipped all LEDs at startup from EEPROM and went dark).
bool irRxQuiet(uint32_t us) {
  uint32_t edge;
  ATOMIC_BLOCK(ATOMIC_RESTORESTATE) { edge = rxLastEdgeUs; }
  return (VPORTA.IN & IR_RX_bm) != 0 && (uint32_t)(micros() - edge) >= us;
}

// Interrupt from the TSOP (PA2, both edges). micros() in the ISR may be
// shortened by ~1 ms when overlapping with its own timer overflow, the
// decoder tolerances cover that.
ISR(PORTA_PORT_vect) {
  if (PORTA.INTFLAGS & IR_RX_bm) {
    PORTA.INTFLAGS = IR_RX_bm;               // the flag clears by writing 1
    if (rxMuted) {                           // own transmission: right out,
      return;                                // nothing is measured or decoded
    }
    uint32_t now = micros();
    uint32_t dur = now - rxLastEdgeUs;         // length of the level that just ended
    rxLastEdgeUs = now;
    // We read VPORTA.IN only AFTER the edge: we see the level that the
    // edge just STARTED, not the one it ended. PA2 is HIGH when idle (TSOP
    // without carrier), a burst pulls it LOW -> the falling edge ended a
    // pause (rxOnGapEnd) and the rising edge ended a burst (rxOnBurstEnd).
    bool falling = !(VPORTA.IN & IR_RX_bm);    // after the edge LOW = falling edge
    if (falling) {
      rxOnGapEnd(dur);                         // HIGH ended -> a pause ended
    } else {
      rxOnBurstEnd(dur);                       // LOW ended -> a burst ended
    }
  }
}

void irRxInit() {
  PORTA.DIRCLR = IR_RX_bm;                  // input (replacement for pinMode, analogue
                                            // of the ir_tx PORT registers)
  // Interrupt on both edges; PIN2CTRL addressed via the pin constant.
  *(getPINnCTRLregister(digitalPinToPortStruct(IR_RX_PIN),
                        digitalPinToBitPosition(IR_RX_PIN))) =
    PORT_ISC_BOTHEDGES_gc;
  rxComputeSyncGap();  // the synchronization gap computed from the PREAMBLE array
  irRxEnable();        // reception enabled from the start
}

// Picks up the code of a complete frame (takes only the flag from the ISR,
// so delay() and other long operations can run in the handler). Returns
// true when a complete frame arrived since the last call.
bool irRxGetCommand(uint8_t* code) {
  uint8_t c;
  uint8_t ready;
  ATOMIC_BLOCK(ATOMIC_RESTORESTATE) {
    c     = rxCode;
    ready = rxCodeReady;
    rxCodeReady = 0;
  }
  *code = c;
  return ready != 0;
}
