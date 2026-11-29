// Obecna obsluha tlacitek: interni pullup, preruseni na obe hrany a
// debouncing odhadem (bez casovace). Tlacitka jsou exkluzivni - dokud je
// nektere ve stavu stisknuto, na ostatni tlacitka se nereaguje vubec.
#ifndef BUTTONS_H
#define BUTTONS_H

#include <Arduino.h>

#ifndef BTN_DEBOUNCE_MS
#define BTN_DEBOUNCE_MS 65  // kratke stisky a zakmity kratsi se sliji dohromady
#endif

// Asymetrie ustaleni: uvolneni se musi udrzet dele nez stisk. Kontakty maji
// ve stisknutem stavu tendenci krace reagovat na uvolneni tlaku; kratsi
// otevreni kontaktnho mezery nesmi prohodit vydany stav na "pusteno", jinak
// by opetovny dosah daval druhy stisk (dvojita akce).
#ifndef BTN_DEBOUNCE_RELEASE_MS
#define BTN_DEBOUNCE_RELEASE_MS 100  // usateleni uvolneneho stavu
#endif

// Jedno tlacitko: callback se vola z hlavni smycky (pres buttonPoll()) po
// ustalenem novem stavu. true = stisknuto, false = pusteno.
typedef void (*buttonCallback_t)(bool pressed);

// Zalozi tlacitko na pinu (napr. PIN_PB3) a povoli preruseni na obe hrany.
void buttonInit(uint8_t arduinoPin, buttonCallback_t callback);

// Prubezne vyhodnoceni tlacitek - volej z hlavni smycky (loop()).
// Callbacky se vyvolavaji po zmene ustaleneho stavu, jen z hlavni smycky,
// takze v nich muze bezet delay() a dalsi dlouhe operace.
void buttonPoll();

// Globalni vypinac vsech tlacitek - pro akce, behem kterych se na
// tlacitka nema reagovat vubec. buttonDisable() okamzite zahodi
// nevyhodnocene hrany, dalsi hrany az do buttonEnable() se ignoruji a
// zadny callback se nespusti. buttonEnable() obnovi funkcnost a
// synchronizuje evidovany stav s aktualnimi urovnemi pinu (bez
// callbacku), takze cele interakce, ktere probehly mezi disable a
// enable, se ignoruji.
void buttonDisable();
void buttonEnable();

#endif // BUTTONS_H
