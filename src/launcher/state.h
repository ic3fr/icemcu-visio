// ============================================================================
//  state.h  —  Actions demandees par l'ecran ou la page web, executees
//              par la boucle principale du lanceur (une a la fois).
// ============================================================================
#pragma once
#include <Arduino.h>

enum ActType : uint8_t {
  ACT_NONE = 0,
  ACT_INSTALL,     // arg = nom du fichier sur la SD (installe puis lance : page web)
  ACT_INSTALL_ONLY,// arg = nom du fichier : installe sans lancer (ecran Parametres)
  ACT_LAUNCH,      // lancer l'application installee
  ACT_REFRESH,     // relire la carte SD / l'etat
  ACT_RESTART,     // redemarrer le lanceur (apres changement de WiFi)
  ACT_APP,         // arg = icone (apps.h) : installer si besoin, puis lancer
};

void actPost(ActType t, const String& arg = "");
bool actTake(ActType& t, String& arg);
