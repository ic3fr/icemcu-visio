// ============================================================================
//  data.h (VSISA)  —  signaux, textes et langues lus sur la carte SD (/vsisa)
// ============================================================================
#pragma once
#include <Arduino.h>
#include <vector>

#define VS_DIR "/vsisa"

struct Mode {
  String id, name, shortName, ref;
  uint8_t gi = 0, rps = 36, nvar = 1;
  float f0 = 0, f1 = 6000, scale = 1;
};
struct Lang { String code, name, font; };

extern std::vector<Mode> gModes;
extern std::vector<Lang> gLangs;

bool dataLoadIndex();                       // sig/index.json + lang/langs.txt
bool dataLoadLang(const String& code);      // ui.txt + names.txt de la langue
String T(const char* key);                  // texte de l'interface ("" -> la cle)
String groupName(int gi);
int langIndex(const String& code);

// fiche d'un signal : lignes "cle=valeur" (nm, sh, t, h, l, n ; r = libelle \t texte)
struct Sheet { String title, how, look, note; std::vector<std::pair<String, String>> rows; };
bool dataLoadSheet(const Mode& m, Sheet& s);
