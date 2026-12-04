// ============================================================================
//  iss.cpp  —  Orbite de l'ISS calculee sur la carte (SGP4, a partir du TLE) :
//  position actuelle vue depuis chez toi et prochains passages.
//  (fichier a part : la bibliotheque SGP4 definit une macro "pi")
// ============================================================================
#include <Arduino.h>
#include <time.h>
#include "rdata.h"
#include <Sgp4.h>

// un calculateur par tache (chacun ~1,2 Ko) ; la cle dit quelle orbite y est chargee
Sgp4 gNetSat; int gNetSatKey = 0;
Sgp4 gUiSat;  int gUiSatKey = 0;

static uint32_t jdToUnix(double jd){ return (uint32_t)((jd - 2440587.5) * 86400.0 + 0.5); }

static bool initSat(Sgp4& s, double lat, double lon){
  if (!gIss.tleOk) return false;
  char a[130], b[130];                        // la bibliotheque modifie ses chaines : copies
  strlcpy(a, gIss.l1, sizeof(a)); strlcpy(b, gIss.l2, sizeof(b));
  s.site(lat, lon, 50);
  return s.init("ISS", a, b);
}

bool issPassesCompute(double lat, double lon){
  Sgp4& sat = gNetSat;                         // calcul dans la tache reseau (partage avec les satellites)
  static char last[72] = "";
  if (!gIss.tleOk) return false;
  if (gNetSatKey != 1 || strcmp(last, gIss.l1)){ initSat(sat, lat, lon); strlcpy(last, gIss.l1, sizeof(last)); gNetSatKey = 1; }
  time_t now = time(nullptr);
  if (now < 1700000000) return false;
  IssPass tmp[4]; int n = 0;
  sat.initpredpoint((unsigned long)now, 0.0);
  passinfo pinfo;
  for (int k = 0; k < 8 && n < 4; k++){
    if (!sat.nextpass(&pinfo, 20, false, 10.0)) break;
    IssPass& p = tmp[n];
    p.start = jdToUnix(pinfo.jdstart); p.top = jdToUnix(pinfo.jdmax); p.end = jdToUnix(pinfo.jdstop);
    p.maxEl = pinfo.maxelevation; p.azStart = pinfo.azstart; p.azEnd = pinfo.azstop;
    p.sunlit = pinfo.vismax == lighted;
    if (p.end > (uint32_t)now) n++;
  }
  memcpy(gIss.pass, tmp, sizeof(tmp)); gIss.nPass = n;   // la tache reseau tient deja le verrou
  Serial.printf("[radio] ISS : %d passage(s) calcule(s)\n", n);
  return n > 0;
}

bool issNow(double lat, double lon, uint32_t t, IssNow& o){
  Sgp4& sat = gUiSat;                          // calcul dans la boucle d'affichage (partage)
  static char last[72] = "";
  if (!gIss.tleOk || t < 1700000000) return false;
  if (gUiSatKey != 1 || strcmp(last, gIss.l1)){ if (!initSat(sat, lat, lon)) return false; strlcpy(last, gIss.l1, sizeof(last)); gUiSatKey = 1; }
  sat.findsat((unsigned long)t + 1);
  float d1 = sat.satDist;
  sat.findsat((unsigned long)t);
  o.lat = sat.satLat; o.lon = sat.satLon; o.altKm = sat.satAlt; o.az = sat.satAz; o.el = sat.satEl;
  o.distKm = sat.satDist; o.rangeRate = d1 - sat.satDist;     // km/s (positif : s'eloigne)
  o.sunlit = sat.satVis != -2;                 // -2 : dans l'ombre de la Terre
  return true;
}
