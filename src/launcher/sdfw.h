// ============================================================================
//  sdfw.h  —  Firmwares sur la carte SD (dossier /firmware)
// ============================================================================
#pragma once
#include <Arduino.h>

struct FwFile {
  String   name;     // ex. "astro.bin"
  uint32_t size;     // octets
  String   dir;      // "/firmware" ou "/" (racine)
};

bool sdInit();
bool sdOk();
int  sdList(FwFile* out, int maxOut);      // .bin de /firmware et de la racine, tries par nom
bool sdRemove(const String& name);
// firmware d'une application : "<base>.bin" ou "<base>-<version>.bin", version la
// plus haute ; "" si absent
String sdFindApp(const char* base);
uint64_t sdFreeBytes();

// nom de fichier sur : lettres, chiffres, . _ -  et extension .bin
bool sdSanitize(const String& in, String& out);

// reception d'un fichier envoye depuis la page web (par morceaux)
bool sdUploadBegin(const String& name);
bool sdUploadWrite(const uint8_t* data, size_t len);
bool sdUploadEnd();
void sdUploadAbort();

// image de demarrage : /splash.raw = 320 x 240 pixels RGB565 (uint16 little-endian)
static const uint32_t SPLASH_BYTES = 320UL * 240UL * 2UL;
bool sdSplashExists();
bool sdSplashShow();                         // l'affiche plein ecran ; false si absente/invalide
bool sdSplashRows(int y, uint16_t* rows, int nrows);   // lecture pour splashfx
bool sdSplashBegin();
bool sdSplashWrite(const uint8_t* data, size_t len);
bool sdSplashEnd();                          // verifie la taille ; supprime si incorrecte
bool sdSplashRemove();

// copie d'un firmware de la SD vers la partition d'application (ota_0)
typedef void (*ProgressFn)(uint32_t done, uint32_t total);
bool sdInstall(const String& name, ProgressFn cb, String& err);
