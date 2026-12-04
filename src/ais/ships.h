// ============================================================================
//  ships.h  —  Bateaux autour d'un point (AIS en direct, AISStream.io)
//
//  Flux WebSocket wss://stream.aisstream.io/v0/stream : on s'abonne a un
//  rectangle autour du point de reference ; chaque message (position, ou
//  donnees fixes : nom, type, destination, dimensions) met a jour la table.
//  Cle gratuite (compte sur aisstream.io), saisie dans ICE INSTALLER : elle est
//  gardee en NVS (namespace "ais", cle "key").
// ============================================================================
#pragma once
#include <Arduino.h>

static const int SHIP_MAX = 60;
static const int SHIP_TRAIL = 6;

// genre de navire (code AIS "Type", 0..99), pour l'icone et la couleur
enum ShipKind : uint8_t { SK_OTHER = 0, SK_CARGO, SK_TANKER, SK_PASSENGER, SK_FISHING, SK_SAIL,
                          SK_PLEASURE, SK_TUG, SK_MILITARY, SK_SAR, SK_HSC, SK_N };

struct Ship {
  uint32_t mmsi;
  char name[21], dest[21], cs[8];
  uint8_t type;                 // code AIS (0 = inconnu)
  uint8_t kind;                 // ShipKind
  uint8_t nav;                  // etat de navigation (0 en route, 1 au mouillage, 5 amarre...)
  float lat, lon;
  float sog, cog;               // vitesse (noeuds), route fond (deg, -1 inconnue)
  int16_t hdg;                  // cap (deg, -1 inconnu)
  uint16_t len;                 // longueur (m)
  float distKm;                 // distance au point de reference
  uint32_t seen;                // millis() du dernier message
  int8_t trailN;
  float tLat[SHIP_TRAIL], tLon[SHIP_TRAIL];
};

// table affichee (copie faite par shipsSnapshot, dans la boucle principale)
extern Ship gShips[SHIP_MAX];
extern int gShipN;

void shipsBegin(double lat, double lon, int radiusKm);   // demarre (tache reseau : shipsLoop)
void shipsLoop();                                         // tache reseau : flux WebSocket
void shipsSetRadius(int radiusKm);                        // nouveau rectangle (reabonnement)
void shipsSnapshot();                                     // boucle : copie la table, triee par distance
bool shipsHasKey();
const char* shipsStatus();                                // etat du flux (pour l'ecran)
uint32_t shipsMsgCount();                                 // messages recus
const char* shipKindName(uint8_t kind);
