#ifndef IR_RX_H
#define IR_RX_H

#include <stdint.h>
#include <stdbool.h>

// Receiver of the IR pulse sequences, TSOP38438 on PA2 (details in
// ir_rx.cpp).
//
// Reception is not managed automatically by any module (the transmitter
// module ir_tx does not affect it during transmission at all) - turning
// the reception on/off is fully up to the caller (the application).
// During its own transmission the reception must be off: the caller calls
// irRxDisable() before transmitting and irRxEnable() only after the
// transmission ends (see the action handlers in main.cpp).

void irRxInit();                     // pin + interrupt + sync gap computation
bool irRxGetCommand(uint8_t* code);  // true = a complete frame arrived, *code = the received code
bool irRxQuiet(uint32_t us);         // true = TSOP input has been idle for at least `us` us
void irRxEnable();                   // enable reception (typically after continuous transmission)
void irRxDisable();                  // disable reception (even between frames of continuous transmission)

#endif  // IR_RX_H
