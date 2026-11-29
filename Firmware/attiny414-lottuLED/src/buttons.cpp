#include "buttons.h"
#include <util/atomic.h>

// Obsluha vice tlacitek pres preruseni od portu B. PORTA je na ATtiny414
// vyhrazen pro modul ir_rx (ma svuj ISR), takze zde resime jen PORTB; pro
// tlacitko na PORTA by se dodelal analogicky ISR PORTA_PORT_vect, ktery
// preskoci PIN_PA2 patrici prijimaci.
// Debouncing odhadem (bez casovace):
//  - kazda hrana na pinu ulozi cas do b->lastEdgeUs,
//  - ISR jen oznaci b->pending = true (cekame na ustaleni stavu),
//  - hlavni smycka prubezne vola buttonPoll(); kdyz je od posledni hrany
//    klid (BTN_DEBOUNCE_MS), vyhodnoti uroven pinu a pusti callback, pokud
//    se stav zmenil.
// Zakmity tim generuji dalsi a dalsi hrany, takze klid se restartuje az do
// ustaleni - netreba zadny timer ani prepinani ISC u PINCTRL.
// Callbacky se vypusti v hlavni smycke (pres buttonPoll()), takze v nich
// muze bezet delay() a dalsi dlouhe operace. Delku stisku zrcadli jen
// zmeny ustaleneho stavu - dlouhy stisk nespocita vicenasobne.
// Tlacitka jsou exkluzivni: dokud je nektere ve stavu stisknuto, nove
// stisky ostatnich tlacitek se ignoruji (viz buttonPoll()). Navic lze
// vsechna tlacitka globalne vypnout (buttonDisable, napr. behem akce, po
// jejiz dobu se nema na zadne tlacitko reagovat); pri zapnuti
// (buttonEnable) se stav synchronizuje s aktualnimi urovnemi pinu, takze
// cela mezifaze (stisky i pusteni) se ignoruje.

#define BTN_MAX 2   // maximalni pocet tlacitek (staticka alokace)

// Pullup + preruseni na obe hrany (stisk = padajici hrana).
#define BTN_PINCTRL (PORT_PULLUPEN_bm | PORT_ISC_BOTHEDGES_gc)

struct button_t {
  uint8_t           pinMask;      // bitmaska pinu v portu (PORT_INT_bm)
  buttonCallback_t  callback;
  volatile uint32_t lastEdgeUs;   // cas posledni hrany na pinu
  volatile bool     pending;      // hrana ceka na vyhodnoceni po ustaleni
  bool              level;        // posledni vydany stav (false = nestlacene)
};

static button_t btn[BTN_MAX];
static uint8_t  btnCount = 0;

// Globalni vypinac vsech tlacitek. Meni se jen z hlavni smycky (z
// callbacku i primo), ISR na nej nesaha, proto netreba volatile.
static bool buttonsEnabled = true;

// Zpracovani jedne hrany jednoho tlacitka (volano z portovem ISR).
static void buttonIsr(button_t* b) {
  b->lastEdgeUs = micros();
  b->pending    = true;
}

// Exkluzivita: je-li nejake jine tlacitko ve stavu stisknuto (posledni
// vydany stav), novy stisk tohoto tlacitka se ignoruje.
static bool anyOtherPressed(const button_t* self) {
  for (uint8_t i = 0; i < btnCount; i++) {
    if (&btn[i] != self && btn[i].level) return true;
  }
  return false;
}

