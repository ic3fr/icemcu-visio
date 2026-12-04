// ============================================================================
//  weather.h  —  Meteo + rayonnement (Open-Meteo) et meteo spatiale (NOAA)
//  Les deux services sont gratuits et sans cle API.
// ============================================================================
#pragma once
#include <Arduino.h>

struct WeatherData {
  bool  valid = false;
  // actuel
  float tempC = 0, feelsC = 0, dewC = 0, pressure = 0;
  float windKmh = 0, gustKmh = 0, precip = 0, visKm = 0;
  int   humidity = 0, windDir = 0, cloud = 0, code = 0;
  bool  isDay = true;
  float uv = 0, swRad = 0, dirRad = 0, difRad = 0;   // W/m2
  // journee
  float tMax = 0, tMin = 0, uvMax = 0;
  float sunshineH = 0;      // ensoleillement (h)
  float radSumMJ = 0;       // energie solaire recue (MJ/m2)
  float precipSum = 0;      // cumul pluie (mm)
  int   precipProb = 0;     // probabilite max (%)
  // heure par heure (48 h) : index 0 = 00:00 local du jour de la requete
  int8_t  cloudH[48];      // nebulosite (%)
  float   tempH[48];       // temperature (C)
  uint8_t codeH[48];       // code WMO
  uint8_t windH[48];       // vent (km/h)
  bool    dayH[48];        // jour / nuit
  int   cloudN = 0;        // nombre d'heures recues
  int   fetchYday = -1;     // jour de l'annee (local) de la requete
  const char* descFR = "--";
  uint32_t lastUpdate = 0;  // millis()
};

struct SpaceData {
  bool  valid = false;
  int   R = -1, S = -1, G = -1;          // echelles NOAA actuelles (0..5)
  int   probR1 = -1, probR3 = -1;        // proba eruptions du jour (%)
  int   probS1 = -1;                     // proba tempete de radiations (%)
  int   gNext = -1;                      // tempete geomagnetique prevue
  float kp = -1;                         // indice Kp (dernier releve 3 h)
  char  kpTime[8] = "";                  // heure UTC du releve
  int   windSpeed = -1;                  // vent solaire (km/s)
  int   bt = -999, bz = -999;            // champ magnetique interplanetaire (nT)
  int   flux = -1;                       // flux radio 10.7 cm (sfu)
  uint32_t lastUpdate = 0;
};

extern WeatherData gWeather;
extern SpaceData   gSpace;

bool weatherFetch(double lat, double lon);   // ~2 s, bloquant
// Nebulosite moyenne (%) entre deux instants exprimes en heures depuis
// 00:00 local aujourd'hui (peut depasser 24). -1 si pas de donnees.
int  weatherCloudAvg(double relFrom, double relTo);
// Index horaire (dans les tableaux ...H[]) de l'heure locale en cours, -1 si inconnu.
int  weatherHourIndexNow();
bool spaceFetch();                           // ~3 s, bloquant
const char* noaaScaleFR(int scale);
