#include <Arduino.h>
#include <util/atomic.h>
#include "ir_protocol.h"
#include "ir_rx.h"

// Prijimaci cast: TSOP38438 na PA2 (PIN_PA2).
//
// TSOP drzi vstup LOW, dokud prijima carrier; bez carrieru je vstup HIGH.
// Kazda uroven na PA2 je presne jeden prvek vysilaciho pole: sudy index
// (burst carrieru) pada na uroven LOW, lichy index (pauza) na urovni HIGH.
// Ticho pred prvni burstem do pole nepatri, slouzi jen jako synchronizace
// zacatku snimku:
//
//   pole:   ... | burst | pauza | burst | pauza | burst | ...
//   PA2:  HIGH   LOW     HIGH    LOW     HIGH    LOW     HIGH ...
//   prvek: (sync)  0       1       2       3       4    (dale)
//
// Preruseni je nastaveno na obe hrany; kazda hrana ukonci jednu uroven a
// tim jeden prvek. Obsluhy jsou proto rozdelene podle urovne PA2, ktera
// prave skonci ("low"/"high" = uroven na PA2, ne symbol protokolu):
//   skoncila pauza (PA2 HIGH -> LOW)  -> rxOnGapEnd(dur)
//   skoncil burst  (PA2 LOW -> HIGH)  -> rxOnBurstEnd(dur)
//
// Dekoder nezna zadna pevne zadana okna; index rxIndex rika, ktery prvek
// snimku prave prijima, a overuje jeho delku primo proti datum vysilace:
//   rxIndex < PREAMBLE_LEN       : shoda s PREAMBLE[rxIndex] (preambule)
//   lichy rxIndex (pauza)        : shoda s GAP_BIT (mezi bity kodu)
//   sudy rxIndex >= PREAMBLE_LEN : klasifikace PULSE_S = bit 0 / PULSE_L = bit 1
// vse v toleranci RX_TOL_PCT. Po prijeti CODE_BITS bitu ISR nastavi
// rxCodeReady; kod se vyzvedne z hlavni smycky pres irRxGetCommand(), takze
// v obsluze muze bezet delay() a dalsi dlouhe operace. Koncova pauza
// GAP_END na konci snimku se neoveruje - pokryva ji synchronizace pred
// dalsim snimkem (pro citelny protokol musi byt GAP_END delsi nez vsechny
// pauzy uvnitr snimku).

#define IR_RX_PIN   PIN_PA2   // vstup TSOP (konstanta z Pins_Arduino.h)
#define RX_TOL_PCT 30         // povolena odchylka delek (+/- % jmenovate delky)
// Pase s RX_TOL_PCT = 30: pasy PULSE_S (210..390) a PULSE_L (420..780) jsou
// disjunktni, hranice bitu je presne mezi nimi.

#define RX_IDLE FRAME_LEN // rxIndex == RX_IDLE: mimo snimek, cekame na novy
#define RX_FIRST 0        // rxIndex == RX_FIRST: dalsi hrana skonci prvnim burstem

// Jeden prvek snimku = jedna uroven na PA2. rxIndex ma stejny vyznam jako
// index vysilaciho pole a rika, ktery prvek prave prijimame.
static volatile uint8_t  rxIndex      = RX_IDLE;
static volatile uint8_t  rxBits       = 0;   // prijaty kod, posouvany MSB first
static volatile uint8_t  rxCode       = 0;
static volatile uint8_t  rxCodeReady  = 0;
static volatile uint8_t  rxMuted      = 1;   // 1 = preruseni od TSOP ignorujeme
static volatile uint32_t rxLastEdgeUs = 0;
static volatile uint16_t rxSyncGapUs  = 0;   // pauza potrebna pred zacatkem snimku

// Vnitrni ovladani prijmu: tx i rx je pouzivaji; zapnuti vzdy resetuje
// dekoder, vypnuti zahodi probihajici snimek (detaily u definic dole).
static void rxEnable();
static void rxDisable();

// Bitmaska PA2 v portu A (PORT_INT2_bm), pro ISR a cteni urovne z VPORTA.
// Pocitana z konstanty PIN_PA2, takze zmena pinu se tady projevi sama.
#define IR_RX_bm  digitalPinToBitMask(IR_RX_PIN)

