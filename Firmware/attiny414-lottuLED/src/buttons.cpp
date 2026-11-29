#include "buttons.h"
#include <util/atomic.h>

// Multi-button handling via the port B interrupt. PORTA is reserved for the
// ir_rx module on the ATtiny414 (it has its own ISR), so only PORTB is
// handled here; a button on PORTA would get an analogous
// PORTA_PORT_vect ISR that skips PIN_PA2 belonging to the receiver.
// Heuristic debouncing (no timer):
//  - each edge on the pin stores its time into b->lastEdgeUs,
//  - the ISR only sets b->pending = true (we wait for the state to settle),
//  - the main loop keeps calling buttonPoll(); when there is silence
//    (BTN_DEBOUNCE_MS) since the last edge, it evaluates the pin level and
//    fires the callback if the state changed.
// Bounces this way generate further and further edges, so the silence only
// restarts until the state settles - no timer and no ISC switching on
// PINCTRL is needed.
// Callbacks are dispatched in the main loop (via buttonPoll()), so delay()
// and other long operations may run inside them. The press length is
// mirrored only by settled state changes - a long press is not counted
// multiple times.
// Buttons are exclusive: while any button is in the pressed state, new
// presses of the other buttons are ignored (see buttonPoll()). All buttons
// can additionally be disabled globally (buttonDisable, e.g. during an
// action after which no button is to be processed); on re-enable
// (buttonEnable) the state is synchronized with the current pin levels, so
// the whole intermediate phase (presses and releases) is ignored.

#define BTN_MAX 2   // maximum button count (static allocation)

// Pullup + interrupt on both edges (press = falling edge).
#define BTN_PINCTRL (PORT_PULLUPEN_bm | PORT_ISC_BOTHEDGES_gc)

struct button_t {
  uint8_t           pinMask;      // pin bitmask within the port (PORT_INT_bm)
  buttonCallback_t  callback;
  volatile uint32_t lastEdgeUs;   // time of the last edge on the pin
  volatile bool     pending;      // an edge waiting for evaluation after settling
  bool              level;        // last reported state (false = not pressed)
};

static button_t btn[BTN_MAX];
static uint8_t  btnCount = 0;

// Global kill switch for all buttons. Changed only from the main loop
// (from callbacks and directly), the ISR does not touch it, hence no
// volatile needed.
static bool buttonsEnabled = true;

// Processing of one edge of one button (called from the port ISR).
static void buttonIsr(button_t* b) {
  b->lastEdgeUs = micros();
  b->pending    = true;
}

// Exclusivity: if another button is in the pressed state (last reported
// state), a new press of this button is ignored.
static bool anyOtherPressed(const button_t* self) {
  for (uint8_t i = 0; i < btnCount; i++) {
    if (&btn[i] != self && btn[i].level) return true;
  }
  return false;
}

void buttonPoll() {
  if (!buttonsEnabled) {
    // Globally disabled buttons: edges marked by the ISR (which may keep
    // setting them) are discarded, nothing is evaluated and no callback
    // fires.
    for (uint8_t i = 0; i < btnCount; i++) btn[i].pending = false;
    return;
  }
  for (uint8_t i = 0; i < btnCount; i++) {
    button_t* b = &btn[i];
    if (!b->pending) continue;
    uint32_t edgeUs, quietUs;
    ATOMIC_BLOCK(ATOMIC_RESTORESTATE) {
      // micros() is read in the same atomic block as lastEdgeUs: if an edge
      // arrived between the time sample and the last-edge read, the
      // difference would underflow (lastEdgeUs > the time sample) and
      // quietUs would pretend an enormous distance, so the callback would
      // fire wrongly early (erratic behaviour, double actions on bounces).
      edgeUs  = b->lastEdgeUs;
      quietUs = micros() - edgeUs;
    }
    if (quietUs < BTN_DEBOUNCE_MS * 1000ul) continue;  // still bouncing
    // The settle is committed only if no new edge arrived during the
    // evaluation (the ISR sets pending and advances lastEdgeUs): otherwise
    // the callback would fire on the quiet period belonging to an already
    // different situation.
    bool settled = false;
    ATOMIC_BLOCK(ATOMIC_RESTORESTATE) {
      if (b->lastEdgeUs == edgeUs) {
        b->pending = false;
        settled = true;
      }
    }
    if (!settled) continue;
    // Buttons are active in LOW (internal pullup): pressed = LOW level.
    bool pressed = !(VPORTB.IN & b->pinMask); // the settled state level
    if (pressed != b->level) {        // only on an actual state change
      // Exclusivity: while another button is pressed, a press is ignored -
      // level stays false, so even its later release produces no callback
      // (no state change) and the button stays mute for the whole
      // interaction.
      if (pressed && anyOtherPressed(b)) continue;
      b->level = pressed;
      // Callback: true = pressed (the level is LOW due to the internal
      // pullup), false = released. The raw pin level itself (VPORTx.IN)
      // would be inverted.
      b->callback(pressed);           // short handling without delay()
    }
  }
}

// Globally disables all buttons: discards unevaluated edges immediately,
// further edges (until buttonEnable()) are only discarded in buttonPoll().
void buttonDisable() {
  buttonsEnabled = false;
  for (uint8_t i = 0; i < btnCount; i++) btn[i].pending = false;
}

// Globally re-enables the buttons. The tracked state is synchronized with
// the current pin levels (without callbacks), so presses and releases that
// happened during the disabled phase are ignored entirely. Sync under
// ATOMIC_BLOCK so the ISR cannot insert an edge belonging already to the
// new situation between the level read and the pending clear.
void buttonEnable() {
  ATOMIC_BLOCK(ATOMIC_RESTORESTATE) {
    for (uint8_t i = 0; i < btnCount; i++) {
      button_t* b = &btn[i];
      b->pending = false;
      b->level   = !(VPORTB.IN & b->pinMask);  // buttons active in LOW
    }
  }
  buttonsEnabled = true;
}

// Interrupt handler for port B. Processes all buttons on port B.
ISR(PORTB_PORT_vect) {
  uint8_t flags = PORTB.INTFLAGS;
  PORTB.INTFLAGS = flags;             // the flag clears by writing 1
  for (uint8_t i = 0; i < btnCount; i++) {
    if (flags & btn[i].pinMask) {
      buttonIsr(&btn[i]);
    }
  }
}

void buttonInit(uint8_t arduinoPin, buttonCallback_t callback) {
  if (btnCount >= BTN_MAX || !callback) return;
  button_t* b = &btn[btnCount++];
  b->pinMask  = digitalPinToBitMask(arduinoPin);
  b->callback = callback;
  b->pending  = false;
  b->level    = false;

  // Input + pullup + interrupt on both edges. We do not reimplement
  // pinMode(INPUT_PULLUP) through the wrapper: DIRCLR + PULLUPEN (part of
  // BTN_PINCTRL) do the same over known registers; the level is read from
  // VPORTB.IN.
  PORTB.DIRCLR = b->pinMask;                // input (explicit state reset)
  uint8_t bitpos = digitalPinToBitPosition(arduinoPin);
  PORT_t* port    = digitalPinToPortStruct(arduinoPin);
  if (port == NULL || bitpos == NOT_A_PIN) {  // invalid pin - ignore
    btnCount--;
    return;
  }
  volatile uint8_t* pinctrl = getPINnCTRLregister(port, bitpos);
  *pinctrl = BTN_PINCTRL;                   // interrupt on both edges
  b->lastEdgeUs = micros();                 // edges are counted from now on
}
