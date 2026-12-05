// ============================================================================
//  touch.h  —  Tactile CST816D et ecran pour toutes les applications
//
//  touchReadRaw()      : lecture I2C du point (coordonnees natives, portrait)
//  touchReadLandscape(): meme point en paysage (rotation 1, comme les applis)
//  directInit()        : pour les applis qui dessinent sans LVGL (AVIONS,
//                        INFOSYS, FORMES) : retroeclairage PWM, ecran paysage,
//                        bus du tactile, theme x luminosite appliques
// ============================================================================
#pragma once
#include <Arduino.h>

class TFT_eSPI;

bool touchReadRaw(int& rx, int& ry);         // rx 0..239, ry 0..319
bool touchReadLandscape(int& x, int& y);     // x 0..319, y 0..239 (calibrage applique)

// calibrage (ecran de calibrage des parametres du lanceur), en coordonnees paysage
void touchCalApply(int& x, int& y);          // applique la correction memorisee
void touchCalSet(float ax, float bx, float ay, float by);   // x' = ax*x+bx, y' = ay*y+by (enregistre)
void touchCalGet(float& ax, float& bx, float& ay, float& by);

void directInit(TFT_eSPI& tft);
void directBacklight();                      // reapplique theme x luminosite (apres un reglage)
