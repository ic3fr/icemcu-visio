// ============================================================================
//  satdb.h  —  Satellites radioamateurs : orbites (Celestrak) et passages
//
//  Une tache sur le coeur 0 telecharge le groupe « amateur » de Celestrak
//  (format TLE, lu ligne par ligne), garde les satellites en orbite basse,
//  puis calcule pour chacun le passage en cours ou le prochain (SGP4), avec
//  sa trajectoire dans le ciel. Les orbites sont relues toutes les 12 h ; un
//  passage fini est recalcule sans retelecharger.
//  L'affichage lit la liste sous verrou (satdbLock / satdbUnlock).
// ============================================================================
#pragma once
#include <Arduino.h>

static const int TRK_N = 16;                 // points de trajectoire par passage
static const uint32_t NO_PASS = 0xFFFFFFFF;  // pas de passage dans les 24 h

struct SatPt { int16_t az; int8_t el; };
struct Sat {
  char name[16];
  char l1[70], l2[70];
  uint32_t start, top, end;                  // heures Unix ; start = 0 : pas encore calcule
  float maxEl, azS, azE;
  uint8_t trkN;
  SatPt trk[TRK_N];
};
struct SatLive { float az, el, distKm, altKm, rate; };   // rate : km/s (positif : s'eloigne)

void satdbBegin(double lat, double lon);     // lance la tache (WiFi et heure deja demandes)
void satdbSetMinEl(float deg);               // hauteur minimale d'un passage (recalcule tout)

bool satdbLock(uint32_t waitMs = 0);
void satdbUnlock();
int  satdbCount();                           // satellites gardes (sous verrou)
Sat* satdbList();                            // tries par debut de passage (sous verrou)
int  satdbTotal();                           // lus dans le fichier
int  satdbDone();                            // passages deja calcules
const char* satdbStatus();                   // texte d'etat (telechargement, calcul...)

bool satdbNow(const Sat& s, uint32_t t, SatLive& o);   // position actuelle (boucle d'affichage)
