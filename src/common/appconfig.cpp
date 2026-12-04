// ============================================================================
//  appconfig.cpp
// ============================================================================
#include "appconfig.h"
#include "config.h"
#include <Preferences.h>

AppConfig gCfg;

static void copyStr(char* dst, size_t n, const String& s){
  strncpy(dst, s.c_str(), n - 1);
  dst[n - 1] = 0;
}

void cfgLoad(){
  Preferences p;
  p.begin("cfg", false);
  bool first = !p.isKey("ssid");          // jamais enregistre : on prend les valeurs par defaut
  if (first){
    p.end();
    strncpy(gCfg.ssid, DEFAULT_WIFI_SSID, sizeof(gCfg.ssid) - 1);     gCfg.ssid[sizeof(gCfg.ssid) - 1] = 0;
    strncpy(gCfg.pass, DEFAULT_WIFI_PASSWORD, sizeof(gCfg.pass) - 1); gCfg.pass[sizeof(gCfg.pass) - 1] = 0;
    strncpy(gCfg.city, DEFAULT_CITY, sizeof(gCfg.city) - 1);          gCfg.city[sizeof(gCfg.city) - 1] = 0;
    strncpy(gCfg.tz, DEFAULT_TZ_POSIX, sizeof(gCfg.tz) - 1);          gCfg.tz[sizeof(gCfg.tz) - 1] = 0;
    gCfg.lat = DEFAULT_LATITUDE;
    gCfg.lon = DEFAULT_LONGITUDE;
    gCfg.geoPending = false;
    cfgSave();
    return;
  }
  copyStr(gCfg.ssid, sizeof(gCfg.ssid), p.getString("ssid", DEFAULT_WIFI_SSID));
  copyStr(gCfg.pass, sizeof(gCfg.pass), p.getString("pass", DEFAULT_WIFI_PASSWORD));
  copyStr(gCfg.city, sizeof(gCfg.city), p.getString("city", DEFAULT_CITY));
  copyStr(gCfg.tz,   sizeof(gCfg.tz),   p.getString("tz",   DEFAULT_TZ_POSIX));
  gCfg.lat = p.getDouble("lat", DEFAULT_LATITUDE);
  gCfg.lon = p.getDouble("lon", DEFAULT_LONGITUDE);
  gCfg.geoPending = p.getBool("geoPend", false);
  p.end();
}

void cfgSave(){
  Preferences p;
  p.begin("cfg", false);
  p.putString("ssid", gCfg.ssid);
  p.putString("pass", gCfg.pass);
  p.putString("city", gCfg.city);
  p.putString("tz",   gCfg.tz);
  p.putDouble("lat",  gCfg.lat);
  p.putDouble("lon",  gCfg.lon);
  p.putBool("geoPend", gCfg.geoPending);
  p.end();
}

bool cfgHasWifi(){ return gCfg.ssid[0] != 0; }

// Fuseaux courants (francophonie). L'heure d'ete est geree par la chaine POSIX.
const char* cfgPosixFromIana(const char* iana){
  static const struct { const char* iana; const char* posix; } T[] = {
    {"Europe/Paris",        "CET-1CEST,M3.5.0,M10.5.0/3"},
    {"Europe/Brussels",     "CET-1CEST,M3.5.0,M10.5.0/3"},
    {"Europe/Luxembourg",   "CET-1CEST,M3.5.0,M10.5.0/3"},
    {"Europe/Zurich",       "CET-1CEST,M3.5.0,M10.5.0/3"},
    {"Europe/Monaco",       "CET-1CEST,M3.5.0,M10.5.0/3"},
    {"Europe/Berlin",       "CET-1CEST,M3.5.0,M10.5.0/3"},
    {"Europe/Madrid",       "CET-1CEST,M3.5.0,M10.5.0/3"},
    {"Europe/Rome",         "CET-1CEST,M3.5.0,M10.5.0/3"},
    {"Europe/London",       "GMT0BST,M3.5.0/1,M10.5.0"},
    {"Europe/Lisbon",       "WET0WEST,M3.5.0/1,M10.5.0"},
    {"America/Toronto",     "EST5EDT,M3.2.0,M11.1.0"},
    {"America/Montreal",    "EST5EDT,M3.2.0,M11.1.0"},
    {"America/Guadeloupe",  "AST4"},
    {"America/Martinique",  "AST4"},
    {"America/Cayenne",     "<-03>3"},
    {"Indian/Reunion",      "<+04>-4"},
    {"Indian/Mayotte",      "EAT-3"},
    {"Pacific/Tahiti",      "<-10>10"},
    {"Pacific/Noumea",      "<+11>-11"},
    {"Africa/Casablanca",   "<+01>-1"},
    {"Africa/Algiers",      "CET-1"},
    {"Africa/Tunis",        "CET-1"},
    {"Africa/Dakar",        "GMT0"},
  };
  for (auto& e : T) if (strcmp(iana, e.iana) == 0) return e.posix;
  return nullptr;
}
