#include <Arduino.h>
#include <EEPROM.h>
#include "ir_protocol.h"
#include "ir_tx.h"
#include "ir_rx.h"
#include "buttons.h"

// ATtiny414 - IR transmitter/receiver of pulse sequences.
//
// Hardware pins:
//   PA3 = IR TX LED (carries the 38.2 kHz carrier) - ir_tx module
//   PA2 = TSOP38428 input (receiver)               - ir_rx module
//   PB3 = button (active LOW, internal pullup)     - buttons module
//
// Protocol (shared description in ir_protocol.h): frame = identification
// preamble + 4-bit action code. The receiver decodes symbol lengths from
// the transmitter's nominal lengths, so any protocol change on the TX
// side automatically applies to the RX side too.

// Mode indicator LEDs, in order 0..5.
static const uint8_t MODE_LEDS[] = {
  PIN_PA7, PIN_PA6, PIN_PA5, PIN_PA4, PIN_PA1, PIN_PB0
};
#define MODE_LEDS_LEN (sizeof(MODE_LEDS) / sizeof(MODE_LEDS[0]))

// EEPROM slot of the last selected mode: written on every mode change,
// restored in setup(). The EESAVE fuse is OFF (platformio.ini), so every
// chip erase - including a firmware re-flash upload - wipes the EEPROM
// back to all-1s; the restore below then reads an invalid byte and falls
// back to mode 0 (no trust in the fresh-chip content is needed).
#define MODE_EEPROM_ADDR 0

// Boot settle time (ms): the TSOP38428 has a power-up transient (output
// LOW / jitter while AGC settles, see the detector blip mystery), and
// rxEnable() also seeds a synthetic last-edge stamp. DETECTOR therefore
// starts counting signals only after DETECTOR_SETTLE_MS from boot.
#define DETECTOR_SETTLE_MS 1000UL

// Current mode (0..MODE_LEDS_LEN-1), changed by the PB3 button.
static uint8_t mode = 0;

// DETECTOR: has the first signal already come in this mode? Until then
// the detector leaves the LEDs alone (mode indication stays lit).
static bool detectorSeen = false;

// Morse: while the button is held (morseActive), the main loop keeps
// sending the MORSE code. RX is disabled for the TX period (ir_tx does
// not affect the receiver) and re-enabled by the release callback.
static volatile bool morseActive = false;

// Morse TX indication: while the button is held (continuous TX), LEDs at
// indices 1..4 are lit; on release only these are turned off.
static void showMorseTxIndication(bool active) {
  digitalWrite(MODE_LEDS[1], active ? HIGH : LOW);
  digitalWrite(MODE_LEDS[2], active ? HIGH : LOW);
  digitalWrite(MODE_LEDS[3], active ? HIGH : LOW);
  digitalWrite(MODE_LEDS[4], active ? HIGH : LOW);
}

static void doMorseModeAction(bool pressed) {
  if (pressed) {
    irRxDisable();  // continuous TX starts -> disable RX
    morseActive = true;
    showMorseTxIndication(true);
  } else {
    morseActive = false;
    showMorseTxIndication(false);
    irRxEnable();   // continuous TX ends -> re-enable RX
  }
}

// Number of frames in a one-shot action burst (sent by doBurstAction).
// The LIGHT code receiver counts on it too: after the action it waits a
// safe pause so remaining burst frames are not caught (see
// doLightRxAction).
#define BURST_TX_COUNT 3

// Upper bound of one frame duration (preamble + code + final gap):
// ~28.4 ms, derived from the nominal protocol lengths (bits always
// counted as PULSE_L).
static const uint32_t BURST_FRAME_US =
  (PREAMBLE_LEN / 2UL) * (PULSE_L + GAP_SECTION) + CODE_BITS * (PULSE_L + GAP_BIT) + GAP_END;

// Sends the selected code three times in a row - one-shot action of a
// mode (LIGHT, TIMER). The app disables RX before TX (ir_tx does not
// affect the receiver) and re-enables it once all frames are sent.
static void doBurstAction(uint8_t code) {
  irRxDisable();
  for (uint8_t i = 0; i < BURST_TX_COUNT; i++) {
    irTxSend(code);
  }
  irRxEnable();
}

// Shows number 1-6 on the mode LEDs (MODE_LEDS): number n lights the
// first n LEDs (indices 0..n-1) and turns off the rest. n = 0 turns
// everything off.
static void showNumber(uint8_t n) {
  for (uint8_t i = 0; i < MODE_LEDS_LEN; i++) {
    digitalWrite(MODE_LEDS[i], i < n ? HIGH : LOW);
  }
}

