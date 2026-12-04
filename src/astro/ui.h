// ============================================================================
//  ui.h  —  Interface LVGL : 5 onglets (Meteo / Soleil / Lune / Planetes /
//           Espace), barre superieure, mode nuit tactile.
// ============================================================================
#pragma once
#include <Arduino.h>

void uiBuild(const char* locName);
void uiSetWifi(bool ok);  // rafraichit l'etat WiFi dans l'onglet Reglages

void uiUpdateWeather();   // gWeather
void uiUpdateSun();       // gSun + rayonnement (gWeather)
void uiUpdateMoon();      // gMoon
void uiUpdatePlanets();   // gPlanets[]
void uiUpdateSpace();     // gSpace
void uiUpdateObs();       // gNight, nuages de la nuit, etoiles filantes
void uiTick1s();          // compte a rebours pleine lune
void uiRefreshAll();

bool uiIsNight();
