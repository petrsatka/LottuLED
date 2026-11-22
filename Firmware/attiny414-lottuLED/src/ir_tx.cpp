#include <Arduino.h>
#include "ir_protocol.h"
#include "ir_tx.h"

// Vysilac IR pulzovych sekvenci, carrier 38.2 kHz na PA3 (IR LED).
//
// transmitPulses() dostane na vstupu pole delek pulzu v us, vzdy stridave:
// HIGH = delka burstu carrieru, LOW = delka ticho. Pocet prvku musi byt
// sudy (HIGH, LOW, HIGH, LOW, ...). Sekvenci odvysila jednou; kdyz pole
// konci tichem, pri opakovani se navazuje stejnym intervalem.

#define IR_EMIT_PIN  PIN_PA3   // IR LED (konstanta z Pins_Arduino.h)

// TCA0.SPLIT clock = F_CPU(10 MHz) / CLKSEL_DIV2 = 5 MHz.
// Jedna 38.2 kHz perioda = 5 MHz x 26.25 us = 131.25 ticku -> HPER=130.
#define IR_TCA_HPER    130    // 131 ticku @ 5 MHz = 26.2 us = 38.2 kHz
#define IR_TCA_HCMP0   65     // ~50% strida

// Carrier bezi od initu trvale. Zapnuty/vypnuty se ridi stridou HCMP0:
// IR_TCA_HCMP0 (~50 %) = HIGH, 0 = LED zhasnuta. Zapis do HCMP0 je
// bufferovany a provede se na zacatku dalsi carrier periody (nejpozde
// ~26 us), takze delky burstu jsou kvantovane na cele periody carrieru.
// Pad je vzdy rizen porovnavacem, nemuze se zamrznout ve stavu HIGH a
// pri vypinani neni treba zadna cekaci smycka.
void irTxInit() {
  PORTA.DIRSET = digitalPinToBitMask(IR_EMIT_PIN); // PA3 jako vystup - bez
                                                   // DIR=1 se WO3 na pad
                                                   // nedostane
  TCA0.SPLIT.CTRLB = TCA_SPLIT_HCMP0EN_bm;    // WO3 = vystup HCMP0 (-> PA3)
  TCA0.SPLIT.HPER  = IR_TCA_HPER;
  TCA0.SPLIT.HCMP0 = 0;                       // strida 0 % = LED zhasnuta
  TCA0.SPLIT.CTRLA = TCA_SPLIT_CLKSEL_DIV2_gc | TCA_SPLIT_ENABLE_bm;
}

static void irCarrierOn() {
  TCA0.SPLIT.HCMP0 = IR_TCA_HCMP0;       // ~50 % strida - carrier jede
}

static void irCarrierOff() {
  TCA0.SPLIT.HCMP0 = 0;                  // strida 0 % - LED zhasne
}

// Snimek = preambule + akcni kod; staci tolik RAM prvku.
static uint16_t frame[FRAME_LEN];

// Slozi snimek: preambule + 4bitovy kod (MSB prvni) + koncova pauza.
static void buildFrame(uint8_t code) {
  uint8_t n = 0;
  for (uint8_t i = 0; i < PREAMBLE_LEN; i++) frame[n++] = PREAMBLE[i];
  for (uint8_t b = 0; b < CODE_BITS; b++) {
    uint8_t bit = (code >> (CODE_BITS - 1 - b)) & 1;
    frame[n++] = bit ? PULSE_L : PULSE_S;
    frame[n++] = (b == CODE_BITS - 1) ? GAP_END : GAP_BIT;
  }
}

// Odvysila pulzovou sekvenci: pole delek pulzu (us), stridave HIGH = burst
// carrieru a LOW = ticho, pocet prvku count musi byt sudy. Prijem tu nijak
// neovlivnuje - behem vysilani ho musi mit vypnuty volajici (irRxDisable).
static void transmitPulses(const uint16_t* pulses, uint8_t count) {
  for (uint8_t i = 0; i + 1 < count; i += 2) {
    irCarrierOn();
    delayMicroseconds(pulses[i]);         // HIGH = burst carrieru
    irCarrierOff();
    delayMicroseconds(pulses[i + 1]);     // LOW = ticho
  }
}

// Slozi snimek (preambule + akcni kod) a odvysila ho.
void irTxSend(uint8_t code) {
  buildFrame(code);
  transmitPulses(frame, FRAME_LEN);
}
