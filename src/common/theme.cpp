// ============================================================================
//  theme.cpp
// ============================================================================
#include "theme.h"
#include <Preferences.h>

uint8_t themeLoad(){
  Preferences p;
  p.begin("astro", false);
  uint8_t t = p.getUChar("theme", TH_GREEN);
  p.end();
  return t < THEME_N ? t : TH_GREEN;
}

void themeSave(uint8_t id){
  Preferences p;
  p.begin("astro", false);
  p.putUChar("theme", id);
  p.end();
}

uint8_t brightLoad(){
  Preferences p;
  p.begin("ui", true);
  uint8_t v = p.getUChar("bright", 100);
  p.end();
  return v < 10 ? 10 : v > 100 ? 100 : v;
}

void brightSave(uint8_t pct){
  Preferences p;
  p.begin("ui", false);
  p.putUChar("bright", pct);
  p.end();
}
