// ============================================================================
//  planes.cpp
//
//  La reponse d'adsb.lol peut depasser 100 Ko sur un grand rayon : elle est
//  lue en flux (HTTP/1.1 "chunked" decode a la volee) et filtree par
//  ArduinoJson, sans jamais etre gardee entiere en memoire.
// ============================================================================
#include "planes.h"
#include <WiFi.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <ArduinoJson.h>

Plane gPlanes[MAX_PLANES];
static Plane sNext[MAX_PLANES];          // derniere lecture, en attente de planesCommit()
static int sNextN = 0;
int gPlaneN = 0;
uint32_t gPlanesAt = 0;

double distKm(double lat1, double lon1, double lat2, double lon2){
  double p = PI / 180.0;
  double a = sin((lat2 - lat1) * p / 2), b = sin((lon2 - lon1) * p / 2);
  double h = a * a + cos(lat1 * p) * cos(lat2 * p) * b * b;
  return 12742.0 * asin(sqrt(h));
}

// flux HTTP/1.1 : retire l'encodage "chunked" (taille en hexa, CRLF, donnees, CRLF)
class Dechunk : public Stream {
public:
  Dechunk(Stream& s, bool chunked) : _s(s), _chunked(chunked) {}
  int available() override { return _done ? 0 : 1; }
  int peek() override { if (_pk < 0) _pk = read0(); return _pk; }
  size_t write(uint8_t) override { return 0; }
  int read() override {
    if (_pk >= 0){ int c = _pk; _pk = -1; return c; }
    return read0();
  }
private:
  int _pk = -1;                                 // caractere lu d'avance (peek)
  int read0(){
    if (_done) return -1;
    if (_chunked && _left == 0 && !nextChunk()) return -1;
    int c = rawRead();
    if (c < 0){ _done = true; return -1; }
    if (_chunked) _left--;
    return c;
  }
  int rawRead(){
    uint32_t t0 = millis();
    while (!_s.available()){
      if (millis() - t0 > 6000) return -1;
      delay(1);
    }
    return _s.read();
  }
  bool nextChunk(){
    char line[16]; int n = 0;
    while (true){
      int c = rawRead();
      if (c < 0){ _done = true; return false; }
      if (c == '\n'){
        line[n] = 0;
        if (n == 0) continue;                  // CRLF de fin du bloc precedent
        break;
      }
      if (c != '\r' && n < 15) line[n++] = c;
    }
    _left = strtol(line, nullptr, 16);
    if (_left <= 0){ _done = true; return false; }
    return true;
  }
  Stream& _s;
  bool _chunked, _done = false;
  long _left = 0;
};

static void copyTo(char* dst, size_t n, const char* src){
  strncpy(dst, src ? src : "", n - 1);
  dst[n - 1] = 0;
  for (int i = strlen(dst) - 1; i >= 0 && dst[i] == ' '; i--) dst[i] = 0;   // espaces de fin
}

// ---- genre d'appareil ----------------------------------------------------------------------
// types OACI d'helicopteres et d'avions militaires courants (quand la categorie manque)
static const char* const HELI_T[] = { "EC2", "EC3", "EC4", "EC1", "H12", "H13", "H14", "H15", "H16", "H17",
  "H22", "AS3", "AS5", "AS6", "R22", "R44", "R66", "B06", "B407", "B412", "B429", "B47", "A109", "A119",
  "A139", "A169", "A189", "AW", "S76", "S92", "NH90", "EH10", "MI8", "UH1", "H60", "H64", "H47", "EXPL",
  "LYNX", "PUMA", "TIGR", "G2CA", "BK17", "EN28", "EN48", "ALO", "GAZL", "SA3", "S330", "SA6" };
// militaires : comparaison exacte (sinon "C17" prendrait aussi le Cessna "C172")
static const char* const MIL_T[] = { "A400", "C130", "C30J", "C17", "C160", "C135", "K35R", "KC39", "E3TF",
  "E3CF", "E2C", "E2D", "P8", "RFAL", "EUFI", "F16", "F15", "F18", "F18S", "F35", "F22", "MIR2", "HAWK",
  "PC21", "TEX2", "AJET", "A10", "B52", "TOR", "GRIF", "M346", "U2", "RC35", "TIGR", "NH90", "H64",
  "H60", "UH1", "H47", "EH10", "LYNX", "PUMA", "ALPH", "E35L" };