void buttonPoll() {
  if (!buttonsEnabled) {
    // Globalne vypnuta tlacitka: hrany oznacene ISR (muze je stale
    // nastavovat) se zahazuji, nic se nevyhodnocuje a zadny callback se
    // nespousti.
    for (uint8_t i = 0; i < btnCount; i++) btn[i].pending = false;
    return;
  }
  for (uint8_t i = 0; i < btnCount; i++) {
    button_t* b = &btn[i];
    if (!b->pending) continue;
    uint32_t edgeUs, quietUs;
    ATOMIC_BLOCK(ATOMIC_RESTORESTATE) {
      // micros() cteme ve stejnem atomickem bloku jako lastEdgeUs: dosla-li
      // hrana mezi vzorkem casu a ctenim posledni hrany, byl by rozdil
      // podteknut (lastEdgeUs > vzorek casu), quietUs by napodobil obrovskou
      // vzdalenost a callback by ustrelil spatne predcasne (zmatene
      // chovani, dvojite akce pri zakmitech).
      edgeUs  = b->lastEdgeUs;
      quietUs = micros() - edgeUs;
    }
    if (quietUs < BTN_DEBOUNCE_MS * 1000ul) continue;  // jeste zakmit
    // Usetreni provedeme jen tehdy, jestlize behem vyhodnoceni nedorazila
    // zadna nova hrana (ISR oznacuje pending a posouva lastEdgeUs): jinak
    // by se callback ustrelil na klidu patricim uz nove situaci.
    bool settled = false;
    ATOMIC_BLOCK(ATOMIC_RESTORESTATE) {
      if (b->lastEdgeUs == edgeUs) {
        b->pending = false;
        settled = true;
      }
    }
    if (!settled) continue;
    // Tlacitka jsou aktivni v LOW (interni pullup): stisk = uroven LOW.
    bool pressed = !(VPORTB.IN & b->pinMask); // uroven klidoveho stavu
    if (pressed != b->level) {        // jen pri skutecne zmene stavu
      // Exkluzivita: dokud je jine tlacitko stisknuto, stisk se ignoruje -
      // level zustava false, takze i pripadne pozdejsi pusteni zustava bez
      // callbacku (zadna zmena stavu) a tlacitko se na celou interakci mlci.
      if (pressed && anyOtherPressed(b)) continue;
      b->level = pressed;
      // Callback: true = stisknuto (uroven LOW kvuli internimu pullupu),
      // false = pusteno. Uroven pinu sama (VPORTx.IN) by byla obracena.
      b->callback(pressed);           // kratka obsluha bez delay()
    }
  }
}

// Globalne vypne vsechna tlacitka: okamzite zahodi nevyhodnocene hrany,
// dalsi hrany (az do buttonEnable()) ve buttonPoll() pouze zahazuje.
void buttonDisable() {
  buttonsEnabled = false;
  for (uint8_t i = 0; i < btnCount; i++) btn[i].pending = false;
}

// Globalne zapne tlacitka zpet. Evidovany stav se synchronizuje s
// aktualnimi urovnemi pinu (bez callbacku), takze stisky i pusteni, ktere
// probehly behem vypnutych tlacitek, se ignoruji cele. Sync pod
// ATOMIC_BLOCK, aby ISR nemohl mezi ctenim urovne a mazanim pending
// vlozit hranu patrici uz k nove situaci.
void buttonEnable() {
  ATOMIC_BLOCK(ATOMIC_RESTORESTATE) {
    for (uint8_t i = 0; i < btnCount; i++) {
      button_t* b = &btn[i];
      b->pending = false;
      b->level   = !(VPORTB.IN & b->pinMask);  // tlacitka aktivni v LOW
    }
  }
  buttonsEnabled = true;
}

// Obsluha preruseni od portu B. Zpracuje vsechna tlacitka na portu B.
ISR(PORTB_PORT_vect) {
  uint8_t flags = PORTB.INTFLAGS;
  PORTB.INTFLAGS = flags;             // flag se maze zapisem 1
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

  // Vstup + pullup + preruseni na obe hrany. pinMode(INPUT_PULLUP)
  // nereimplementujeme obalkou: DIRCLR + PULLUPEN (soucast BTN_PINCTRL)
  // udelaji totez nad znamymi registry; uroven cteme z VPORTB.IN.
  PORTB.DIRCLR = b->pinMask;                // vstup (reset stav, explicitne)
  uint8_t bitpos = digitalPinToBitPosition(arduinoPin);
  PORT_t* port    = digitalPinToPortStruct(arduinoPin);
  if (port == NULL || bitpos == NOT_A_PIN) {  // neplatny pin - ignorovat
    btnCount--;
    return;
  }
  volatile uint8_t* pinctrl = getPINnCTRLregister(port, bitpos);
  *pinctrl = BTN_PINCTRL;                   // preruseni na obe hrany
  b->lastEdgeUs = micros();                 // od ted bereme hrany
}
