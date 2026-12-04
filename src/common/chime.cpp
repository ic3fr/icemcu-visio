// ============================================================================
//  chime.cpp
// ============================================================================
#include "chime.h"
#include <Preferences.h>
#include <driver/dac.h>

void chimePlay(){
  { Preferences p; p.begin("ui", true); bool on = p.getBool("chime", true); p.end(); if (!on) return; }
  // sinus sur 64 pas (son doux, sans les harmoniques d'un carre)
  static int8_t SIN[64];
  for (int i = 0; i < 64; i++) SIN[i] = (int8_t)(127 * sinf(2 * PI * i / 64));
  static const float NOTE[3] = { 1046.5f, 1318.5f, 1568.0f };      // do6, mi6, sol6
  static const uint32_t START[3] = { 0, 90000, 180000 };           // debuts (us) : notes qui se chevauchent
  const uint32_t LEN = 170000, TOTAL = 360000;                     // duree d'une note, du carillon
  dac_output_enable(DAC_CHANNEL_2);                                // GPIO26
  dac_output_voltage(DAC_CHANNEL_2, 128);
  uint32_t t0 = micros();
  for (;;){
    uint32_t t = micros() - t0;
    if (t >= TOTAL) break;
    float v = 0;
    for (int k = 0; k < 3; k++){
      if (t < START[k] || t >= START[k] + LEN) continue;
      uint32_t u = t - START[k];
      float env = u < 4000 ? u / 4000.0f : expf(-(float)(u - 4000) / 45000.0f);   // attaque 4 ms, decroissance douce
      uint32_t ph = (uint32_t)(NOTE[k] * u * 64.0f / 1e6f) & 63;
      v += SIN[ph] * env;
    }
    int out = 128 + (int)(v * 0.22f);                              // volume faible
    dac_output_voltage(DAC_CHANNEL_2, constrain(out, 0, 255));
  }
  dac_output_voltage(DAC_CHANNEL_2, 128);
  delayMicroseconds(500);
  dac_output_disable(DAC_CHANNEL_2);
}
