// ============================================================================
//  astro.h  —  Ephemerides autonomes (algorithme de Paul Schlyter)
//  Soleil (lever/coucher, crepuscules, midi solaire), Lune (phase,
//  illumination, distance, prochaines phases) et planetes Mercure..Neptune,
//  calcules sur l'ESP32 SANS acces internet.
// ============================================================================
#pragma once
#include <Arduino.h>
#include <time.h>

enum Planet { P_MERCURY = 0, P_VENUS, P_MARS, P_JUPITER, P_SATURN,
              P_URANUS, P_NEPTUNE, PLANET_COUNT };

struct SkyBody {
  const char* name = nullptr;
  double ra = 0, dec = 0;        // coordonnees equatoriales (deg)
  double alt = 0, az = 0;        // altitude / azimut ACTUELS (deg)
  bool   aboveHorizon = false;
  bool   visibleNight = false;   // au-dessus de l'horizon ET ciel sombre
  double riseLocal = -1;         // heure locale decimale (-1 si aucun)
  double setLocal  = -1;
  time_t nextSetT  = 0;          // prochain coucher apres maintenant (UTC unix, 0 si aucun)
};

struct SunData {
  double alt = 0, az = 0, dec = 0;     // position actuelle (deg)
  double riseLocal = -1, setLocal = -1;
  double noonLocal = -1;               // midi solaire (culmination)
  double dayLenH   = -1;               // duree du jour (h)
  double maxAlt    = 0;                // hauteur a midi (deg)
  double civDawn = -1, civDusk = -1;   // soleil a -6 deg
  double nauDawn = -1, nauDusk = -1;   // soleil a -12 deg
  double astDawn = -1, astDusk = -1;   // soleil a -18 deg
  time_t nextDawnT = 0;                // prochaine aube civile (soleil remonte a -6)
};

struct MoonData {
  double illumination = 0;             // 0..1
  double ageDays = 0;                  // 0..29.53
  const char* phaseFR = nullptr;
  double alt = 0, az = 0;
  double distanceKm = 0;
  bool   aboveHorizon = false;
  double riseLocal = -1, setLocal = -1;
  time_t nextNew = 0, nextFirstQ = 0, nextFull = 0, nextLastQ = 0;  // UTC (unix)
};

// ---- la nuit en cours ou a venir (onglet Observations) ----------------------
struct PlanetNight {
  bool   observable = false;          // > 10 deg avec soleil < -6 deg
  double fromL = -1, toL = -1;        // plage d'observation (heure locale)
  double bestL = -1;                  // moment ou elle est la plus haute
  double bestAlt = 0, bestAz = 0;
};

struct NightData {
  bool   valid = false;
  bool   astroNight = true;           // false : pas de nuit astronomique -> seuil -12
  double darkStartL = -1, darkEndL = -1, darkHours = 0;
  double darkStartRel = 0, darkEndRel = 0;   // heures depuis 00:00 local aujourd'hui
  double moonFreeStartL = -1, moonFreeEndL = -1, moonFreeHours = 0;  // plus longue fenetre
  PlanetNight planet[PLANET_COUNT];
};

void astroInit(double latDeg, double lonDeg);
void astroSetTzOffset(double hours);   // decalage local - UTC (heures)

// Recalcule depuis la date/heure UTC.
// daily=false : positions seulement (rapide, chaque minute)
// daily=true  : + levers/couchers, crepuscules, prochaines phases (plus long)
void astroCompute(int year, int month, int day, double utHours, bool daily);

// Nuit en cours (avant midi) ou a venir (apres midi), balayee par pas de 10 min.
void astroComputeNight(int year, int month, int day, double utHours);

extern SunData   gSun;
extern MoonData  gMoon;
extern SkyBody   gPlanets[PLANET_COUNT];
extern NightData gNight;