// Z nejvetsi pauzy uvnitr snimku (pauzy z PREAMBLE a GAP_BIT mezi bity) a
// koncove pauzy GAP_END vypocita prahovou pauzu pro synchronizaci zacatku
// snimku (pul cesty mezi nimi). Volano z irRxInit().
static void rxComputeSyncGap() {
  uint16_t innerMax = GAP_BIT;               // pauza mezi bity kodu
  for (uint8_t i = 1; i < PREAMBLE_LEN; i += 2) {
    if (PREAMBLE[i] > innerMax) innerMax = PREAMBLE[i];
  }
  rxSyncGapUs = ((uint32_t)innerMax + GAP_END) / 2;
}

// Pravda, kdyz merena delka odpovida jmenovatelne delce v toleranci RX_TOL_PCT.
static bool rxWithinTol(uint32_t dur, uint16_t nominal) {
  uint32_t tol = ((uint32_t)nominal * RX_TOL_PCT) / 100;
  return dur + tol >= nominal && dur <= nominal + tol;
}

// Skoncila pauza (PA2 HIGH -> LOW; dur je delka te pauzy). Prvni pauza v
// tichu oznaci zacatek snimku, kazda dalsi pauza overi delku odpovidajiciho
// licheho prvku pole.
static void rxOnGapEnd(uint32_t dur) {
  if (rxIndex == RX_IDLE) {
    if (dur >= rxSyncGapUs) {                // dlouhe ticho -> zacatek snimku
      rxBits  = 0;
      rxIndex = RX_FIRST;                    // dalsi hrana overi prvni burst
    }
    return;
  }
  uint16_t expect = (rxIndex < PREAMBLE_LEN) ? PREAMBLE[rxIndex] : GAP_BIT;
  if (rxWithinTol(dur, expect)) {
    rxIndex++;
  } else {                                   // necekana delka -> zahodit
    rxIndex = RX_IDLE;
  }
}

// Skoncil burst (PA2 LOW -> HIGH; dur je delka burstu). Preambulove bursty
// overi proti PREAMBLE, potud uz jsou to data bity: kratsi PULSE_S = 0,
// delsi PULSE_L = 1.
static void rxOnBurstEnd(uint32_t dur) {
  if (rxIndex == RX_IDLE) return;

  if (rxIndex < PREAMBLE_LEN) {              // jeste preambule
    if (rxWithinTol(dur, PREAMBLE[rxIndex])) {
      rxIndex++;
    } else {                                 // necekana delka -> zahodit
      rxIndex = RX_IDLE;
    }
    return;
  }

  bool isOne = rxWithinTol(dur, PULSE_L);
  if (!isOne && !rxWithinTol(dur, PULSE_S)) {
    rxIndex = RX_IDLE;                       // echo TSOP / ruseni, zahodit
    return;
  }
  rxBits = (rxBits << 1) | (isOne ? 1 : 0);
  if ((rxIndex - PREAMBLE_LEN) / 2 + 1 == CODE_BITS) {  // kod kompletni
    rxCode      = rxBits;
    rxCodeReady = 1;
    rxIndex     = RX_IDLE; // pauza za kodem se slouci s tichem pred dalsim snimkem
    return;
  }
  rxIndex++;                                 // dalsi prvek (pauza mezi bity)
}

// Zapnuti prijmu: reset dekoderu (rxIndex = RX_IDLE, rxLastEdgeUs = aktualni
// cas), takze se nezpracuje nic, co "prijelo" behem vypnuteho prijmu.
static void rxEnable() {
  ATOMIC_BLOCK(ATOMIC_RESTORESTATE) {
    rxLastEdgeUs = micros();
    rxIndex = RX_IDLE;         // po tichu od vlastniho vysilani cekame
    rxMuted = 0;               // na novou sync pauzu od dalsiho vysilace
  }
}

// Vypnuti prijmu: ISR od TSOP se vraci hned po uklizeni flagu, zadna hrana
// se nezpracovava. Probihajici snimek se zahodi - rxLastEdgeUs prestava
// odpovidat realnemu casu.
static void rxDisable() {
  ATOMIC_BLOCK(ATOMIC_RESTORESTATE) {
    rxMuted = 1;
    rxIndex = RX_IDLE;
  }
}

