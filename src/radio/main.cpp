// ============================================================================
//  RADIO  —  propagation HF / VHF et avions, pour radioamateurs
//
//  Cadencement :
//    1 s     horloge, ligne grise, ages des donnees
//    1 min   position du Soleil (jour / nuit pour le tableau des bandes)
//    15 min  conditions HF / VHF (hamqsl, N0NBH)
//    30 min  tropo (Open-Meteo) + levers/couchers du Soleil
//    15 s    avions quand l'onglet Avions est affiche, 60 s sinon
//    60 s    radiosondes quand l'onglet Sondes est affiche, 5 min sinon
//    12 h    orbite de l'ISS (TLE) ; 10 min passages ; 15 min rapports SSTV / FM
//    15 min  Soleil (NOAA) ; image SDO : a la demande, puis toutes les 20 min
// ============================================================================
#include <Arduino.h>
#include <WiFi.h>
#include <time.h>
#include "config.h"
#include "display.h"
#include "appconfig.h"
#include "bootsel.h"
#include "version.h"
#include "theme.h"
#include "../astro/astro.h"
#include "rdata.h"
#include "rui.h"
#include "netjob.h"
#include "chime.h"
#include "bell.h"
#include <lvgl.h>

static bool timeOk = false;
static uint32_t tSec = 0, tMin = 0, tHf = 0, tTropo = 0, tPlanes = 0, tSondes = 0, tIssTle = 0, tIssPass = 0, tIssStat = 0, tSolar = 0, tSdo = 0;
static const uint32_t MIN_MS = 60000UL;

static void updateTzOffset(){
  time_t now = time(nullptr);
  struct tm g; gmtime_r(&now, &g); g.tm_isdst = 0;
  struct tm l; localtime_r(&now, &l);
  double off = difftime(now, mktime(&g)) / 3600.0;
  if (l.tm_isdst > 0) off += 1.0;
  astroSetTzOffset(off);
}

static void sun(bool daily){
  if (!timeOk) return;
  time_t now = time(nullptr);
  struct tm u; gmtime_r(&now, &u);
  astroCompute(u.tm_year + 1900, u.tm_mon + 1, u.tm_mday, u.tm_hour + u.tm_min / 60.0 + u.tm_sec / 3600.0, daily);
}

static void connectWifi(){
  WiFi.mode(WIFI_STA);
  WiFi.setTxPower(WIFI_POWER_11dBm);
  WiFi.begin(gCfg.ssid, gCfg.pass);
  uint32_t t0 = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - t0 < 12000){ displayTick(); delay(10); }
  if (WiFi.status() != WL_CONNECTED){ Serial.println("[radio] WiFi : echec"); return; }
  configTzTime(gCfg.tz, NTP_SERVER, "time.nist.gov");
  uint32_t t1 = millis();
  while (time(nullptr) < 1700000000 && millis() - t1 < 8000){ displayTick(); delay(20); }
  timeOk = time(nullptr) > 1700000000;
  if (timeOk) updateTzOffset();
  Serial.printf("[radio] WiFi OK, heure %s\n", timeOk ? "OK" : "absente");
}

// ---- lectures reseau en tache de fond (netjob) : l'ecran reste reactif -------------------
enum { J_HF = 1, J_TROPO, J_ADSB, J_SONDES, J_ISS_TLE, J_ISS_PASS, J_ISS_STATUS, J_SOLAR, J_SDO };
static int jRange = 50, jSRange = 200;          // portees lues par la boucle avant de poster
static bool jobHf()    { return hfFetch(); }
static bool jobTropo() { return tropoFetch(gCfg.lat, gCfg.lon); }
static bool jobAdsb()  { return adsbFetch(gCfg.lat, gCfg.lon, jRange); }
static bool jobSondes(){ return sondesFetch(gCfg.lat, gCfg.lon, jSRange); }
static bool jobIssTle(){ return issTleFetch() && issPassesCompute(gCfg.lat, gCfg.lon); }
static bool jobIssPass(){ return issPassesCompute(gCfg.lat, gCfg.lon); }
static bool jobIssStatus(){ return issStatusFetch(); }
static int jSdo = 0;
static bool jobSolar(){ return solarFetch(); }
static bool jobSdo(){ return sdoFetch(jSdo); }

