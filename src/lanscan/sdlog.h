// ============================================================================
//  sdlog.h  —  Journal texte de SCAN LAN sur la carte microSD
//
//  Dossier /scanlan sur la SD. A chaque demarrage (si le journal est actif) on
//  fait un roulement sur 4 generations : scan1.txt est le plus recent, scan4.txt
//  le plus ancien ; le 5e lancement efface l'ancien scan4. La liste des
//  appareils et les analyses de securite s'ajoutent au fichier courant (scan1).
//  Rien ne sort sur Internet : le journal reste sur la carte.
// ============================================================================
#pragma once
#include <Arduino.h>

bool sdlogBegin(bool enabled);     // monte la SD + roulement ; renvoie true si prete
bool sdlogReady();                 // carte montee et journal ouvrable
bool sdlogActive();                // journal demande ET carte prete
void sdlogLine(const char* s);     // ajoute une ligne (horodatee si l'heure est connue)
void sdlogRaw(const char* s);      // ajoute du texte tel quel (pas d'horodatage)
const char* sdlogPath();           // chemin du fichier courant, ou ""
uint32_t sdlogSize();                // taille du fichier courant (octets)
