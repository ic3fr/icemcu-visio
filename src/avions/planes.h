// ============================================================================
//  planes.h  —  Avions autour de chez soi (adsb.lol, ADS-B communautaire)
// ============================================================================
#pragma once
#include <Arduino.h>

static const int TRAIL_N = 8;           // positions precedentes gardees (traine)
static const int MAX_PLANES = 50;            // les 50 plus proches de la maison

// genre d'appareil (silhouette sur la carte), d'apres la categorie ADS-B envoyee
// par l'appareil (A1..A7, B1..B7) et, a defaut, son type (ex. EC35 = helicoptere)
enum CraftKind : uint8_t { K_JET = 0, K_LIGHT, K_HELI, K_GLIDER, K_BALLOON, K_DRONE, K_N };

struct Plane {
  char hex[8];        // identifiant OACI 24 bits
  char flight[10];    // indicatif (ex. AFR1234)
  char type[6];       // type (ex. A320)
  char reg[10];       // immatriculation
  float lat, lon;
  int altFt;          // altitude barometrique (pieds)
  bool ground;
  float gs;           // vitesse sol (noeuds)
  float track;        // cap (degres), -1 si inconnu
  float distKm;       // distance a la maison
  int16_t vrate;      // taux de montee (pieds/min, negatif = descente)
  char squawk[5];     // code transpondeur (7700 = urgence)
  uint8_t kind;       // CraftKind
  bool mil;           // militaire (base de donnees adsb.lol, ou type militaire connu)
  int8_t trailN;
  float tLat[TRAIL_N], tLon[TRAIL_N];   // positions precedentes, la plus recente en [0]
};

extern Plane gPlanes[MAX_PLANES];
extern int gPlaneN;
extern uint32_t gPlanesAt;              // millis() de la derniere mise a jour reussie

// avions dans un rayon (km) autour de (lat, lon) : lus dans une liste d'attente
// (appelable depuis une tache reseau) ; planesCommit() les affiche (boucle principale)
bool planesFetch(double lat, double lon, int radiusKm);
void planesCommit();
bool planesFetchHex(const char* hex, double lat, double lon);   // un seul avion (suivi)
double distKm(double lat1, double lon1, double lat2, double lon2);
