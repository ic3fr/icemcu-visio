// ============================================================================
//  main.cpp  —  Astro / Weather Clock pour NiceMCU-32S-DEV 2.8IPS
//
//  Cadencement :
//    1 s     horloge + compte a rebours pleine lune
//    1 min   positions Soleil / Lune / planetes (rapide)
//    30 min  levers/couchers, crepuscules, prochaines phases (+ changement de jour)
//    15 min  meteo + rayonnement (Open-Meteo)
//    30 min  meteo spatiale (NOAA)
// ============================================================================
#include <Arduino.h>
#include <WiFi.h>
#include <time.h>
#include "config.h"
#include "display.h"
#include "ui.h"
#include "astro.h"
#include "weather.h"
#include "led.h"
#include "appconfig.h"
#include "bootsel.h"
#include "version.h"
#include "theme.h"
#include "splashfx.h"
#include "netjob.h"
#include "chime.h"

// image de demarrage d'astro (galaxie, 320x240 RGB565 en flash : splash_img.c)
extern "C" const uint16_t ASTRO_SPLASH[76800];
static const int SPLASH_HOLD_MS = 2000;            // duree d'affichage avant l'explosion
static const int GALAXY_X = 195, GALAXY_Y = 86;    // coeur de la galaxie : origine de l'explosion

static bool readAstroSplash(int y, uint16_t* rows, int nrows){
  memcpy(rows, ASTRO_SPLASH + y * 320, (size_t)nrows * 320 * sizeof(uint16_t));
  return true;
}

static bool wifiOk = false;
static bool timeOk = false;
static int  lastYday = -1;

static uint32_t tLastSecond = 0, tLastMinute = 0, tLastDaily = 0;
static uint32_t tLastWeather = 0, tLastSpace = 0, tLastWifiTry = 0, tBeat = 0;

static const uint32_t MIN_MS = 60000UL;

// decalage local - UTC (gere l'heure d'ete via la TZ POSIX)
static void updateTzOffset(){
  time_t now = time(nullptr);
  struct tm g; gmtime_r(&now, &g); g.tm_isdst = 0;
  struct tm l; localtime_r(&now, &l);
  double off = difftime(now, mktime(&g)) / 3600.0;
  if (l.tm_isdst > 0) off += 1.0;   // mktime(g) a ete interprete en heure d'hiver
  astroSetTzOffset(off);
}

// ---- WiFi + NTP ------------------------------------------------------------
static void connectWifi(){
  WiFi.mode(WIFI_STA);
  // Puissance TX reduite : limite les pics de courant au demarrage du WiFi.
  WiFi.setTxPower(WIFI_POWER_11dBm);
  Serial.println("[wifi] connexion...");
  WiFi.begin(gCfg.ssid, gCfg.pass);
  uint32_t t0 = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - t0 < 12000){
    displayTick();
    delay(10);
  }
  wifiOk = (WiFi.status() == WL_CONNECTED);
  uiSetWifi(wifiOk);
  if (wifiOk) Serial.printf("[wifi] OK rssi=%d\n", WiFi.RSSI());
  else        Serial.println("[wifi] ECHEC (SSID/mot de passe ? 2.4 GHz ?)");
  if (!wifiOk) return;

  configTzTime(gCfg.tz, NTP_SERVER, "time.nist.gov");
  uint32_t t1 = millis();
  while (time(nullptr) < 1700000000 && millis() - t1 < 8000){
    displayTick();
    delay(20);
  }
  timeOk = time(nullptr) > 1700000000;
  if (timeOk) updateTzOffset();
}

// ---- ephemerides -------------------------------------------------------------
static void recomputeAstro(bool daily){
  if (!timeOk) return;
  time_t now = time(nullptr);
  struct tm l; localtime_r(&now, &l);
  if (l.tm_yday != lastYday){ daily = true; lastYday = l.tm_yday; }
  if (gMoon.nextFull != 0 && now >= gMoon.nextFull) daily = true;   // phase passee
  if (daily) updateTzOffset();

  struct tm u; gmtime_r(&now, &u);
  double utH = u.tm_hour + u.tm_min/60.0 + u.tm_sec/3600.0;
  uint32_t t0 = millis();
  astroCompute(u.tm_year + 1900, u.tm_mon + 1, u.tm_mday, utH, daily);
  if (daily){
    astroComputeNight(u.tm_year + 1900, u.tm_mon + 1, u.tm_mday, utH);
    Serial.printf("[astro] calcul complet + nuit en %lu ms\n", (unsigned long)(millis() - t0));
  }
  uiUpdateSun();
  uiUpdateMoon();
  uiUpdatePlanets();
  if (daily) uiUpdateObs();
}

