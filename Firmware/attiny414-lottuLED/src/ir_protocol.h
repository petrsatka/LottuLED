#ifndef IR_PROTOCOL_H
#define IR_PROTOCOL_H

#include <stdint.h>

// Spolecna definice protokolu pro vysilac (ir_tx) i prijimac (ir_rx).
// Delky symbolu dekoduje prijimac primo z techto jmenovatelu, takze
// zmena zde se automaticky promitne na obe strany.
//
// Snimek = identifikacni preambule + 4bitovy akcni kod.
//
// Poznamka: HIGH (burst) delsi nez ~600 us muze prebudit AGC TSOP
// prijimace; delsi HIGH je treba rozdelit na vic burstu s pauzou
// ~1.4 ms mezi nimi.

// Symboly (us):
//   kratky burst  =  300 us  -> bit 0 (~12 period carrieru)
//   dlouhy burst  =  600 us  -> bit 1 (~23 period, max. bezpecny pro AGC)
//   pauza mezi bity    = 1400 us (TSOP AGC zustava v klidu, min. ~840 us)
//   pauza po sekci     = 4400 us
//   pauza na konci     = 5400 us (rozdeluje jednotliva vysilani)
#define PULSE_S      300
#define PULSE_L      600
#define GAP_BIT      1400
#define GAP_SECTION  4400
#define GAP_END      5400

// Identifikacni preambule: 3x (dlouhy burst, dlouha pauza). Znamena
// "zacinam vysilat". Preambule zafinguje prijimac; je delsi a zvlastni
// oproti akcnimu kodu, aby se nedala zamena s datovymi bity.
#define PREAMBLE_LEN   6
static const uint16_t PREAMBLE[PREAMBLE_LEN] = {
  PULSE_L, GAP_SECTION,
  PULSE_L, GAP_SECTION,
  PULSE_L, GAP_SECTION,
};

// Akcni kody: 4 bity od MSB. Bit 0 = kratky burst, bit 1 = dlouhy burst,
// mezi bity vzdy pauza GAP_BIT, po poslednim bitu pauza GAP_END.
static const uint8_t CMD_DICE  = 0b1010;  // kod DICE
static const uint8_t CMD_MORSE = 0b0101;  // kod MORSE
static const uint8_t CMD_LIGHT = 0b1100;  // kod LIGHT
static const uint8_t CMD_TIMER = 0b0011;  // kod TIMER
static const uint8_t CODE_BITS = 4;

// Snimek = preambule + akcni kod; tolik prvku ma jedno pole delek pulzu.
#define FRAME_LEN   (PREAMBLE_LEN + 2 * CODE_BITS)

#endif  // IR_PROTOCOL_H
