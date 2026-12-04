// ============================================================================
//  led.cpp  —  LED RVB de la carte
// ============================================================================
#include "led.h"

static void writePin(int pin, bool on){
  digitalWrite(pin, (on ^ (LED_ACTIVE_LOW != 0)) ? HIGH : LOW);
}

void ledInit(){
  pinMode(PIN_LED_R, OUTPUT);
  pinMode(PIN_LED_G, OUTPUT);
  pinMode(PIN_LED_B, OUTPUT);
  ledOff();
}

void ledSet(bool r, bool g, bool b){
  writePin(PIN_LED_R, r);
  writePin(PIN_LED_G, g);
  writePin(PIN_LED_B, b);
}

void ledOff(){ ledSet(false, false, false); }

void ledBootTest(){
  struct Step { const char* name; bool r, g, b; };
  static const Step STEPS[3] = {
    {"ROUGE (GPIO4)", true, false, false},
    {"VERT  (GPIO16)", false, true, false},
    {"BLEU  (GPIO17)", false, false, true},
  };
  for (int cycle = 1; cycle <= 3; cycle++){
    for (int i = 0; i < 3; i++){
      Serial.printf("[led] cycle %d : %s\n", cycle, STEPS[i].name);
      ledSet(STEPS[i].r, STEPS[i].g, STEPS[i].b);
      delay(1500);
    }
  }
  ledOff();
  Serial.println("[led] test termine, LED eteinte");
}
