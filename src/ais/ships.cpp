// ============================================================================
//  ships.cpp
// ============================================================================
#include "ships.h"
#include <WiFi.h>
#include <Preferences.h>
#include <ArduinoJson.h>
#include <WebSocketsClient.h>

Ship gShips[SHIP_MAX];
int gShipN = 0;

static Ship sTab[SHIP_MAX];           // table de la tache reseau
static int sN = 0;
static SemaphoreHandle_t sMux;
static WebSocketsClient ws;
static String sKey;
static double sLat, sLon;
static volatile int sRadius = 30, sRadiusSub = -1;
static volatile uint32_t sMsgs = 0;
static char sStatus[48] = "demarrage...";
static bool sStarted = false;

static const uint32_t SHIP_TTL = 20 * 60 * 1000UL;   // oublie un bateau muet depuis 20 min

static double distKm(double la1, double lo1, double la2, double lo2){
  const double r = PI / 180.0;
  double a = sin((la2 - la1) * r / 2), b = sin((lo2 - lo1) * r / 2);
  double h = a * a + cos(la1 * r) * cos(la2 * r) * b * b;
  return 2 * 6371.0 * asin(sqrt(h));
}

uint8_t kindOf(uint8_t t){
  if (t == 30) return SK_FISHING;
  if (t == 31 || t == 32 || t == 52) return SK_TUG;
  if (t == 35) return SK_MILITARY;
  if (t == 36) return SK_SAIL;
  if (t == 37) return SK_PLEASURE;
  if (t == 51) return SK_SAR;
  if (t >= 40 && t <= 49) return SK_HSC;
  if (t >= 60 && t <= 69) return SK_PASSENGER;
  if (t >= 70 && t <= 79) return SK_CARGO;
  if (t >= 80 && t <= 89) return SK_TANKER;
  return SK_OTHER;
}
const char* shipKindName(uint8_t k){
  static const char* const N[SK_N] = { "autre", "cargo", "petrolier", "passagers", "peche", "voilier",
                                       "plaisance", "remorqueur", "militaire", "sauvetage", "grande vitesse" };
  return k < SK_N ? N[k] : "?";
}

bool shipsHasKey(){ return sKey.length() > 10; }
const char* shipsStatus(){ return sStatus; }
uint32_t shipsMsgCount(){ return sMsgs; }

static Ship* findOrAdd(uint32_t mmsi){
  for (int i = 0; i < sN; i++) if (sTab[i].mmsi == mmsi) return &sTab[i];
  int slot = -1;
  if (sN < SHIP_MAX) slot = sN++;
  else {                                           // table pleine : on remplace le plus ancien
    uint32_t oldest = UINT32_MAX;
    for (int i = 0; i < sN; i++) if (sTab[i].seen < oldest){ oldest = sTab[i].seen; slot = i; }
  }
  Ship& s = sTab[slot];
  memset(&s, 0, sizeof(s));
  s.mmsi = mmsi; s.cog = -1; s.hdg = -1; s.lat = 999;
  return &s;
}

static void cleanText(char* dst, size_t n, const char* src){       // noms AIS : majuscules, "@" de remplissage
  size_t k = 0;
  for (; *src && k < n - 1; src++){ char c = *src; if (c == '@') break; dst[k++] = (c >= 32 && c < 127) ? c : ' '; }
  while (k && dst[k - 1] == ' ') k--;
  dst[k] = 0;
}

static void onText(const char* payload, size_t len){
  JsonDocument f;
  f["MessageType"] = true;
  f["MetaData"]["MMSI"] = true; f["MetaData"]["ShipName"] = true;
  f["MetaData"]["latitude"] = true; f["MetaData"]["longitude"] = true;
  for (const char* k : { "PositionReport", "StandardClassBPositionReport", "ExtendedClassBPositionReport" }){
    f["Message"][k]["Cog"] = true; f["Message"][k]["Sog"] = true; f["Message"][k]["TrueHeading"] = true;
    f["Message"][k]["NavigationalStatus"] = true;
  }
  f["Message"]["ShipStaticData"]["Type"] = true; f["Message"]["ShipStaticData"]["Destination"] = true;
  f["Message"]["ShipStaticData"]["CallSign"] = true; f["Message"]["ShipStaticData"]["Dimension"] = true;
  JsonDocument d;
  if (deserializeJson(d, payload, len, DeserializationOption::Filter(f))) return;
  const char* type = d["MessageType"] | "";
  JsonObject md = d["MetaData"];
  uint32_t mmsi = md["MMSI"] | 0;
  if (!mmsi) return;
  sMsgs = sMsgs + 1;
  xSemaphoreTake(sMux, portMAX_DELAY);
  Ship* s = findOrAdd(mmsi);
  s->seen = millis();
  const char* nm = md["ShipName"] | "";
  if (nm[0]) cleanText(s->name, sizeof(s->name), nm);
  JsonObject m = d["Message"][type];
  if (!strcmp(type, "ShipStaticData")){
    s->type = m["Type"] | 0;
    s->kind = kindOf(s->type);
    cleanText(s->dest, sizeof(s->dest), m["Destination"] | "");
    cleanText(s->cs, sizeof(s->cs), m["CallSign"] | "");
    s->len = (m["Dimension"]["A"] | 0) + (m["Dimension"]["B"] | 0);
  } else if (strstr(type, "PositionReport")){
    float la = md["latitude"] | 999.0f, lo = md["longitude"] | 999.0f;
    if (la > 90 || lo > 180) { xSemaphoreGive(sMux); return; }
    if (s->lat < 900 && (fabsf(s->lat - la) > 1e-4f || fabsf(s->lon - lo) > 1e-4f)){   // traine : positions precedentes
      for (int t = SHIP_TRAIL - 1; t > 0; t--){ s->tLat[t] = s->tLat[t - 1]; s->tLon[t] = s->tLon[t - 1]; }
      s->tLat[0] = s->lat; s->tLon[0] = s->lon;
      if (s->trailN < SHIP_TRAIL) s->trailN++;
    }
    s->lat = la; s->lon = lo;
    float sog = m["Sog"] | 0.0f, cog = m["Cog"] | 360.0f;
    int hdg = m["TrueHeading"] | 511;
    s->sog = sog > 102 ? 0 : sog;
    s->cog = cog >= 360 ? -1 : cog;
    s->hdg = hdg >= 360 ? -1 : hdg;
    if (!m["NavigationalStatus"].isNull()) s->nav = m["NavigationalStatus"] | 15;
    else s->nav = 15;                                // classe B : pas d'etat de navigation
    s->distKm = distKm(sLat, sLon, la, lo);
  }
  xSemaphoreGive(sMux);
}