static bool typeIn(const char* t, const char* const* list, int n, bool prefix){
  if (!t[0]) return false;
  for (int i = 0; i < n; i++)
    if (prefix ? !strncmp(t, list[i], strlen(list[i])) : !strcmp(t, list[i])) return true;
  return false;
}
static void classify(Plane& p, const char* cat, int dbFlags){
  p.kind = K_JET;
  if (cat[0] == 'A'){
    if (cat[1] == '1' || cat[1] == '2') p.kind = K_LIGHT;    // leger / petit
    else if (cat[1] == '7') p.kind = K_HELI;                  // giravion
  } else if (cat[0] == 'B'){
    if (cat[1] == '1') p.kind = K_GLIDER;                     // planeur
    else if (cat[1] == '2') p.kind = K_BALLOON;               // ballon a air chaud, dirigeable
    else if (cat[1] == '4') p.kind = K_LIGHT;                 // ULM
    else if (cat[1] == '6') p.kind = K_DRONE;                 // drone
  }
  if (p.kind == K_JET && typeIn(p.type, HELI_T, sizeof(HELI_T) / sizeof(HELI_T[0]), true)) p.kind = K_HELI;
  p.mil = (dbFlags & 1) || typeIn(p.type, MIL_T, sizeof(MIL_T) / sizeof(MIL_T[0]), false);
}

static bool fetchUrl(const char* url, double lat, double lon, int radiusKm);

bool planesFetch(double lat, double lon, int radiusKm){
  if (WiFi.status() != WL_CONNECTED) return false;
  int nm = constrain((int)ceilf(radiusKm / 1.852f), 1, 250);
  char url[120];
  snprintf(url, sizeof(url), "https://api.adsb.lol/v2/lat/%.4f/lon/%.4f/dist/%d", lat, lon, nm);
  return fetchUrl(url, lat, lon, radiusKm);
}

// suivi d'un seul avion (page plein ecran) : meme format de reponse, un seul element
bool planesFetchHex(const char* hex, double lat, double lon){
  if (WiFi.status() != WL_CONNECTED || !hex[0]) return false;
  char url[80];
  snprintf(url, sizeof(url), "https://api.adsb.lol/v2/hex/%s", hex[0] == '~' ? hex + 1 : hex);
  return fetchUrl(url, lat, lon, 0);
}

