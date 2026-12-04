// ============================================================================
//  observe.cpp  —  Etoiles filantes : essaims actifs, prochain essaim
// ============================================================================
#include "observe.h"
#include <math.h>

// Dates usuelles du calendrier de l'IMO (elles varient de +/- 1 jour selon l'annee).
static const Shower SHOWERS[] = {
  {"Quadrantides",        12,28,  1,12,  1, 3, 110},
  {"Lyrides",              4,14,  4,30,  4,22,  18},
  {"Eta Aquarides",        4,19,  5,28,  5, 6,  50},
  {"Alpha Capricornides",  7, 3,  8,15,  7,30,   5},
  {"Delta Aquarides",      7,12,  8,23,  7,30,  25},
  {"Perseides",            7,17,  8,24,  8,12, 100},
  {"Draconides",          10, 6, 10,10, 10, 8,  10},
  {"Taurides Sud",         9,10, 11,20, 10,10,   5},
  {"Orionides",           10, 2, 11, 7, 10,21,  20},
  {"Taurides Nord",       10,20, 12,10, 11,12,   5},
  {"Leonides",            11, 6, 11,30, 11,17,  15},
  {"Geminides",           12, 4, 12,20, 12,14, 150},
  {"Ursides",             12,17, 12,26, 12,22,  10},
};
static const int N_SHOWERS = sizeof(SHOWERS) / sizeof(SHOWERS[0]);

static time_t localDate(int year, int month, int day){
  struct tm t = {};
  t.tm_year = year - 1900; t.tm_mon = month - 1; t.tm_mday = day;
  t.tm_hour = 0; t.tm_isdst = -1;
  return mktime(&t);
}

static long daysBetween(time_t a, time_t b){   // b - a, en jours (arrondi)
  return lround(difftime(b, a) / 86400.0);
}

// occurrence de l'essaim dont l'activite commence l'annee "y"
static void occurrence(const Shower& s, int y, time_t& start, time_t& end, time_t& peak){
  start = localDate(y, s.sm, s.sd);
  end   = localDate(y + (s.em < s.sm ? 1 : 0), s.em, s.ed);
  peak  = localDate(y + (s.pm < s.sm ? 1 : 0), s.pm, s.pd);
}

int observeActive(time_t now, ShowerInfo* out, int maxOut){
  struct tm l; localtime_r(&now, &l);
  time_t today = localDate(l.tm_year + 1900, l.tm_mon + 1, l.tm_mday);
  int n = 0;
  for (int i = 0; i < N_SHOWERS && n < maxOut; i++){
    for (int y = l.tm_year + 1900 - 1; y <= l.tm_year + 1900; y++){
      time_t st, en, pk;
      occurrence(SHOWERS[i], y, st, en, pk);
      if (today >= st && today <= en){
        out[n].s = &SHOWERS[i];
        out[n].peak = pk;
        out[n].daysToPeak = daysBetween(today, pk);
        out[n].daysToStart = 0;
        n++;
        break;
      }
    }
  }
  return n;
}

bool observeNext(time_t now, ShowerInfo& out){
  struct tm l; localtime_r(&now, &l);
  time_t today = localDate(l.tm_year + 1900, l.tm_mon + 1, l.tm_mday);
  long best = 100000;
  for (int i = 0; i < N_SHOWERS; i++){
    for (int y = l.tm_year + 1900; y <= l.tm_year + 1900 + 1; y++){
      time_t st, en, pk;
      occurrence(SHOWERS[i], y, st, en, pk);
      long ds = daysBetween(today, st);
      if (ds > 0 && ds < best){
        best = ds;
        out.s = &SHOWERS[i];
        out.peak = pk;
        out.daysToStart = ds;
        out.daysToPeak = daysBetween(today, pk);
      }
    }
  }
  return out.s != nullptr;
}

double observeMoonIllumAt(time_t t, time_t nextNewMoon){
  if (nextNewMoon == 0) return -1;
  const double SYN = 29.530589;
  double age = fmod(difftime(t, nextNewMoon) / 86400.0, SYN);
  if (age < 0) age += SYN;
  return (1.0 - cos(2.0 * M_PI * age / SYN)) / 2.0;
}
