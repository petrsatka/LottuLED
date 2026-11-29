#include <Arduino.h>
#include <EEPROM.h>
#include "ir_protocol.h"
#include "ir_tx.h"
#include "ir_rx.h"
#include "buttons.h"
#include "rng.h"

// ATtiny414 - IR transmitter/receiver of pulse sequences.
//
// Hardware pins:
//   PA3 = IR TX LED (carries the 38.2 kHz carrier) - ir_tx module
//   PA2 = TSOP38438 input (receiver)               - ir_rx module
//   PB3 = button (active LOW, internal pullup)     - buttons module
//
// Protocol (shared description in ir_protocol.h): frame = identification
// preamble + 4-bit action code. The receiver decodes symbol lengths from
// the transmitter's nominal lengths, so any protocol change on the TX
// side automatically applies to the RX side too.

// Mode indicator LEDs, in order 0..5 - pad map:
//   0 = PA7, 1 = PA6, 2 = PA5, 3 = PA4, 4 = PA1, 5 = PB0
// (see ledWrite/ledRead).
#define MODE_LEDS_LEN 6

// EEPROM slot of the last selected mode: written on every mode change,
// restored in setup(). The EESAVE fuse is OFF (platformio.ini), so every
// chip erase - including a firmware re-flash upload - wipes the EEPROM
// back to all-1s; the restore below then reads an invalid byte and falls
// back to mode 0 (no trust in the fresh-chip content is needed).
#define MODE_EEPROM_ADDR 0

// Current mode (0..MODE_LEDS_LEN-1), changed by the PB3 button.
static uint8_t mode = 0;

static volatile uint32_t lastModeChangeUs = 0;  // micros() of the last mode change (DETECTOR settle gate)

// DETECTOR: has the first signal already come in this mode? Until then
// the detector leaves the LEDs alone (mode indication stays lit).
static bool detectorSeen = false;

// Morse: while the button is held (morseActive), the main loop keeps
// sending the MORSE code. RX is disabled for the TX period (ir_tx does
// not affect the receiver) and re-enabled by the release callback.
static volatile bool morseActive = false;

// Direct LED pad write: MODE_LEDS = PA7/PA6/PA5/PA4/PA1 (PORTA) + PB0.
// Reimplements the pieces of digitalWrite we actually use, so the
// generic core function (and its private call graph) becomes unrefer-
// enced and LTO drops it from the image.
static void ledWrite(uint8_t idx, bool on) {
  if (idx == 5) {                            // PB0
    if (on) PORTB.OUTSET = 1; else PORTB.OUTCLR = 1;
  } else {                                   // PA7..PA4, PA1
    uint8_t mask = (idx == 4) ? 0x02 : (uint8_t)(0x80 >> idx);
    if (on) PORTA.OUTSET = mask; else PORTA.OUTCLR = mask;
  }
}