// Prijem behem vlastniho vysilani vzdy vypnuty (vola modul ir_tx, viz
// transmitPulses()). Vypnuti trva az do volani irRxEnable(), takze pri
// kontinualnim vysilani (morse) zustava prijem vypnuty i mezi snimky a
// modul neprijma vlastni snimky ani snimky protijednicky.
void irRxDisable() {
  rxDisable();
}

// Zapnuti prijmu az na vyzadu - po kontinualnim vysilani, jinak by modul
// neprijmal vlastni vysilani ani signal protijednicky.
void irRxEnable() {
  rxEnable();
}

// Klid na vstupu TSOP: uplynu jiz aspon `us` us od posledni hrany A line
// vstupu TSOP je v idle HIGH (cteno primo z VPORTA, analogie ledWrite -
// obalka digitalRead tak vypadava z image). Podminka urovne zaridi, ze
// (1) signal tahnouci vstup do LOW se nikdy nepocte jako klid a (2)
// cerstve zapnuty prijem nezflikne - rxEnable() si osadi synteticky bod
// "posledni hrany" (boot / konec vlastniho vysilani), podle ktereho by
// cisty vzduch prvni GAP_END us vypadal jako prave skonceny signal
// (DETECTOR po startu z EEPROM tim problikl vsemi LED a zhasl).
bool irRxQuiet(uint32_t us) {
  uint32_t edge;
  ATOMIC_BLOCK(ATOMIC_RESTORESTATE) { edge = rxLastEdgeUs; }
  return (VPORTA.IN & IR_RX_bm) != 0 && (uint32_t)(micros() - edge) >= us;
}

// Preruseni od TSOP (PA2, obe hrany). micros() v ISR muze pri prekryvci
// s pretekanim sveho casovace zkratit mereni o ~1 ms, tolerancemi dekoderu
// to pokryva.
ISR(PORTA_PORT_vect) {
  if (PORTA.INTFLAGS & IR_RX_bm) {
    PORTA.INTFLAGS = IR_RX_bm;               // flag se maze zapisem 1
    if (rxMuted) {                           // vlastni vysilani: hned ven,
      return;                                // nic se nemeri ani nede koduje
    }
    uint32_t now = micros();
    uint32_t dur = now - rxLastEdgeUs;         // delka urovni, ktera prave skonci
    rxLastEdgeUs = now;
    // VPORTA.IN cteme az PO hrane: vidime uroven, ktera hrana prave SPUSTILA,
    // ne tu, kterou ukoncila. PA2 je v klidu HIGH (TSOP bez carrieru), burst
    // ji stahne do LOW -> padajici hrana ukoncila pauzu (rxOnGapEnd) a
    // vystupajici hrana ukoncila burst (rxOnBurstEnd).
    bool falling = !(VPORTA.IN & IR_RX_bm);    // po hrane LOW = padajici hrana
    if (falling) {
      rxOnGapEnd(dur);                         // HIGH konci -> skoncila pauza
    } else {
      rxOnBurstEnd(dur);                       // LOW konci -> skoncil burst
    }
  }
}

void irRxInit() {
  PORTA.DIRCLR = IR_RX_bm;                  // input (nahrada pinMode, analogie
                                            // ir_tx PORTA registrum)
  // Preruseni na obe hrany; PIN2CTRL adresovano pres konstantu pinu.
  *(getPINnCTRLregister(digitalPinToPortStruct(IR_RX_PIN),
                        digitalPinToBitPosition(IR_RX_PIN))) =
    PORT_ISC_BOTHEDGES_gc;
  rxComputeSyncGap();  // synchronizacni pauza vypoctena z pole PREAMBLE
  irRxEnable();        // prijem od startu zapnuty
}

// Vyzvedne kod hotoveho snimku (z ISR veme jen priznak, at se v obsluze
// muze bezet delay()). Vraci true, kdyz od minula prisel kompletni snimek.
bool irRxGetCommand(uint8_t* code) {
  uint8_t c;
  uint8_t ready;
  ATOMIC_BLOCK(ATOMIC_RESTORESTATE) {
    c     = rxCode;
    ready = rxCodeReady;
    rxCodeReady = 0;
  }
  *code = c;
  return ready != 0;
}
