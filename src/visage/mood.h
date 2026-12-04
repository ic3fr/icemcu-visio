// ============================================================================
//  mood.h  —  Couleurs "RGB" du visage et teinte selon l'humeur
//  Arc-en-ciel sur le visage (selon la position), melange avec la couleur de
//  l'humeur : colere rouge, joie verte, surprise jaune-orange, tristesse bleue.
// ============================================================================
#pragma once
#include <math.h>

struct Mood { float r, g, b, amt; };     // couleur de l'humeur et force du melange (0 = arc-en-ciel)

// arc-en-ciel : h 0..1 (rouge -> jaune -> vert -> cyan -> bleu -> violet)
static inline void rainbow(float h, float& r, float& g, float& b){
  float k = h * 6.0f;
  r = fminf(fmaxf(fabsf(k - 3.0f) - 1.0f, 0.0f), 1.0f);
  g = fminf(fmaxf(2.0f - fabsf(k - 2.0f), 0.0f), 1.0f);
  b = fminf(fmaxf(2.0f - fabsf(k - 4.0f), 0.0f), 1.0f);
}
// teinte d'un point du modele (x, y en unites du modele) : diagonale de couleurs
static inline float rgbHue(float x, float y){
  float h = (y * 0.55f - x * 0.35f + 0.6f) * 0.68f;
  return fminf(fmaxf(h, 0.0f), 0.82f);
}
static inline void moodColor(float x, float y, const Mood& m, float& r, float& g, float& b){
  rainbow(rgbHue(x, y), r, g, b);
  r += (m.r - r) * m.amt; g += (m.g - g) * m.amt; b += (m.b - b) * m.amt;
}
