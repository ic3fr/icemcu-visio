// ============================================================================
//  satdb.cpp  —  voir satdb.h
//  (fichier a part : la bibliotheque SGP4 definit une macro "pi")
// ============================================================================
#include <Arduino.h>
#include <time.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include "satdb.h"
#include <Sgp4.h>

static const char* URL = "https://celestrak.org/NORAD/elements/gp.php?GROUP=amateur&FORMAT=tle";
static const int CAP = 200;                   // satellites gardes au plus (~50 Ko)

static SemaphoreHandle_t sLock;
static Sat* sList = nullptr;
static int sN = 0, sTotal = 0;
static volatile int sDone = 0;
static double sLat, sLon;
static volatile float sMinEl = 10.0f;
static volatile bool sReset = false;
static char sStatus[64] = "demarrage...";
static uint32_t sFetchedAt = 0, sFailAt = 0;  // millis()

bool satdbLock(uint32_t waitMs){ return sLock && xSemaphoreTake(sLock, pdMS_TO_TICKS(waitMs)) == pdTRUE; }
void satdbUnlock(){ xSemaphoreGive(sLock); }
int  satdbCount(){ return sN; }
Sat* satdbList(){ return sList; }
int  satdbTotal(){ return sTotal; }
int  satdbDone(){ return sDone; }
const char* satdbStatus(){ return sStatus; }
void satdbSetMinEl(float d){ if (d != sMinEl){ sMinEl = d; sReset = true; } }

static uint32_t jdToUnix(double jd){ return (uint32_t)((jd - 2440587.5) * 86400.0 + 0.5); }

static bool satInit(Sgp4& s, const char* name, const char* l1, const char* l2){
  char a[72], b[72], n[24];                    // la bibliotheque modifie ses chaines : copies
  strlcpy(a, l1, sizeof(a)); strlcpy(b, l2, sizeof(b)); strlcpy(n, name, sizeof(n));
  s.site(sLat, sLon, 50);
  return s.init(n, a, b);
}

// passage en cours ou prochain (au-dessus de sMinEl, dans les 24 h), avec sa trajectoire
static bool computePass(Sgp4& s, uint32_t now, Sat& p){
  float minEl = sMinEl;
  s.initpredpoint((unsigned long)(now - 1800), 0.0);   // 30 min avant : trouve aussi le passage en cours
  passinfo pin;
  for (int k = 0; k < 5; k++){
    if (!s.nextpass(&pin, 20, false, minEl)) return false;
    uint32_t st = jdToUnix(pin.jdstart), en = jdToUnix(pin.jdstop);
    if (st > now + 24 * 3600) return false;
    if (en <= now) continue;
    p.start = st; p.top = jdToUnix(pin.jdmax); p.end = en;
    p.maxEl = pin.maxelevation; p.azS = pin.azstart; p.azE = pin.azstop;
    p.trkN = TRK_N;
    for (int i = 0; i < TRK_N; i++){
      s.findsat((unsigned long)(st + (uint64_t)(en - st) * i / (TRK_N - 1)));
      p.trk[i].az = (int16_t)lroundf(s.satAz);
      p.trk[i].el = (int8_t)constrain(lroundf(s.satEl), -10, 90);
    }
    return true;
  }
  return false;
}

static float meanMotion(const char* l2){       // tours par jour (colonnes 53-63)
  char m[12]; strlcpy(m, l2 + 52, sizeof(m));
  return atof(m);
}
static void trimEnd(char* s){
  int n = strlen(s);
  while (n && (s[n - 1] == ' ' || s[n - 1] == '\r')) s[--n] = 0;
}