// Morse TX indication: while the button is held (continuous TX), LEDs at
// indices 1..4 are lit; on release only these are turned off. The pad
// bits of PA1+PA4..PA7 are 0x72 in one register write.
static void showMorseTxIndication(bool active) {
  if (active) PORTA.OUTSET = 0x72; else PORTA.OUTCLR = 0x72;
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
#define BURST_TX_COUNT 3

// Step of the LIGHT receive animation: turning a single LED on (or off)
// takes one step; 6 steps x 100 ms ~= 600 ms for one direction (turning on
// and turning off each take an animation of this length).
#define ANIM_STEP_MS 100UL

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

// LED pad read (mirror of ledWrite): true = pad lit.
static bool ledRead(uint8_t idx) {
  return (idx == 5) ? (PORTB.IN & 1) != 0
                    : (VPORTA.IN & (idx == 4 ? 0x02 : (0x80 >> idx))) != 0;
}

// Shows number 1-6 on the mode LEDs (MODE_LEDS): number n lights the
// first n LEDs (indices 0..n-1) and turns off the rest. n = 0 turns
// everything off.
static void showNumber(uint8_t n) {
  for (uint8_t i = 0; i < MODE_LEDS_LEN; i++) {
    ledWrite(i, i < n);
  }
}

// Random timer: for a random period of ~3-9 s (3000..8865 ms), generates
// a random number 1-6 at fixed intervals and immediately shows each
// number on the mode LEDs (number n = first n LEDs lit). Blocking run - the whole timer
// finishes before it returns; RX/button muting (see doDiceAction) is
// the caller's job, not this function's.
static void runRandomTimer() {
  rnd_seed((uint16_t)micros());            // entropy from action start time
  unsigned long endMs = millis() + big();  // 3000..8865 ms (255 * 23 + 3000)

  uint8_t shown = 0;                       // number currently shown
  while (millis() < endMs) {
    uint8_t n = dice();                    // random number 1-6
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

// Receiving the LIGHT code from the peer: if not all 6 LEDs are lit, turn
// them on with an animation, one LED at a time (from the first to the
// last); if they are, turn them off the same way but in reverse order
// (from the last lit LED back to the first). The mode LED state is not
// preserved - LEDs go dark until the next mode change or action.
//
// RX stays disabled for the whole animation (~600 ms), so not only the
// remaining burst frames (see BURST_TX_COUNT) but any signal arriving
// during the whole animation is dropped; buttons are disabled the same
// way (see buttonDisable); outside this time all inputs stay normally
// active in LIGHT mode. TX needs no guarding: the only transmitter is the
// main loop, which this blocking callback stops (morseActive cannot
// occur - LIGHT mode does not cause continuous TX, and RX is disabled
// during MORSE reception).
static void doLightRxAction() {
  buttonDisable();                          // buttons off during the animation
  irRxDisable();                            // RX off, drop further frames

  bool allLit = true;                       // actual state read from pads
  for (uint8_t i = 0; i < MODE_LEDS_LEN && allLit; i++) {
    allLit = ledRead(i);
  }

  if (allLit) {                             // all lit -> off, reverse order
    for (int8_t n = MODE_LEDS_LEN - 1; n >= 0; n--) {
      showNumber((uint8_t)n);
      delay(ANIM_STEP_MS);                  // one LED per step, ~600 ms in total
    }
  } else {                                  // otherwise on, accumulating
    for (uint8_t n = 1; n <= MODE_LEDS_LEN; n++) {
      showNumber(n);
      delay(ANIM_STEP_MS);
    }
  }

  irRxEnable();                             // restore RX and buttons
  buttonEnable();
}

// Receiving the TIMER code (TIMER mode): starts a LED countdown. During
// the whole action RX and both buttons are disabled (same as in
// doDiceAction) and nothing is sent. All 6 LEDs light at once; every
// 5 s one LED goes dark (6, 5, 4, ... counting the ones still lit).
// During its 5 s phase the currently active (last-lit) LED blinks with a
// ~1 s period. After the last LED goes off, all LEDs blink for 5 s as the
// closing effect. Blocking run - the countdown finishes before it returns.
static void doTimerRxAction() {
  buttonDisable();
  irRxDisable();

  showNumber(MODE_LEDS_LEN);                // all 6 LEDs lit
  for (uint8_t i = MODE_LEDS_LEN; i > 0; i--) {
    // The inner loop covers the 5 s phase of this LED: the currently
    // active (last-lit) LED blinks with a ~1 s period (5 x 500 ms on +
    // 5 x 500 ms off), and the phase ends with the LED dark for good.
    for (uint8_t j = 0; j < 5; j++) {
      ledWrite(i - 1, true);                // blink phase on
      delay(500);
      ledWrite(i - 1, false);               // blink phase off
      delay(500);
    }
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

// SHOOTER game (mode 5, no IR): TARGET LED sits fixed, the AIM LED runs
// first->last->first. Press = shot at the overlap: hit -> all LEDs
// blink, fresh target, slightly faster aim; miss -> the aim LED blinks
// and the aim restarts from the beginning (same target, same speed).
// RX is off for the whole mode, back on when leaving; nothing TX here.
#define GAME_STEP_START 250UL              // aim step (ms) at game start
#define GAME_STEP_MIN    40UL              // fastest aim step
#define GAME_STEP_DEC     5UL              // step cut per hit (ms)

static volatile uint8_t gameTarget, gameAim; // LED indices 0..5; volatile:
                                             // read by the PWM ISR (below)
static int8_t   gameDir;                   // sweep direction (+1 / -1)
static uint8_t  gameStepMs;                // current step (ms), shrinks per hit
static uint32_t gameNextMs;                // millis() stamp of the next step
static bool     gameStarted = false;       // first action press spawns the game

// PWM on the internal timer: TCB0 fires every 200 us (periodic interrupt
// mode, CLK_PER 10 MHz, CCMP 1999 - started once in setup, gamePwmStart).
// A 20-phase counter slices each 4 ms period (5 000 Hz tick * 20 = 250 Hz
// flicker, same as the validated 1 ms scheme): the aim LED (crosshair)
// stays lit in every phase (full brightness), the target LED in phases
// 0-4 (1000 us of 4 ms = 25 % duty) - except while the aim sits on it:
// the overlap keeps the target fully lit for the whole step, so the
// passing crosshair is clearly visible.
#define GAME_PWM_PHASES 20   // phases per 4 ms period (200 us each)
#define GAME_PWM_LIT    5    // lit phases -> 5 * 200 us = 25 % duty
static volatile bool    gamePwmActive = false;  // ISR owns pads only while true
static volatile uint8_t gamePwmPhase  = GAME_PWM_PHASES -1;     // wraps to 0 (= lit) next tick

// PWM tick ISR (TCB0 @ 200 us): while the game runs, the ISR owns just the
// target + aim pads - the main loop does not write them while gamePwmActive
// is true. A short ISR/loop overlap (ISR re-lighting a pad the loop is
// darkening) lasts microseconds and is invisible; the blocking blinks and
// every spawn hand the pads back to the loop by clearing gamePwmActive
// first (see gameOnAction/gameSpawn).
ISR(TCB0_INT_vect) {
  TCB0.INTFLAGS = TCB_CAPT_bm;               // ack FIRST: an un-acked level IRQ
  if (!gamePwmActive) return;                // stays pending and re-fires at once
  if (++gamePwmPhase >= GAME_PWM_PHASES)     // 0..19 over the 4 ms period;
    gamePwmPhase = 0;                        // phases 0-4 = the lit 25 % slice
  ledWrite(gameTarget, gamePwmPhase < GAME_PWM_LIT || gameAim == gameTarget);
}

// TCB0 setup: periodic interrupt mode, count 0..1999 at CLK_PER (10 MHz)
// = the 200 us tick (20 of them = the 4 ms PWM period); enabled once in
// setup - the gate is gamePwmActive, so the timer drives nothing until the
// game actually runs. Register dance mirrors the core's own TCB millis
// init (CCMP -> INTCTRL -> CTRLB -> CTRLA).
static void gamePwmStart() {
  TCB0.CCMP    = 1999;
  TCB0.CTRLB   = 0;             // CNTMODE 0 = periodic interrupt (reset at CCMP)
  TCB0.INTCTRL = TCB_CAPT_bm;   // capture interrupt, low level
  TCB0.CTRLA   = TCB_ENABLE_bm; // CLK_PER/1 = 10 MHz; enable last (core pattern)
}

// Fresh round: random target that never sits at the aimer position, all
// LEDs cleared first so nothing survives from the previous round. Both
// paths (game entry, hit, miss) end here with the aim LED lit at pos 0.
static void gameSpawn(uint8_t target) {
  gameTarget = target;
  gameAim = 0;
  gameDir = +1;
  showNumber(0);
  ledWrite(gameTarget, true);
  ledWrite(gameAim, true);
  gameNextMs = millis() + gameStepMs;
  gamePwmPhase = GAME_PWM_PHASES - 1; // next tick wraps to phase 0 (lit)
  gamePwmActive = true;          // ISR takes the target + aim pads over
}

// Entering mode 5 arms the game: the mode LED lights (handled by the
// caller), the receiver stays muted and the first action press spawns
// a fresh game with the default speed.
static void gameEnter() {
  gameStarted = true;
  gameStepMs = GAME_STEP_START;
  rnd_seed((uint16_t)micros());   
  gameSpawn(six());
}

// Non-blocking sweep (loop() in mode 5): the aim advances one LED per
// step, bounces at both ends. The previous aim LED goes dark unless it
// holds the target - the target stays lit and the aim passing over it
// opens the hit window.
static void gamePoll() {
  if ((int32_t)(millis() - gameNextMs) < 0) return;
  uint8_t prevAim = gameAim;
  gameAim += gameDir;
  if (gameAim == MODE_LEDS_LEN - 1) gameDir = -1;
  else if (gameAim == 0) gameDir = +1;
  if (prevAim != gameTarget) ledWrite(prevAim, false);
  ledWrite(gameAim, true);
  gameNextMs = millis() + gameStepMs;
}

// Action button in mode 5. The first press spawns the fresh game; from
// then on: hit -> all LEDs blink, the step shrinks; miss -> the aim LED
// blinks (target keeps burning), the aim restarts from the beginning
// (same target, same speed). Blocking blinks are fine - callbacks run
// in the main loop (see buttons.cpp).
static void gameOnAction(bool pressed) {
  uint8_t i;
  if (!pressed) return;
  if (!gameStarted) {                      // first press: start the game
    gameEnter();
    return;
  }              // blink loops own the pads now
  
  if (gameAim == gameTarget) {             // hit: blink all
    gamePwmActive = false;     
    for (i = 0; i < 6; i++) {
      delay(150);
      showNumber(i & 1 ? 0 : MODE_LEDS_LEN);
    }
    if (gameStepMs > GAME_STEP_MIN) gameStepMs -= GAME_STEP_DEC;
    gameSpawn(six());
  } else {                                 // miss: blink the aim LED
    for (i = 0; i < 5; i++) {              // odd count: the last (even, i=4) write
      delay(120);                          // leaves the pad OFF - no sub-frame flash
      ledWrite(gameAim, i & 1);            // before the spawn's showNumber(0)
    }
    gameSpawn(gameTarget);                 // same target, aim restarts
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
// lit, all the others stay dark - except SHOOTER (mode 5), which keeps
// only its mode LED lit and the receiver muted; the game spawns on the
// first action press and leaving mode 5 re-enables the receiver.
// Switching need not care about ongoing continuous TX: while the action
// button (morse) is held, the buttons module drops all presses of the
// other buttons.
static void onModeButton(bool pressed) {
  if (pressed) return;
  mode                   = (mode + 1) % MODE_LEDS_LEN;
  detectorSeen           = false;            // DETECTOR: waiting for first signal
  gamePwmActive          = false;            // leaving SHOOTER: pads to the loop
  showNumber(0);
  ledWrite(mode, true);
  if (mode == 5) {
    irRxDisable();                         // SHOOTER: muted, waiting for the first shot
    gameStarted = false;
  } else {
    irRxEnable();
  }
  // The mode-change timestamp is stamped only AFTER enabling the reception:
  // the rxEnable() synthetic edge (rxLastEdgeUs) is then never newer, so a
  // passing DETECTOR settle gate (micros() - lastModeChangeUs > GAP_END)
  // guarantees that the same irRxQuiet(GAP_END) check inside
  // doDetectorIndication() passes too.
  lastModeChangeUs = micros();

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
// button and TX disabled, handled in loop), 4 = TIMER, 5 = SHOOTER game
// (RX off for the whole mode, no TX).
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
    case 5:
      gameOnAction(pressed);                  // SHOOTER: hit/miss evaluation
      break;
  }
}

void setup() {
  irTxInit();
  irRxInit();

  PORTA.DIRSET = 0xF2;                       // LED pads to output: PA7/6/5/4/1
  PORTB.DIRSET = 1;                          // PB0
  PORTA.OUTCLR = 0xF2;                       // all dark
  PORTB.OUTCLR = 1;
  gamePwmStart();                            // TCB0 1 ms tick (ISR gated by gamePwmActive)
  rnd_seed((uint16_t)micros());              // RNG state nonzero, never a fixed sequence
  // Restore the last selected mode from EEPROM (fresh / out-of-range /
  // corrupt slot -> mode 0). Mode 5 boots with its mode LED - the game
  // itself starts on the first action press; other modes light their
  // mode LED as usual.
  uint8_t saved = 0;
  EEPROM.get(MODE_EEPROM_ADDR, saved);
  if (saved < MODE_LEDS_LEN) mode = saved;
  if (mode == 5) irRxDisable();            // SHOOTER: muted, waiting
  ledWrite(mode, true);

  buttonInit(PIN_PB3, onModeButton);
  buttonInit(PIN_PB1, onActionButton);
}

void loop() {
  if (morseActive) irTxSend(CMD_MORSE);    // while the action button is held
  // DETECTOR settle: enabling the reception (rxEnable) stamps a synthetic
  // last edge, so the first evaluations see "not quiet" (the fake edge)
  // and would blip all LEDs; evaluate the detector only once that edge has
  // aged over GAP_END - the same condition irRxQuiet(GAP_END) inside
  // doDetectorIndication() checks. Unsigned subtraction is rollover-safe
  // at the micros() wrap.
  if (mode == 3 && (micros() - lastModeChangeUs) > GAP_END) doDetectorIndication();
  if (mode == 5 && gameStarted) gamePoll(); // SHOOTER: running aim LED (spawns on the first press)

  uint8_t code;
  if (irRxGetCommand(&code)) onCodeReceived(code);
  buttonPoll();
}