static bool fetchUrl(const char* url, double lat, double lon, int radiusKm){
  uint32_t t0 = millis();
  WiFiClientSecure client;
  client.setInsecure();
  client.setHandshakeTimeout(8);              // secondes (120 par defaut : l'appli semblait figee)
  HTTPClient http;                            // adsb.lol exige HTTP/1.1
  if (!http.begin(client, url)){ Serial.println("[avions] adsb : begin impossible"); return false; }
  http.setConnectTimeout(6000);
  http.setTimeout(8000);
  const char* hdr[] = { "Transfer-Encoding" };
  http.collectHeaders(hdr, 1);
  int rc = http.GET();
  if (rc != 200){
    Serial.printf("[avions] adsb -> %d (%s) en %lu ms, %u Ko libres, bloc %u Ko\n", rc, http.errorToString(rc).c_str(),
                  millis() - t0, ESP.getFreeHeap() / 1024, ESP.getMaxAllocHeap() / 1024);
    http.end(); return false;
  }
  bool chunked = http.header("Transfer-Encoding").indexOf("chunked") >= 0;
  Dechunk in(*http.getStreamPtr(), chunked);

  // lecture avion par avion : la liste entiere (des centaines d'avions a 200 km) ne tient pas
  // en memoire ; on ne garde que les MAX_PLANES plus proches au fil de la lecture
  JsonDocument filter;
  for (const char* k : {"hex", "flight", "r", "t", "alt_baro", "gs", "track", "lat", "lon", "category", "dbFlags", "baro_rate", "squawk"}) filter[k] = true;
  in.setTimeout(6000);
  if (!in.find("\"ac\"") || !in.find("[")){
    http.end(); Serial.println("[avions] adsb : liste \"ac\" introuvable"); return false;
  }

  // nouvelle liste (les plus proches d'abord), mise de cote : planesCommit() la
  // reprend dans la boucle principale (le telechargement tourne dans une tache a part)
  Plane* next = sNext;
  int n = 0, total = 0;
  auto skipWs = [&](){ int c; while ((c = in.peek()) == ' ' || c == '\n' || c == '\r' || c == '\t') in.read(); return c; };
  for (;;){
    int c = skipWs();
    if (c != '{') break;                     // ']' : fin de liste (ou flux coupe)
    JsonDocument od;
    DeserializationError err = deserializeJson(od, in, DeserializationOption::Filter(filter));
    if (err){ Serial.printf("[avions] adsb JSON : %s (apres %d avions)\n", err.c_str(), total); break; }
    if (skipWs() == ',') in.read();          // avion suivant
    JsonObject o = od.as<JsonObject>();
    if (o["lat"].isNull() || o["lon"].isNull()) continue;
    total++;
    Plane p = {};
    copyTo(p.hex, sizeof(p.hex), o["hex"] | "");
    copyTo(p.flight, sizeof(p.flight), o["flight"] | "");
    copyTo(p.type, sizeof(p.type), o["t"] | "");
    copyTo(p.reg, sizeof(p.reg), o["r"] | "");
    p.lat = o["lat"]; p.lon = o["lon"];
    p.ground = o["alt_baro"].is<const char*>();             // "ground"
    p.altFt = p.ground ? 0 : (int)(o["alt_baro"] | 0);
    p.gs = o["gs"] | 0.0f;
    p.track = o["track"] | -1.0f;
    p.vrate = o["baro_rate"] | 0;
    copyTo(p.squawk, sizeof(p.squawk), o["squawk"] | "");
    p.distKm = distKm(lat, lon, p.lat, p.lon);
    classify(p, o["category"] | "", o["dbFlags"] | 0);
    int pos = n;
    while (pos > 0 && next[pos - 1].distKm > p.distKm) pos--;
    if (pos >= MAX_PLANES) continue;
    for (int k = min(n, MAX_PLANES - 1); k > pos; k--) next[k] = next[k - 1];
    next[pos] = p;
    if (n < MAX_PLANES) n++;
  }
  http.end();
  sNextN = n;
  int heli = 0, mil = 0, light = 0, other = 0;
  for (int i = 0; i < n; i++){
    if (next[i].mil) mil++;
    if (next[i].kind == K_HELI) heli++; else if (next[i].kind == K_LIGHT) light++; else if (next[i].kind != K_JET) other++;
  }
  if (radiusKm == 0){ Serial.printf("[avions] suivi %s : %s, %lu ms\n", url + 28, n ? "vu" : "absent", millis() - t0); return n > 0; }
  Serial.printf("[avions] %d avions dans %d km (%d gardes : %d helico, %d militaire, %d leger, %d autre), %u Ko libres, bloc %u Ko, %lu ms\n",
                total, radiusKm, n, heli, mil, light, other, ESP.getFreeHeap() / 1024, ESP.getMaxAllocHeap() / 1024, millis() - t0);
  return true;
}

// remplace la liste affichee par la derniere lecture, en reprenant les traines
void planesCommit(){
  int n = sNextN;
  for (int i = 0; i < n; i++){
    Plane& p = sNext[i];
    p.trailN = 0;
    for (int j = 0; j < gPlaneN; j++){
      Plane& o = gPlanes[j];
      if (strcmp(o.hex, p.hex) != 0) continue;
      bool moved = fabsf(o.lat - p.lat) > 1e-4f || fabsf(o.lon - p.lon) > 1e-4f;
      int k = 0;
      if (moved){ p.tLat[0] = o.lat; p.tLon[0] = o.lon; k = 1; }
      for (int t = 0; t < o.trailN && k < TRAIL_N; t++, k++){ p.tLat[k] = o.tLat[t]; p.tLon[k] = o.tLon[t]; }
      p.trailN = k;
      break;
    }
  }
  memcpy(gPlanes, sNext, sizeof(Plane) * n);
  gPlaneN = n;
  gPlanesAt = millis();
}
