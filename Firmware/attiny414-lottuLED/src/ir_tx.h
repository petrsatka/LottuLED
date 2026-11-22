#ifndef IR_TX_H
#define IR_TX_H

#include <stdint.h>

// Vysilac IR pulzovych sekvenci (detaily v ir_tx.cpp). Modul sam nijak
// neovlivnuje prijem (ir_rx); jeho zapnuti/vypnuti je plne v rezii volajici
// aplikace pres irRxEnable()/irRxDisable() - behem vysilani ho musi mit
// volajici vypnuty, at si zarizeni neprijme vlastni odraz (resi obsluha
// akci v main.cpp).

void irTxInit();               // nahodi carrier 38.2 kHz na PA3, LED zhasnuta
void irTxSend(uint8_t code);   // slozi snimek (preambule + kod) a odvysila ho

#endif  // IR_TX_H
