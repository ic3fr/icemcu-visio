// ============================================================================
//  mic.h  —  Entree micro d'ANSPECTRE (son exterieur analyse en temps reel)
//
//  Deux micros possibles (choix dans les reglages) :
//    - INMP441 (numerique I2S, conseille) :
//        SCK -> GPIO22   WS -> GPIO21   SD -> GPIO34   L/R -> GND
//        VDD -> 3,3 V    GND -> GND
//    - analogique (MAX9814, MAX4466...) :
//        OUT -> GPIO35   VCC -> 3,3 V   GND -> GND
//  Broches libres d'apres docs/sys.txt (GPIO34/35 : entrees seules, ADC1).
//  16 000 echantillons par seconde ; les derniers sont gardes pour la FFT.
// ============================================================================
#pragma once
#include <Arduino.h>

static const int MIC_PIN_SCK = 22, MIC_PIN_WS = 21, MIC_PIN_SD = 34;   // INMP441
static const int MIC_PIN_ANALOG = 35;                                  // ADC1 canal 7

bool micBegin(bool analog);              // demarre la lecture (tache) ; false si le pilote refuse
uint32_t micRate();                      // echantillons par seconde
void micLatest(int16_t* out, int n);     // les n derniers echantillons (n <= 2048)
uint32_t micCount();                     // echantillons lus depuis le debut
void micSetGain(int g);                  // amplification numerique x1, x4, x16
float micLevelDb();                      // niveau efficace recent (dB pleine echelle)
bool micSilent();                        // aucun signal (micro absent ou mal branche ?)