static void subscribe(){
  int r = sRadius;
  double dLat = r / 111.0 * 1.25, dLon = r / (111.0 * cos(sLat * PI / 180.0)) * 1.25;   // rectangle un peu plus grand que l'ecran
  char b[300];
  snprintf(b, sizeof(b),
    "{\"APIKey\":\"%s\",\"BoundingBoxes\":[[[%.4f,%.4f],[%.4f,%.4f]]],"
    "\"FilterMessageTypes\":[\"PositionReport\",\"StandardClassBPositionReport\",\"ExtendedClassBPositionReport\",\"ShipStaticData\"]}",
    sKey.c_str(), sLat - dLat, sLon - dLon, sLat + dLat, sLon + dLon);
  ws.sendTXT(b);
  sRadiusSub = r;
  Serial.printf("[ais] abonnement : rayon %d km autour de %.4f, %.4f\n", r, sLat, sLon);
}

static void onEvent(WStype_t type, uint8_t* payload, size_t len){
  switch (type){
    case WStype_CONNECTED:    strlcpy(sStatus, "connecte, attente des bateaux...", sizeof(sStatus)); subscribe(); break;
    case WStype_DISCONNECTED: strlcpy(sStatus, "flux AIS coupe, reconnexion...", sizeof(sStatus)); break;
    case WStype_TEXT:         onText((const char*)payload, len); if (sMsgs) strlcpy(sStatus, "", sizeof(sStatus)); break;
    case WStype_ERROR:        Serial.println("[ais] erreur WebSocket"); break;
    default: break;
  }
}

void shipsBegin(double lat, double lon, int radiusKm){
  sLat = lat; sLon = lon; sRadius = radiusKm;
  sMux = xSemaphoreCreateMutex();
  Preferences p; p.begin("ais", false); sKey = p.getString("key", ""); p.end();
  sKey.trim();
  if (!shipsHasKey()){ strlcpy(sStatus, "cle AISStream manquante (ICE INSTALLER)", sizeof(sStatus)); return; }
  ws.beginSSL("stream.aisstream.io", 443, "/v0/stream");
  ws.onEvent(onEvent);
  ws.setReconnectInterval(10000);
  strlcpy(sStatus, "connexion au flux AIS...", sizeof(sStatus));
  sStarted = true;
}

void shipsLoop(){
  if (!sStarted) return;
  if (WiFi.status() != WL_CONNECTED){ strlcpy(sStatus, "pas de WiFi", sizeof(sStatus)); return; }
  ws.loop();
  if (ws.isConnected() && sRadiusSub != sRadius) subscribe();   // portee changee : nouveau rectangle
}

void shipsSetRadius(int r){ sRadius = r; }

void shipsSnapshot(){
  if (!sMux) return;
  xSemaphoreTake(sMux, portMAX_DELAY);
  uint32_t now = millis();
  int k = 0;
  for (int i = 0; i < sN; i++){                    // oublie les bateaux muets
    if (now - sTab[i].seen > SHIP_TTL) continue;
    if (k != i) sTab[k] = sTab[i];
    k++;
  }
  sN = k;
  int n = 0;
  for (int i = 0; i < sN; i++){                    // seulement ceux dont on a une position, tries par distance
    if (sTab[i].lat > 900) continue;
    int pos = n;
    while (pos > 0 && gShips[pos - 1].distKm > sTab[i].distKm){ gShips[pos] = gShips[pos - 1]; pos--; }
    gShips[pos] = sTab[i];
    n++;
  }
  gShipN = n;
  xSemaphoreGive(sMux);
}
