// ============================================================================
//  lanscan.h  —  Appareils connectes au reseau local (WiFi de la carte)
//
//  Tout reste sur le reseau local, rien n'est envoye sur Internet :
//    - balayage ARP du sous-reseau (/24) : chaque appareil allume repond avec
//      son adresse materielle (MAC), meme s'il ignore le « ping » ;
//    - noms : mDNS / Bonjour (services annonces : AirPlay, Chromecast,
//      imprimantes, ordinateurs...) et NetBIOS (PC Windows, NAS) ;
//    - ports ouverts d'un appareil (a la demande) : web, SSH, imprimante,
//      camera, partage de fichiers...
//  Une tache sur le coeur 0 fait le travail ; l'affichage lit la liste sous
//  verrou (lanLock / lanUnlock).
// ============================================================================
#pragma once
#include <Arduino.h>

static const int LAN_MAX = 254;

enum : uint16_t {                       // services vus (mDNS) ou ports ouverts
  SV_WEB = 1, SV_SSH = 2, SV_SMB = 4, SV_PRINT = 8, SV_CAST = 16, SV_AIRPLAY = 32,
  SV_CAMERA = 64, SV_HOME = 128, SV_MQTT = 256, SV_APPLE = 512, SV_ESP = 1024, SV_PC = 2048
};

struct LanHost {
  uint32_t ip;                          // ordre reseau (comme IPAddress)
  uint8_t mac[6];
  char name[28];
  uint8_t nameSrc;                      // 0 aucun, 1 mDNS, 2 NetBIOS
  uint16_t svc;                         // SV_* (services annonces ou ports ouverts)
  bool portsDone;
  uint32_t firstSeen, lastSeen;         // millis()
};

void lanBegin();                        // lance la tache (WiFi deja connecte)
void lanRescan();                       // nouveau balayage des que possible
void lanProbePorts(uint32_t ip);        // ports ouverts de cet appareil
void lanSetOptions(bool autoScan, bool mdns, bool netbios);

bool lanLock(uint32_t waitMs = 0);
void lanUnlock();
int  lanCount();                        // appareils connus (sous verrou)
LanHost* lanList();                     // tries par adresse IP (sous verrou)
const char* lanStatus();
int  lanProgress();                     // 0..100 pendant un balayage, -1 sinon
uint32_t lanGateway();
uint32_t lanSelf();
uint32_t lanLastScan();                 // millis() de la fin du dernier balayage

const char* lanMaker(const uint8_t* mac);       // fabricant connu (petite liste) ou nullptr
bool lanPrivateMac(const uint8_t* mac);         // adresse « privee » (telephones recents)
const char* lanKind(const LanHost& h, uint32_t gw, uint32_t self);   // type d'appareil probable
