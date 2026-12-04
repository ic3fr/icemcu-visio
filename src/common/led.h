// ============================================================================
//  led.h  —  LED RVB de la carte (LED1)
//  Broches et polarite VERIFIEES sur la carte (test rouge/vert/bleu) :
//  IO4 = rouge, IO16 = vert, IO17 = bleu, allumee quand la broche est au niveau BAS.
// ============================================================================
#pragma once
#include <Arduino.h>

#define PIN_LED_R   4
#define PIN_LED_G  16
#define PIN_LED_B  17
#define LED_ACTIVE_LOW 1

void ledInit();
void ledSet(bool r, bool g, bool b);
void ledOff();
// Test : rouge, vert, bleu (1,5 s chacun), 3 cycles, puis eteinte. Bloquant ~14 s.
void ledBootTest();
