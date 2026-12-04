// ============================================================================
//  appconfig.h  —  Configuration partagee entre le lanceur et les firmwares
//  Stockee en NVS (namespace "cfg") : la partition NVS est commune a toutes
//  les applications, donc ce que le lanceur enregistre, l'afficheur le lit.
// ============================================================================
#pragma once
#include <Arduino.h>

struct AppConfig {
  char   ssid[33];
  char   pass[65];
  char   city[48];
  double lat;
  double lon;
  char   tz[48];        // chaine TZ POSIX
  bool   geoPending;    // ville saisie hors ligne : coordonnees a rechercher
};

extern AppConfig gCfg;

void cfgLoad();          // charge depuis la NVS (valeurs par defaut sinon)
void cfgSave();
bool cfgHasWifi();
// Fuseau IANA (ex. "Europe/Paris") -> chaine POSIX ; nullptr si inconnu.
const char* cfgPosixFromIana(const char* iana);
