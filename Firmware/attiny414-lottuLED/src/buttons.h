// General button handling: internal pullup, interrupt on both edges and
// heuristic debouncing (no timer). Buttons are exclusive - while any button
// is in the pressed state, the other buttons are ignored entirely.
#ifndef BUTTONS_H
#define BUTTONS_H

#include <Arduino.h>

#ifndef BTN_DEBOUNCE_MS
#define BTN_DEBOUNCE_MS 65  // short presses and bounces below this merge together
#endif

// One button: the callback is called from the main loop (via buttonPoll())
// after a new settled state. true = pressed, false = released.
typedef void (*buttonCallback_t)(bool pressed);

// Set up a button on a pin (e.g. PIN_PB3) and enable the both-edge interrupt.
void buttonInit(uint8_t arduinoPin, buttonCallback_t callback);

// Continuous button evaluation - call from the main loop (loop()).
// Callbacks are invoked after a settled state change, from the main loop,
// so delay() and other long operations may run inside them.
void buttonPoll();

// Global kill switch for all buttons - for actions during which buttons
// must not be processed at all. buttonDisable() discards all unevaluated
// edges immediately, further edges are ignored until buttonEnable() and no
// callback fires. buttonEnable() restores function and synchronizes the
// tracked state with the current pin levels (without callbacks), so whole
// interactions that happened between disable and enable are ignored.
void buttonDisable();
void buttonEnable();

#endif // BUTTONS_H
