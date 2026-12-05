// ============================================================================
//  apps.h  —  Applications du menu a icones du lanceur
//
//  Chaque icone correspond a un firmware de la carte SD : le fichier
//  "<base>-<version>.bin" de version la plus haute. L'icone "avion" lance le
//  firmware AVIONS (carte + avions).
// ============================================================================
#pragma once
#include <Arduino.h>

struct AppDef {
  const char* key;     // nom de l'icone (page web : /icons/<key>.jpg)
  const char* base;    // debut du nom de fichier du firmware
  const char* title;   // libelle sous l'icone
  int8_t      tab;     // onglet a ouvrir (-1 = defaut)
};

static const AppDef APPS[] = {
  { "astro",   "astro",   "ASTRO",   -1 },
  { "radio",   "radio",   "RADIO",   -1 },
  { "avion",   "avions",  "AVIONS",  -1 },
  { "sphere",  "forme",   "PIXEL 3D", -1 },  // icone "sphere", firmware PIXEL 3D (fichiers forme-x.y.bin)
  { "horloge", "horloge", "HORLOGE", -1 },
  { "spectre", "spectre", "SPECTRE", -1 },
  { "visage",  "visage",  "VISAGE",  -1 },
  { "reseau",  "reseau",  "WIFI BT",  -1 },   // reglages WiFi + enceinte Bluetooth
  { "spectreplus", "spectreplus", "MP3SP",   -1 },   // lecteur MP3 + spectre
  { "anspectre", "anspectre", "ANSPECTRE", -1 },     // micro exterieur + spectre
  { "ais",     "ais",     "AIS",     -1 },   // bateaux autour des Sables d'Olonne
  { "satellites", "satellites", "SATELLITES", -1 },   // satellites radioamateurs au-dessus de chez toi
  { "lanscan", "lanscan", "SCAN LAN", -1 },   // appareils connectes au reseau local
  { "facette", "facette", "FACETTE 3D", -1 },  // formes 3D en facettes triangulaires
  { "vsisa",   "vsisa",   "VSISA",   -1 },   // identification de signaux radio (donnees : /vsisa sur la SD)
};
static const int APP_N = sizeof(APPS) / sizeof(APPS[0]);

static inline const AppDef* appFind(const String& key){
  for (int i = 0; i < APP_N; i++) if (key == APPS[i].key) return &APPS[i];
  return nullptr;
}

// "astro-1.0.bin" -> "1.0" ; "" si le nom n'a pas de version
static inline String appVersionOf(const String& file){
  int d = file.lastIndexOf('-');
  int e = file.lastIndexOf('.');
  if (d < 0 || e <= d) return "";
  return file.substring(d + 1, e);
}