// ---- alarmes sonores --------------------------------------------------------------------------
// avion ou ballon-sonde qui entre a moins de 20 km : un ding « ceinture » ; l'ISS qui passe
// l'horizon (a portee radio : on peut l'entendre) : CQ CQ CQ en morse. Hysteresis de 1 km,
// et rien a la premiere liste (pas de rafale au lancement).
static const float ALARM_KM = 20.0f;
struct Watch { char key[12]; bool in; uint32_t seen; };
static int watchUpdate(Watch* w, int nw, const char* key, float dist, uint32_t now, bool primed){
  if (!key[0]) return 0;
  Watch* e = nullptr;
  for (int i = 0; i < nw; i++) if (w[i].key[0] && !strcmp(w[i].key, key)){ e = &w[i]; break; }
  if (!e){
    e = &w[0];
    for (int i = 0; i < nw; i++){ if (!w[i].key[0]){ e = &w[i]; break; } if (w[i].seen < e->seen) e = &w[i]; }
    strlcpy(e->key, key, sizeof(e->key)); e->in = false;
  }
  e->seen = now;
  bool was = e->in;
  e->in = dist < ALARM_KM || (was && dist < ALARM_KM + 1.0f);
  return (!was && e->in && primed) ? 1 : 0;
}
static void watchPrune(Watch* w, int nw, uint32_t now){
  for (int i = 0; i < nw; i++) if (w[i].key[0] && now - w[i].seen > 10 * 60000UL) w[i].key[0] = 0;
}
static Watch wPlanes[24], wSondes[10];
static bool primedP = false, primedS = false;
static void alarmPlanes(){
  uint32_t now = millis(); int hit = 0;
  for (int i = 0; i < gAdsb.n; i++){
    const Plane& p = gAdsb.p[i];
    if (p.ground) continue;
    if (watchUpdate(wPlanes, 24, p.flight[0] ? p.flight : p.reg, p.dist, now, primedP)){
      hit++; Serial.printf("[radio] alarme : avion %s a %.1f km\n", p.flight[0] ? p.flight : p.reg, p.dist);
    }
  }
  watchPrune(wPlanes, 24, now); primedP = true;
  if (hit && ruiAlarmPlanes()) bellRing(1);
}
static void alarmSondes(){
  uint32_t now = millis(); int hit = 0;
  for (int i = 0; i < gSondes.n; i++){
    const Sonde& o = gSondes.s[i];
    if (watchUpdate(wSondes, 10, o.serial, o.dist, now, primedS)){
      hit++; Serial.printf("[radio] alarme : ballon %s a %.1f km\n", o.serial, o.dist);
    }
  }
  watchPrune(wSondes, 10, now); primedS = true;
  if (hit && ruiAlarmSondes()) bellRing(1);
}
// ISS : position calculee sur place (SGP4) toutes les 5 s ; au-dessus de l'horizon = a portee radio
static void alarmIss(){
  static uint32_t t = 0; static int8_t up = -1;         // -1 : pas encore connu (pas d'alarme au lancement)
  if (!gIss.tleOk || !timeOk || millis() - t < 5000) return;
  t = millis();
  IssNow n;
  if (!netDataTryLock()) return;                         // TLE peut etre en cours d'ecriture
  bool ok = issNow(gCfg.lat, gCfg.lon, (uint32_t)time(nullptr), n);
  netDataUnlock();
  if (!ok) return;
  int8_t u = n.el > 0.0f ? 1 : n.el < -0.5f ? 0 : up;  // un peu d'hysteresis sous l'horizon
  if (up == 0 && u == 1){
    Serial.printf("[radio] alarme : ISS au-dessus de l'horizon (az %.0f, %.0f km)\n", n.az, n.distKm);
    if (ruiAlarmIss()) bellMorse("CQ CQ CQ");
  }
  if (u >= 0) up = u;
}

// resultat d'une lecture : mise a jour de l'affichage (tache reseau au repos)
static void jobDone(int id, bool ok){
  if (!ok) return;
  switch (id){
    case J_HF:     ruiUpdateHf(); ruiUpdateVhf(); break;
    case J_TROPO:  ruiUpdateVhf(); break;
    case J_ADSB:   ruiUpdatePlanes(); alarmPlanes(); break;
    case J_SONDES: ruiUpdateSondes(); alarmSondes(); break;
    case J_ISS_TLE: case J_ISS_PASS: case J_ISS_STATUS: ruiUpdateIss(); break;
    case J_SOLAR: ruiUpdateSun(); break;
    case J_SDO: ruiUpdateSdo(); break;
  }
}

