#ifndef IR_TX_H
#define IR_TX_H

#include <stdint.h>

// Transmitter of the IR pulse sequences (details in ir_tx.cpp). The module
// does not affect the receiver (ir_rx) in any way; enabling/disabling it is
// fully up to the calling application via irRxEnable()/irRxDisable() -
// during transmission the caller must have it disabled so the device does
// not receive its own reflection (handled by the action handlers in
// main.cpp).

void irTxInit();               // starts the 38.2 kHz carrier on PA3, LED off
void irTxSend(uint8_t code);   // assembles the frame (preamble + code) and transmits it

#endif  // IR_TX_H