// ---- telechargement des orbites ----------------------------------------------------------------
static bool fetch(){
  snprintf(sStatus, sizeof(sStatus), "telechargement des orbites (Celestrak)...");
  uint32_t t0 = millis();
  size_t need = sizeof(Sat) * CAP;
  if (sList && heap_caps_get_largest_free_block(MALLOC_CAP_8BIT) < need + 50000){   // pas la place pour deux listes
    satdbLock(portMAX_DELAY); free(sList); sList = nullptr; sN = 0; sDone = 0; satdbUnlock();
  }
  Sat* L = (Sat*)malloc(need);
  if (!L){ snprintf(sStatus, sizeof(sStatus), "memoire insuffisante"); return false; }
  int n = 0, total = 0;
  {
    WiFiClientSecure client; client.setInsecure();
    client.setHandshakeTimeout(12);
    HTTPClient http;
    http.useHTTP10(true);                      // pas d'encodage "chunked" : lecture ligne par ligne
    http.setConnectTimeout(8000);
    http.setTimeout(10000);
    int rc = -1;
    if (http.begin(client, URL)) rc = http.GET();
    if (rc != 200){
      http.end(); free(L);
      Serial.printf("[sat] celestrak -> %d, %u Ko libres (bloc max %u Ko)\n", rc, ESP.getFreeHeap() / 1024,
                    heap_caps_get_largest_free_block(MALLOC_CAP_8BIT) / 1024);
      snprintf(sStatus, sizeof(sStatus), "Celestrak injoignable (%d), nouvel essai...", rc);
      return false;
    }
    Stream* in = http.getStreamPtr();
    char name[24] = "", l1[72] = "", line[80];
    uint32_t tLast = millis();
    while (millis() - tLast < 10000){
      if (!in->available()){ if (!client.connected()) break; delay(2); continue; }
      int k = in->readBytesUntil('\n', line, sizeof(line) - 1);
      tLast = millis();
      line[k] = 0; trimEnd(line);
      if (!line[0]) continue;
      if (line[0] == '1' && line[1] == ' '){ strlcpy(l1, line, sizeof(l1)); continue; }
      if (line[0] == '2' && line[1] == ' '){
        total++;
        if (name[0] && l1[0] && meanMotion(line) >= 5.0f && n < CAP){   // orbite basse : il y a des "passages"
          Sat& s = L[n++];
          memset(&s, 0, sizeof(s));
          strlcpy(s.name, name, sizeof(s.name)); trimEnd(s.name);
          strlcpy(s.l1, l1, sizeof(s.l1)); strlcpy(s.l2, line, sizeof(s.l2));
        }
        l1[0] = 0;
        continue;
      }
      strlcpy(name, line, sizeof(name));       // ligne 0 : nom du satellite
    }
    http.end();
  }
  if (!n){ free(L); snprintf(sStatus, sizeof(sStatus), "liste vide, nouvel essai..."); return false; }
  satdbLock(portMAX_DELAY);
  free(sList); sList = L; sN = n; sTotal = total; sDone = 0;
  satdbUnlock();
  Serial.printf("[sat] %d lus, %d en orbite basse, %lu ms, %u Ko libres (bloc max %u Ko)\n", total, n,
                millis() - t0, ESP.getFreeHeap() / 1024, heap_caps_get_largest_free_block(MALLOC_CAP_8BIT) / 1024);
  return true;
}

static void sortByStart(){
  for (int i = 1; i < sN; i++){
    Sat t = sList[i]; int j = i;
    while (j > 0 && sList[j - 1].start > t.start){ sList[j] = sList[j - 1]; j--; }
    sList[j] = t;
  }
}

// ---- tache : orbites puis passages, quelques satellites a la fois ------------------------------
static void task(void*){
  static Sgp4 sat;
  static Sat work;
  for (;;){
    uint32_t now = time(nullptr);
    bool online = WiFi.status() == WL_CONNECTED;
    if (!online) snprintf(sStatus, sizeof(sStatus), "pas de WiFi");
    else if (now < 1700000000) snprintf(sStatus, sizeof(sStatus), "attente de l'heure (NTP)...");
    else if ((!sList && (!sFailAt || millis() - sFailAt > 60000)) ||
             (sList && millis() - sFetchedAt > 12UL * 3600 * 1000)){
      if (fetch()){ sFetchedAt = millis(); sFailAt = 0; } else sFailAt = millis();
    }
    if (sReset && sList){
      satdbLock(portMAX_DELAY);
      for (int i = 0; i < sN; i++) sList[i].start = 0;
      sDone = 0; sReset = false;
      satdbUnlock();
    }
    int did = 0;
    if (sList && now > 1700000000){
      for (int i = 0; i < sN && did < 6; i++){
        Sat& s = sList[i];
        bool due = s.start == 0 || (s.start != NO_PASS && s.end < now) ||
                   (s.start == NO_PASS && now - s.top > 3600);   // pas de passage : on revoit dans 1 h
        if (!due) continue;
        satdbLock(portMAX_DELAY); work = s; satdbUnlock();
        bool fresh = work.start == 0;
        if (!satInit(sat, work.name, work.l1, work.l2) || !computePass(sat, now, work)){
          work.start = work.end = NO_PASS; work.top = now; work.trkN = 0; work.maxEl = 0;
        }
        satdbLock(portMAX_DELAY); s = work; if (fresh) sDone++; satdbUnlock();
        did++;
        vTaskDelay(1);
      }
      if (did){ satdbLock(portMAX_DELAY); sortByStart(); satdbUnlock(); }
      if (sDone < sN) snprintf(sStatus, sizeof(sStatus), "calcul des passages %d / %d", sDone, sN);
      else if (online) snprintf(sStatus, sizeof(sStatus), "%d satellites radioamateurs, Celestrak", sN);
    }
    vTaskDelay(pdMS_TO_TICKS(did ? 10 : 1000));
  }
}

void satdbBegin(double lat, double lon){
  sLat = lat; sLon = lon;
  sLock = xSemaphoreCreateMutex();
  xTaskCreatePinnedToCore(task, "sat", 12288, nullptr, 1, nullptr, 0);
}

// ---- position actuelle (boucle d'affichage) ------------------------------------------------------
bool satdbNow(const Sat& s, uint32_t t, SatLive& o){
  static Sgp4 sat;
  static char last[72] = "";
  if (t < 1700000000) return false;
  if (strcmp(last, s.l1)){
    if (!satInit(sat, s.name, s.l1, s.l2)) return false;
    strlcpy(last, s.l1, sizeof(last));
  }
  sat.findsat((unsigned long)t + 1);
  float d1 = sat.satDist;
  sat.findsat((unsigned long)t);
  o.az = sat.satAz; o.el = sat.satEl; o.distKm = sat.satDist; o.altKm = sat.satAlt;
  o.rate = d1 - sat.satDist;                     // > 0 : s'eloigne
  return true;
}