// Random timer: for a random 3-9 s period, generates a random number
// 1-6 at fixed intervals and immediately shows each number on the mode
// LEDs (number n = first n LEDs lit). Blocking run - the whole timer
// finishes before it returns; RX/button muting (see doDiceAction) is
// the caller's job, not this function's.
static void runRandomTimer() {
  randomSeed(micros());                      // entropy from start time
  unsigned long endMs = millis() + random(3000, 9001);  // 3000..9000 ms

  uint8_t shown = 0;                         // number currently shown
  while (millis() < endMs) {
    uint8_t n = random(1, 7);                // random number 1-6
    if (n != shown) {
      showNumber(n);
      shown = n;
    }
    delay(100);                              // generation interval
  }
}

// Dice action: starts the random generator; RX and all buttons are off
// for the whole action and everything is restored at the end (see
// showNumber and runRandomTimer). When called from DICE mode on button
// press (transmit = true), the DICE code is sent 3x first as a one-shot
// action; on DICE code reception (transmit = false) nothing is sent.
static void doDiceAction(bool transmit) {
  buttonDisable();
  irRxDisable();
  if (transmit) {
    for (uint8_t i = 0; i < 3; i++) {
      irTxSend(CMD_DICE);
    }
  }
  runRandomTimer();
  irRxEnable();
  buttonEnable();
}

// Receiving the MORSE code from the peer: while the peer is transmitting
// (silence between frames is at most ~GAP_END), all 6 LEDs stay lit. When
// TX ends, all LEDs are turned off (the mode indication is not restored
// itself - it returns with the next mode change or action).
//
// Both buttons are disabled for the whole indication; presses that occur
// right now are dropped (see buttonEnable). TX is also disabled - the
// only transmitter is the main loop, which this callback blocks (and
// morseActive cannot occur, because MORSE mode always disables RX for
// its own TX). RX stays on: the silence on the TSOP input reveals when
// the peer's TX ended.
static void doMorseRxAction() {
  buttonDisable();                         // buttons off during the indication
  showNumber(MODE_LEDS_LEN);               // all 6 LEDs lit
  while (!irRxQuiet(GAP_END + 1500)) {     // inter-frame pause ~5.4 ms, threshold with margin
    delay(2);
  }
  showNumber(0);
  buttonEnable();
}

// Receiving the LIGHT code from the peer: if not all 6 LEDs are lit,
// light them all; if they are, turn them all off. The mode LED state is
// not preserved - LEDs go dark until the next mode change or action.
// Then wait a safe pause so remaining burst frames (see BURST_TX_COUNT)
// do not trigger the action again, and only then restore RX and
// buttons.
//
// RX is disabled for the whole action (peer frames are dropped), same as
// buttons (see buttonDisable); outside this time all inputs stay
// normally active in LIGHT mode. TX needs no guarding: the only
// transmitter is the main loop, which this blocking callback stops
// (morseActive cannot occur - LIGHT mode does not cause continuous TX,
// and RX is disabled during MORSE reception).
static void doLightRxAction() {
  buttonDisable();                          // buttons off during the action
  irRxDisable();                            // RX off, drop further frames

  bool allLit = true;                       // actual state read from pins
  for (uint8_t i = 0; i < MODE_LEDS_LEN && allLit; i++) {
    allLit = digitalRead(MODE_LEDS[i]) == HIGH;
  }
  showNumber(allLit ? 0 : MODE_LEDS_LEN);   // all lit -> off, otherwise all on

  unsigned long endUs = micros() + (uint32_t)BURST_TX_COUNT * BURST_FRAME_US;
  while ((int32_t)(endUs - micros()) > 0) {
    delay(2);                               // waiting for further burst frames
  }

  irRxEnable();                             // restore RX and buttons
  buttonEnable();
}

// Receiving the TIMER code (TIMER mode): starts a LED countdown. During
// the whole action RX and both buttons are disabled (same as in
// doDiceAction) and nothing is sent. All 6 LEDs light at once; every
// 5 s one LED goes dark (6, 5, 4, ... counting the ones still lit).
// After the last LED goes off, all LEDs blink for 5 s as the closing
// effect. Blocking run - the countdown finishes before it returns.
static void doTimerRxAction() {
  buttonDisable();
  irRxDisable();

  showNumber(MODE_LEDS_LEN);                // all 6 LEDs lit
  for (uint8_t i = MODE_LEDS_LEN; i > 0; i--) {
    delay(5000UL);                          // one LED per 5 s
    digitalWrite(MODE_LEDS[i - 1], LOW);    // turn this one off
  }

  for (uint8_t i = 0; i < 25; i++) {        // closing flash: 25 x 200 ms = 5 s
    showNumber((i % 2) ? 0 : MODE_LEDS_LEN); // all LEDs blink together
    delay(200);
  }
  showNumber(0);                             // dark until the next action/mode change

  irRxEnable();
  buttonEnable();
}

