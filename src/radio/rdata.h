// ============================================================================
//  rdata.h  —  Donnees du firmware RADIO
//   - HF / soleil / VHF : hamqsl.com (N0NBH), XML de 1,6 Ko
//   - tropo : Open-Meteo (temperature, humidite, altitude a 925 et 850 hPa)
//             -> refractivite N et gradient dN/dh (N/km)
//   - avions : adsb.lol (ADS-B communautaire), distance et cap deja calcules
//   - radiosondes : SondeHub (positions + prediction d'atterrissage, en gzip)
//   - Soleil : NOAA SWPC (echelles R/S/G, Kp, rayons X, vent solaire, F10.7)
//              et images NASA SDO (256 px, decodees en 128 x 128)
//   - ISS : elements orbitaux (TLE, ARISS / CelesTrak) -> position et passages
//           calcules sur la carte (SGP4) ; SSTV et repeteur FM : rapports des
//           radioamateurs sur le statut AMSAT (status.amsat.org)
// ============================================================================
#pragma once
#include <Arduino.h>

struct HfData {
  bool  valid = false;
  int   sfi = -1, sunspots = -1, aIndex = -1, kIndex = -1, protons = -1;
  char  xray[8] = "--";
  float solarWind = -1, magField = -999, auroraLat = 0;
  int   aurora = -1;
  char  geomag[16] = "--", noise[12] = "--", updated[32] = "";
  // bandes : 0 = 80-40 m, 1 = 30-20 m, 2 = 17-15 m, 3 = 12-10 m
  // qualite : 2 bonne, 1 moyenne, 0 mauvaise, -1 inconnue
  int8_t bandDay[4] = {-1, -1, -1, -1}, bandNight[4] = {-1, -1, -1, -1};
  char  vhfAurora[24] = "--", esEurope[24] = "--", es6m[24] = "--", es4m[24] = "--";
  uint32_t lastUpdate = 0;
};

struct TropoData {
  bool  valid = false;
  float nSurf = 0, n925 = 0, n850 = 0;     // refractivite (unites N)
  float g1 = 0, g2 = 0;                    // gradient N/km : sol->925 hPa, 925->850 hPa
  float tSurf = 0, t925 = 0, t850 = 0;     // temperatures (C)
  float h925 = 0, h850 = 0, elev = 0;      // altitudes (m)
  float trend[13]; int nTrend = 0;         // g1 heure par heure
  int   hour0 = 0;                         // heure locale de trend[0]
  uint32_t lastUpdate = 0;
};

struct Plane {
  char  flight[9], reg[9], type[5];
  int   altFt;  bool ground;
  float gs, track, dist, dir;              // noeuds, deg, km, deg
};

struct AdsbData {
  bool  valid = false;
  int   n = 0, total = 0;
  Plane p[24];                             // les plus proches, tries par distance
  uint32_t lastUpdate = 0;
};

struct Sonde {
  char  serial[12], type[14];
  float freq, lat, lon, alt, vz, vh, heading;   // MHz, deg, m, m/s, m/s, deg
  float dist, dir;                              // km et cap depuis chez toi
  uint32_t ageS;                                // age de la derniere position (s)
  bool  hasLand;                                // prediction d'atterrissage SondeHub
  bool  landEstimated;                          // estimation simple (sans SondeHub)
  float landLat, landLon, landDist, landDir;
  uint32_t landTime;                            // UTC unix
};

struct SondeData {
  bool  valid = false;
  int   n = 0;
  Sonde s[10];                                  // les plus proches, triees par distance
  uint32_t lastUpdate = 0;
};

struct IssPass {
  uint32_t start, top, end;                     // UTC unix : debut, culmination, fin
  float maxEl, azStart, azEnd;                  // degres
  bool  sunlit;                                 // ISS eclairee au plus haut (visible a l'oeil la nuit)
};

struct IssData {
  bool  tleOk = false;
  char  l1[72] = "", l2[72] = "";               // elements orbitaux (TLE)
  uint32_t tleTime = 0;                         // telechargement (millis)
  int   nPass = 0;
  IssPass pass[4];                              // prochains passages au-dessus de 10 degres
  // rapports AMSAT : SSTV (48 h) et repeteur FM (6 h)
  bool  statusOk = false;
  int   sstvHeard = 0, sstvNot = 0, fmHeard = 0, fmNot = 0;
  uint32_t sstvLast = 0, fmLast = 0;            // UTC unix du dernier "Heard"
  uint32_t lastUpdate = 0;
};

// satellites radioamateurs (Celestrak, groupe amateur) : prochain passage de chacun


struct SolarData {
  bool  valid = false;
  int8_t r = -1, s = -1, g = -1;                // echelles NOAA actuelles (0..5)
  int8_t gToday = -1;                           // orage geomagnetique prevu aujourd'hui
  int   rMinor = -1, rMajor = -1, sProb = -1;   // probabilites du jour (%) : R1-R2, R3+, S1+
  float kp = -1, kpMax24 = -1;                  // Kp observe, maximum prevu sur 24 h
  char  xNow[8] = "--", xMax[8] = "--";         // classe X actuelle, plus forte eruption recente
  int   flC24 = 0, flM24 = 0, flX24 = 0, flC7 = 0, flM7 = 0, flX7 = 0;   // eruptions (24 h, 7 j)
  int   wind = -1;                              // vent solaire (km/s)
  int   bz = -999, bt = -1;                     // champ magnetique (nT)
  int   f107 = -1;                              // flux radio 10,7 cm
  uint32_t lastUpdate = 0;
};
extern SolarData gSolar;

// image du Soleil (SDO) : 128 x 128 pixels de luminosite (teintee a l'ecran) ;
// vue 0 taches, 1 couronne 193, 2 chromosphere 304
static const int SDO_PX = 128, SDO_VIEWS = 3;
extern uint8_t* gSdoImg;
extern int gSdoView;                            // vue affichee dans gSdoImg (-1 : aucune)
extern uint32_t gSdoTime;

extern HfData    gHf;
extern TropoData gTropo;
extern AdsbData  gAdsb;
extern SondeData gSondes;
extern IssData   gIss;

bool hfFetch();
bool tropoFetch(double lat, double lon);
bool adsbFetch(double lat, double lon, int rangeKm);
bool sondesFetch(double lat, double lon, int rangeKm);
bool solarFetch();                                     // indices NOAA (toutes les 15 min)
bool sdoAlloc();                                       // image : reservee quand l'onglet SOLEIL est affiche
void sdoFree();                                        // ... et rendue quand on le quitte
bool sdoFetch(int view);                               // image SDO dans gSdoImg
bool issTleFetch();                                    // elements orbitaux (toutes les 12 h)
bool issPassesCompute(double lat, double lon);         // prochains passages (apres le TLE)
bool issStatusFetch();                                 // rapports SSTV / FM (AMSAT)
// position actuelle de l'ISS vue depuis chez toi (calcul SGP4 local, ~1 ms)
struct IssNow { float lat, lon, altKm, az, el, distKm, rangeRate; bool sunlit; };
bool issNow(double lat, double lon, uint32_t unixNow, IssNow& out);

int         tropoLevel(float g);   // 0 sub-refraction, 1 normale, 2 super-refraction, 3 conduit
const char* tropoText(float g);
const char* bandText(int8_t q);    // BONNE / MOYENNE / MAUVAISE
const char* vhfText(const char* s);// traduit les etats hamqsl
