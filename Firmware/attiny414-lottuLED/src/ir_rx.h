#ifndef IR_RX_H
#define IR_RX_H

#include <stdint.h>
#include <stdbool.h>

// Prijimac IR pulzovych sekvenci, TSOP38428 na PA2 (detaily v ir_rx.cpp).
//
// Prijem nijak automaticky neridi zadny modul (vysilaci modul ir_tx ho
// behem vysilani vubec neovlivnuje) - zapinani a vypinani prijmu je plne
// v rezii volajiciho (aplikace). Behem vlastniho vysilani musi byt prijem
// vypnuty: volajici vola irRxDisable() pred odvysilanim a irRxEnable()
// az po skonceni (viz obsluha akci v main.cpp).

void irRxInit();                     // pin + preruseni + vypocet sync pauzy
bool irRxGetCommand(uint8_t* code);  // true = prisel kompletni snimek, *code = prijaty kod
bool irRxQuiet(uint32_t us);         // true = na vstupu TSOP klid jiz aspon `us` us
void irRxEnable();                   // zapnout prijem (typicky po kontinualnim vysilani)
void irRxDisable();                  // vypnout prijem (i mezi snimky kontinualniho vysilani)

#endif  // IR_RX_H