// DETECTOR mode: indication of IR signal presence on the TSOP. The TSOP
// output is LOW while it receives the carrier, HIGH when idle. Short
// bursts would just flicker when reading the level each loop() pass, so
// all LEDs are lit while something is on the input (no silence of
// GAP_END yet since the last edge), and they go dark only after silence
// lasting GAP_END. The state is shown only from the first detected
// signal in the mode - until then the mode indication stays lit; LEDs
// light up again with the next signal. TX and the action button are
// disabled in this mode (no action, see onActionButton); RX keeps
// running and decoded codes are ignored there (see onCodeReceived).
static void doDetectorIndication() {
  if (!irRxQuiet(GAP_END)) {
    detectorSeen = true;
    showNumber(MODE_LEDS_LEN);
  } else if (detectorSeen) {
    detectorSeen = false;                  // first (or next) signal ended
    showNumber(0);
  }
}

// Action for a received code. Evaluated only in the mode the code
// belongs to (DICE = 0, MORSE = 1, LIGHT = 2, TIMER = 4, mode order
// matches onActionButton); in other modes the received code is ignored.
// The DICE code starts the same action as DICE mode on button press,
// except nothing is sent; the MORSE code lights all LEDs while the peer
// transmits; the LIGHT code toggles all LEDs based on the current state
// (see doLightRxAction); the TIMER code starts the LED countdown (see
// doTimerRxAction).
static void onCodeReceived(uint8_t code) {
  switch (code) {
    case CMD_DICE:
      if (mode == 0) doDiceAction(false);   // mode 0 = DICE
      break;
    case CMD_MORSE:
      if (mode == 1) doMorseRxAction();     // mode 1 = MORSE
      break;
    case CMD_LIGHT:
      if (mode == 2) doLightRxAction();     // mode 2 = LIGHT
      break;
    case CMD_TIMER:
      if (mode == 4) doTimerRxAction();     // mode 4 = TIMER (moved from 5)
      break;
  }
}

// Mode switching happens only on button release (callback with
// pressed == false). The callback fires on both edges, but the settled
// "pressed" state is ignored: bounces during a press do create several
// settled pressed states, yet only the settled release triggers the
// switch (contact opening is typically short, so a single press usually
// has just one). After MODE_LEDS_LEN-1 the mode wraps to 0 - the first
// LED lights, when the last one was lit. Only the current mode LED is
// lit, all the others stay dark. Switching need not care about ongoing
// continuous TX: while the action button (morse) is held, the buttons
// module drops all presses of the other buttons.
static void onModeButton(bool pressed) {
  if (pressed) return;

  uint8_t prev           = mode;
  mode                   = (mode + 1) % MODE_LEDS_LEN;
  detectorSeen           = false;            // DETECTOR: waiting for first signal
  showNumber(0);
  digitalWrite(MODE_LEDS[mode], HIGH);

  // Persist the last selected mode. EEPROM.put rewrites only bytes that
  // differ (update semantics), and a blocking ~ms write is fine here -
  // callbacks run in the main loop (see buttons.cpp), same as the other
  // blocking actions.
  EEPROM.put(MODE_EEPROM_ADDR, mode);
}

// Action button (PB1): picks the action by the current mode. The
// callback fires on every state change (press and release); one-shot
// actions run on press, continuous ones (morse) set their flag until
// release. Modes: 0 = DICE (burst + random generator, inputs unhandled
// for the whole duration), 1 = MORSE, 2 = LIGHT, 3 = DETECTOR (action
// button and TX disabled, handled in loop), 4 = TIMER, 5 unoccupied
// (SHOOTER game does not fit in flash yet - no action).
static void onActionButton(bool pressed) {
  switch (mode) {
    case 0:
      if (pressed) doDiceAction(true);        // 3x DICE code + random generator
      break;
    case 1:
      doMorseModeAction(pressed);             // TX while held
      break;
    case 2:
      if (pressed) doBurstAction(CMD_LIGHT);  // 3x LIGHT code
      break;
    case 3:                                   // DETECTOR: no action,
      break;
    case 4:
      if (pressed) doBurstAction(CMD_TIMER);  // 3x TIMER code
      break;
    case 5:                                   // unoccupied slot: no action
      break;
  }
}

void setup() {
  irTxInit();
  irRxInit();

  for (uint8_t m = 0; m < MODE_LEDS_LEN; m++) {
    pinMode(MODE_LEDS[m], OUTPUT);
    digitalWrite(MODE_LEDS[m], LOW);
  }
  // Restore the last selected mode from EEPROM (fresh / out-of-range /
  // corrupt slot -> mode 0). The current mode LED lights immediately,
  // the next press moves to the following mode and re-saves the value.
  uint8_t saved = 0;
  EEPROM.get(MODE_EEPROM_ADDR, saved);
  if (saved < MODE_LEDS_LEN) mode = saved;
  digitalWrite(MODE_LEDS[mode], HIGH);

  buttonInit(PIN_PB3, onModeButton);
  buttonInit(PIN_PB1, onActionButton);
}

void loop() {
  if (morseActive) irTxSend(CMD_MORSE);    // while the action button is held
  if (mode == 3 && millis() > DETECTOR_SETTLE_MS) doDetectorIndication();

  uint8_t code;
  if (irRxGetCommand(&code)) onCodeReceived(code);
  buttonPoll();
}