void setup(){
  Serial.begin(921600);                 // meme vitesse que le lanceur : ICE INSTALLER reste connecte (ecran deporte)
  bootReturnToLauncherNext();
  bootClaimName("radio");
  chimePlay();                               // petites notes de demarrage (haut-parleur)
  cfgLoad();
  displayInit();
  displaySetBacklight(PALS[themeLoad()].backlight);
  astroInit(gCfg.lat, gCfg.lon);
  ruiBuild();
  ruiShowTab(bootTakeStartTab());       // icone "avion" du lanceur : onglet des avions
  displayTick();

  connectWifi();
  sun(true);
  // tache reseau : pile large (decompression gzip des sondes, ~11 Ko sur la pile)
  netJobsStart(20 * 1024);
  tMin = millis();
  tHf = tTropo = tPlanes = tSondes = 0;          // premieres lectures tout de suite, en fond
  Serial.printf("[radio] RADIO v" APP_VERSION " pret, %u Ko libres (bloc max %u Ko)\n", ESP.getFreeHeap() / 1024,
                heap_caps_get_largest_free_block(MALLOC_CAP_8BIT) / 1024);
}

void loop(){
  displayTick();
  uint32_t now = millis();

  // affichage periodique : saute son tour si une lecture ecrit les donnees
  if (now - tSec >= 1000 && netDataTryLock()){ tSec = now; ruiTick1s(); netDataUnlock(); }
  if (now - tMin >= MIN_MS && netDataTryLock()){ tMin = now; sun(false); ruiUpdateHf(); netDataUnlock(); }

  // image du Soleil : memoire rendue des qu'on quitte l'onglet SOLEIL (reseau au repos)
  if (gSdoImg && !ruiSunTabActive() && !netJobBusy()){ ruiSdoHide(); sdoFree(); tSdo = 0; }

  int jid; bool jok;
  if (netJobTake(jid, jok)) jobDone(jid, jok);
  alarmIss();

  // une lecture a la fois, dans l'ordre de priorite
  if (!netJobBusy() && WiFi.status() == WL_CONNECTED){
    // avions : 15 s sur l'onglet Avions, 60 s sinon ; 5 s tant qu'il n'y a pas de donnees
    uint32_t planePeriod = !gAdsb.valid ? 5000UL : ruiPlanesTabActive() ? 15000UL : 60000UL;
    uint32_t sondePeriod = !gSondes.valid ? 5000UL : ruiSondesTabActive() ? 60000UL : 5 * MIN_MS;
    if (!tHf || now - tHf >= 15 * MIN_MS){ tHf = now; netJobPost(J_HF, jobHf); }
    else if (!tTropo || now - tTropo >= 30 * MIN_MS){ tTropo = now; sun(true); netJobPost(J_TROPO, jobTropo); }
    else if (!tPlanes || now - tPlanes >= planePeriod){ tPlanes = now; jRange = ruiRangeKm(); netJobPost(J_ADSB, jobAdsb); }
    else if (!tSondes || now - tSondes >= sondePeriod){ tSondes = now; jSRange = ruiSondeRangeKm(); netJobPost(J_SONDES, jobSondes); }
    else if (timeOk && (!tIssTle || now - tIssTle >= (gIss.tleOk ? 720 : 2) * MIN_MS)){ tIssTle = tIssPass = now; netJobPost(J_ISS_TLE, jobIssTle); }
    else if (gIss.tleOk && now - tIssPass >= 10 * MIN_MS){ tIssPass = now; netJobPost(J_ISS_PASS, jobIssPass); }
    else if (!tIssStat || now - tIssStat >= (gIss.statusOk ? 15 : 2) * MIN_MS){ tIssStat = now; netJobPost(J_ISS_STATUS, jobIssStatus); }
    else if (timeOk && (!tSolar || now - tSolar >= (gSolar.valid ? 15 : 2) * MIN_MS)){ tSolar = now; netJobPost(J_SOLAR, jobSolar); }
    else if (ruiSunTabActive() && (gSdoView != ruiSdoWanted() || now - tSdo >= 20 * MIN_MS) && now - tSdo > 5000){
      if (sdoAlloc()){ tSdo = now; jSdo = ruiSdoWanted(); netJobPost(J_SDO, jobSdo); }
    }
  }

  if (WiFi.status() != WL_CONNECTED){        // reconnexion
    static uint32_t tTry = 0;
    if (now - tTry > 30000){ tTry = now; connectWifi(); }
  }
  delay(5);
}