// horloge, WiFi (onglet Reglages) et comptes a rebours : chaque seconde
static void updateClock(){
  uiTick1s();
}

// ---- lectures reseau en tache de fond (netjob) : l'ecran reste reactif -------------------
enum { J_WEATHER = 1, J_SPACE };
static bool jobWeather(){ return weatherFetch(gCfg.lat, gCfg.lon); }
static bool jobSpace()  { return spaceFetch(); }
static void jobDone(int id, bool ok){           // tache reseau au repos : on peut lire les donnees
  if (!ok) return;
  if (id == J_WEATHER){ uiUpdateWeather(); uiUpdateSun(); uiUpdateObs(); }
  if (id == J_SPACE) uiUpdateSpace();
}

void setup(){
  Serial.begin(921600);                 // meme vitesse que le lanceur : ICE INSTALLER reste connecte (ecran deporte)
  delay(200);
  Serial.println("\n[boot] demarrage ASTRO v" APP_VERSION);
  // tout redemarrage (meme apres un plantage) repassera par le lanceur
  bootReturnToLauncherNext();
  bootClaimName("astro");
  chimePlay();                               // petites notes de demarrage (haut-parleur)
  cfgLoad();
  Serial.printf("[cfg] wifi=%s lieu=%s (%.3f, %.3f)\n", gCfg.ssid, gCfg.city, gCfg.lat, gCfg.lon);
  displayInit();
  // galaxie 2 s, puis elle explose en pixels depuis son coeur (avant le rendu LVGL)
  displaySetBacklight(PALS[themeLoad()].backlight);
  if (splashShow(readAstroSplash) && splashPrepare(readAstroSplash)){
    delay(SPLASH_HOLD_MS);
    splashExplode(GALAXY_X, GALAXY_Y);
  }
  splashRelease();
  astroInit(gCfg.lat, gCfg.lon);
  uiBuild(gCfg.city);
  Serial.println("[boot] interface OK");
  ledInit();                           // LED RVB eteinte (aucun role pour l'instant)

  connectWifi();
  Serial.printf("[boot] wifi=%d heure=%d\n", wifiOk, timeOk);
  updateClock();
  recomputeAstro(true);
  tLastMinute = tLastDaily = millis();
  displayTick();
  netJobsStart(12 * 1024);              // meteo et meteo spatiale : lues en fond
  tLastWeather = tLastSpace = 0;        // premieres lectures tout de suite
}

void loop(){
  displayTick();                       // LVGL : le plus souvent possible
  uint32_t now = millis();

  if (now - tBeat >= 30000){           // battement de coeur debug
    tBeat = now;
    Serial.printf("[vivant] t=%lus heap=%u wifi=%d\n",
                  (unsigned long)(now/1000), ESP.getFreeHeap(),
                  WiFi.status() == WL_CONNECTED);
  }

  // affichage periodique : saute son tour si une lecture ecrit les donnees
  if (now - tLastSecond >= 1000 && netDataTryLock()){
    tLastSecond = now;
    updateClock();
    netDataUnlock();
  }

  if (now - tLastMinute >= MIN_MS && netDataTryLock()){
    tLastMinute = now;
    bool daily = now - tLastDaily >= 30 * MIN_MS;
    if (daily) tLastDaily = now;
    recomputeAstro(daily);
    uiUpdateWeather();                 // rafraichit "mise a jour il y a"
    uiUpdateSpace();
    netDataUnlock();
  }

  int jid; bool jok;
  if (netJobTake(jid, jok)) jobDone(jid, jok);
  if (wifiOk && !netJobBusy()){                  // une lecture a la fois
    if (!tLastWeather || now - tLastWeather >= (uint32_t)WEATHER_REFRESH_MINUTES * MIN_MS){
      tLastWeather = now; netJobPost(J_WEATHER, jobWeather);
    } else if (!tLastSpace || now - tLastSpace >= 30 * MIN_MS){
      tLastSpace = now; netJobPost(J_SPACE, jobSpace);
    }
  }

  // reconnexion WiFi si perdue
  if (WiFi.status() != WL_CONNECTED && now - tLastWifiTry >= 30000){
    tLastWifiTry = now;
    wifiOk = false;
    uiSetWifi(false);
    connectWifi();
    if (wifiOk && !timeOk) recomputeAstro(true);
  } else if (!wifiOk && WiFi.status() == WL_CONNECTED){
    wifiOk = true;
    uiSetWifi(true);
  }

  delay(5);
}
