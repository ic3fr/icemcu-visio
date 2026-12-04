// ============================================================================
//  observe.h  —  Calendrier des essaims d'etoiles filantes (dates IMO usuelles)
// ============================================================================
#pragma once
#include <Arduino.h>
#include <time.h>

struct Shower {
  const char* name;
  uint8_t  sm, sd;     // debut d'activite (mois, jour)
  uint8_t  em, ed;     // fin d'activite
  uint8_t  pm, pd;     // pic
  uint16_t zhr;        // taux horaire zenithal au pic (meteores/h, ciel ideal)
};

struct ShowerInfo {
  const Shower* s = nullptr;
  time_t peak = 0;     // 00:00 local le jour du pic
  long   daysToPeak = 0;
  long   daysToStart = 0;
};

// Essaims actifs aujourd'hui (date locale). Renvoie le nombre trouve.
int  observeActive(time_t now, ShowerInfo* out, int maxOut);
// Prochain essaim qui n'est pas encore actif.
bool observeNext(time_t now, ShowerInfo& out);
// Illumination de la Lune (0..1) a un instant, d'apres la prochaine nouvelle lune.
double observeMoonIllumAt(time_t t, time_t nextNewMoon);
