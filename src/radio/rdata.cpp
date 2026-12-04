// ============================================================================
//  rdata.cpp
// ============================================================================
#include "rdata.h"
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <math.h>
#include <time.h>
#include "esp32/rom/miniz.h"   // inflate en ROM (reponses gzip de SondeHub)

HfData    gHf;
TropoData gTropo;
AdsbData  gAdsb;
SondeData gSondes;
IssData   gIss;
SolarData gSolar;
uint8_t* gSdoImg = nullptr;
int gSdoView = -1;
uint32_t gSdoTime = 0;

static bool httpsGet(const String& url, String& out){
  if (WiFi.status() != WL_CONNECTED) return false;
  WiFiClientSecure client;
  client.setInsecure();
  HTTPClient http;
  if (!http.begin(client, url)) return false;
  http.setTimeout(8000);
  int rc = http.GET();
  if (rc == 200) out = http.getString();
  http.end();
  if (rc == 200) Serial.printf("[radio] %s -> %d (%u o)\n", url.substring(8, 40).c_str(), rc, out.length());
  else Serial.printf("[radio] %s -> %d, %u Ko libres (bloc max %u Ko)\n", url.substring(8, 40).c_str(), rc,
                     ESP.getFreeHeap() / 1024, heap_caps_get_largest_free_block(MALLOC_CAP_8BIT) / 1024);
  return rc == 200;
}

// ---- hamqsl (XML) -------------------------------------------------------------------
static String tagValue(const String& x, const char* tag){
  String open = String("<") + tag + ">", close = String("</") + tag + ">";
  int a = x.indexOf(open);
  if (a < 0) return "";
  a += open.length();
  int b = x.indexOf(close, a);
  if (b < 0) return "";
  String v = x.substring(a, b);
  v.trim();
  return v;
}

// texte apres une cle d'attributs, jusqu'au '<' suivant
static String attrValue(const String& x, const String& key){
  int a = x.indexOf(key);
  if (a < 0) return "";
  a += key.length();
  int b = x.indexOf('<', a);
  if (b < 0) return "";
  String v = x.substring(a, b);
  v.trim();
  return v;
}

static int8_t bandQ(const String& s){
  if (s == "Good") return 2;
  if (s == "Fair") return 1;
  if (s == "Poor") return 0;
  return -1;
}

static void copyTo(char* dst, size_t n, const String& s){
  strncpy(dst, s.c_str(), n - 1); dst[n - 1] = 0;
}

bool hfFetch(){
  String x;
  if (!httpsGet("https://www.hamqsl.com/solarxml.php", x) || x.indexOf("<solardata>") < 0) return false;
  HfData& h = gHf;
  h.sfi       = tagValue(x, "solarflux").toInt();
  h.sunspots  = tagValue(x, "sunspots").toInt();
  h.aIndex    = tagValue(x, "aindex").toInt();
  h.kIndex    = tagValue(x, "kindex").toInt();
  h.protons   = tagValue(x, "protonflux").toInt();
  h.solarWind = tagValue(x, "solarwind").toFloat();
  String mf   = tagValue(x, "magneticfield");
  h.magField  = mf.length() ? mf.toFloat() : -999;
  h.aurora    = tagValue(x, "aurora").toInt();
  h.auroraLat = tagValue(x, "latdegree").toFloat();
  copyTo(h.xray,    sizeof(h.xray),    tagValue(x, "xray"));
  copyTo(h.geomag,  sizeof(h.geomag),  tagValue(x, "geomagfield"));
  copyTo(h.noise,   sizeof(h.noise),   tagValue(x, "signalnoise"));
  copyTo(h.updated, sizeof(h.updated), tagValue(x, "updated"));
  static const char* BANDS[4] = {"80m-40m", "30m-20m", "17m-15m", "12m-10m"};
  for (int i = 0; i < 4; i++){
    h.bandDay[i]   = bandQ(attrValue(x, String("name=\"") + BANDS[i] + "\" time=\"day\">"));
    h.bandNight[i] = bandQ(attrValue(x, String("name=\"") + BANDS[i] + "\" time=\"night\">"));
  }
  copyTo(h.vhfAurora, sizeof(h.vhfAurora), attrValue(x, "name=\"vhf-aurora\" location=\"northern_hemi\">"));
  copyTo(h.esEurope,  sizeof(h.esEurope),  attrValue(x, "location=\"europe\">"));
  copyTo(h.es6m,      sizeof(h.es6m),      attrValue(x, "location=\"europe_6m\">"));
  copyTo(h.es4m,      sizeof(h.es4m),      attrValue(x, "location=\"europe_4m\">"));
  h.valid = true;
  h.lastUpdate = millis();
  Serial.printf("[radio] HF : SFI %d, SSN %d, A %d, K %d, X %s\n", h.sfi, h.sunspots, h.aIndex, h.kIndex, h.xray);
  return true;
}

// ---- tropo : refractivite --------------------------------------------------------------
// N = 77,6 / T x (P + 4810 e / T)   (T en K, P et e en hPa)
static float refractivity(float tC, float rh, float pHpa){
  float T  = tC + 273.15f;
  float es = 6.112f * expf(17.67f * tC / (tC + 243.5f));   // pression de vapeur saturante
  float e  = rh / 100.0f * es;
  return 77.6f / T * (pHpa + 4810.0f * e / T);
}

int tropoLevel(float g){
  if (g > 0)       return 0;
  if (g >= -79)    return 1;
  if (g >= -157)   return 2;
  return 3;
}

const char* tropoText(float g){
  switch (tropoLevel(g)){
    case 0:  return "sous-réfraction";
    case 1:  return "normale";
    case 2:  return "super-réfraction";
    default: return "CONDUIT (ducting)";
  }
}

bool tropoFetch(double lat, double lon){
  char url[520];
  snprintf(url, sizeof(url),
    "https://api.open-meteo.com/v1/forecast?latitude=%.4f&longitude=%.4f"
    "&hourly=temperature_2m,relative_humidity_2m,surface_pressure,"
    "temperature_925hPa,relative_humidity_925hPa,geopotential_height_925hPa,"
    "temperature_850hPa,relative_humidity_850hPa,geopotential_height_850hPa"
    "&forecast_hours=13&timezone=auto", lat, lon);
  String body;
  if (!httpsGet(url, body)) return false;
  JsonDocument d;
  if (deserializeJson(d, body)) return false;
  JsonObject hr = d["hourly"];
  JsonArray t2 = hr["temperature_2m"], r2 = hr["relative_humidity_2m"], ps = hr["surface_pressure"];
  JsonArray t9 = hr["temperature_925hPa"], r9 = hr["relative_humidity_925hPa"], h9 = hr["geopotential_height_925hPa"];
  JsonArray t8 = hr["temperature_850hPa"], r8 = hr["relative_humidity_850hPa"], h8 = hr["geopotential_height_850hPa"];
  int n = min((int)t2.size(), 13);
  if (n == 0) return false;
  TropoData& tr = gTropo;
  tr.elev = d["elevation"] | 0.0f;
  const char* t0 = hr["time"][0] | "";
  tr.hour0 = strlen(t0) >= 13 ? atoi(t0 + 11) : 0;
  tr.nTrend = 0;
  for (int i = 0; i < n; i++){
    float nS = refractivity(t2[i] | 0.0f, r2[i] | 0.0f, ps[i] | 1013.0f);
    float n9 = refractivity(t9[i] | 0.0f, r9[i] | 0.0f, 925.0f);
    float dh = ((h9[i] | 800.0f) - tr.elev) / 1000.0f;
    float g = dh > 0.05f ? (n9 - nS) / dh : 0;
    tr.trend[tr.nTrend++] = g;
    if (i == 0){
      float n8 = refractivity(t8[i] | 0.0f, r8[i] | 0.0f, 850.0f);
      tr.nSurf = nS; tr.n925 = n9; tr.n850 = n8;
      tr.g1 = g;
      float dh2 = ((h8[i] | 1500.0f) - (h9[i] | 800.0f)) / 1000.0f;
      tr.g2 = dh2 > 0.05f ? (n8 - n9) / dh2 : 0;
      tr.tSurf = t2[i] | 0.0f; tr.t925 = t9[i] | 0.0f; tr.t850 = t8[i] | 0.0f;
      tr.h925 = h9[i] | 0.0f;  tr.h850 = h8[i] | 0.0f;
    }
  }
  tr.valid = true;
  tr.lastUpdate = millis();
  Serial.printf("[radio] tropo : N sol %.0f, 925 %.0f, gradient %.0f N/km (%s)\n",
                tr.nSurf, tr.n925, tr.g1, tropoText(tr.g1));
  return true;
}

// ---- avions (adsb.lol) ----------------------------------------------------------------------
bool adsbFetch(double lat, double lon, int rangeKm){
  if (WiFi.status() != WL_CONNECTED) return false;
  int rangeNm = (int)ceilf(rangeKm / 1.852f);       // l'API attend des milles nautiques
  char url[120];
  snprintf(url, sizeof(url), "https://api.adsb.lol/v2/lat/%.4f/lon/%.4f/dist/%d", lat, lon, rangeNm);
  WiFiClientSecure client;
  client.setInsecure();
  HTTPClient http;                         // adsb.lol exige HTTP/1.1 (HTTP/1.0 -> 426)
  if (!http.begin(client, url)) return false;
  http.setTimeout(8000);
  int rc = http.GET();
  if (rc != 200){ http.end(); Serial.printf("[radio] adsb -> %d\n", rc); return false; }
  String body = http.getString();          // gere l'envoi par morceaux (chunked)
  http.end();

  JsonDocument filter;
  JsonObject f = filter["ac"][0].to<JsonObject>();
  for (const char* k : {"flight", "r", "t", "alt_baro", "gs", "track", "dst", "dir"}) f[k] = true;
  JsonDocument d;
  DeserializationError err = deserializeJson(d, body, DeserializationOption::Filter(filter));
  body = String();                         // libere la reponse brute
  if (err){ Serial.printf("[radio] adsb JSON : %s\n", err.c_str()); return false; }

  AdsbData& a = gAdsb;
  JsonArray ac = d["ac"];
  a.total = ac.size();
  a.n = 0;
  for (JsonObject o : ac){
    if (o["dst"].isNull()) continue;
    Plane p;
    copyTo(p.flight, sizeof(p.flight), String((const char*)(o["flight"] | "")));
    String fl = p.flight; fl.trim(); copyTo(p.flight, sizeof(p.flight), fl);
    copyTo(p.reg,  sizeof(p.reg),  String((const char*)(o["r"] | "")));
    copyTo(p.type, sizeof(p.type), String((const char*)(o["t"] | "")));
    p.ground = o["alt_baro"].is<const char*>();             // "ground"
    p.altFt  = p.ground ? 0 : (int)(o["alt_baro"] | 0);
    p.gs     = o["gs"] | 0.0f;
    p.track  = o["track"] | -1.0f;
    p.dist   = (o["dst"] | 0.0f) * 1.852f;               // milles nautiques -> km
    p.dir    = o["dir"] | 0.0f;
    // garde les 24 plus proches (insertion triee)
    int pos = a.n;
    while (pos > 0 && a.p[pos - 1].dist > p.dist) pos--;
    if (pos >= 24) continue;
    int last = min(a.n, 23);
    for (int k = last; k > pos; k--) a.p[k] = a.p[k - 1];
    a.p[pos] = p;
    if (a.n < 24) a.n++;
  }
  a.valid = true;
  a.lastUpdate = millis();
  Serial.printf("[radio] avions : %d dans %d km\n", a.total, rangeKm);
  return true;
}

const char* bandText(int8_t q){
  switch (q){ case 2: return "BONNE"; case 1: return "MOYENNE"; case 0: return "MAUVAISE"; default: return "--"; }
}

const char* vhfText(const char* s){
  if (!s || !*s) return "--";
  if (strcmp(s, "Band Closed") == 0) return "fermée";
  return s;                                // ex. "50MHz ES" : ouverture signalee
}

// ---- radiosondes (SondeHub) --------------------------------------------------------------
static const double R_EARTH = 6371.0;

static void distBearing(double lat1, double lon1, double lat2, double lon2, float& km, float& deg){
  double p1 = lat1 * DEG_TO_RAD, p2 = lat2 * DEG_TO_RAD, dl = (lon2 - lon1) * DEG_TO_RAD;
  double a = sin((p2 - p1) / 2) * sin((p2 - p1) / 2) + cos(p1) * cos(p2) * sin(dl / 2) * sin(dl / 2);
  km = (float)(2 * R_EARTH * atan2(sqrt(a), sqrt(1 - a)));
  double y = sin(dl) * cos(p2), x = cos(p1) * sin(p2) - sin(p1) * cos(p2) * cos(dl);
  deg = (float)fmod(atan2(y, x) * RAD_TO_DEG + 360.0, 360.0);
}

static void destination(double lat, double lon, double km, double brgDeg, float& outLat, float& outLon){
  double d = km / R_EARTH, b = brgDeg * DEG_TO_RAD, p1 = lat * DEG_TO_RAD, l1 = lon * DEG_TO_RAD;
  double p2 = asin(sin(p1) * cos(d) + cos(p1) * sin(d) * cos(b));
  double l2 = l1 + atan2(sin(b) * sin(d) * cos(p1), cos(d) - sin(p1) * sin(p2));
  outLat = (float)(p2 * RAD_TO_DEG); outLon = (float)(l2 * RAD_TO_DEG);
}

// "2026-11-27T05:36:02.000000Z" -> temps unix UTC
static time_t parseIsoUtc(const char* s){
  int Y, M, D, h, m, sec;
  if (!s || sscanf(s, "%d-%d-%dT%d:%d:%d", &Y, &M, &D, &h, &m, &sec) != 6) return 0;
  Y -= M <= 2; int era = Y / 400; unsigned yoe = Y - era * 400;
  unsigned doy = (153 * (M + (M > 2 ? -3 : 9)) + 2) / 5 + D - 1;
  unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  long days = era * 146097L + (long)doe - 719468L;
  return (time_t)(days * 86400L + h * 3600L + m * 60L + sec);
}

// decompresse une reponse gzip (en-tete gzip + deflate brut)
static bool gunzip(const uint8_t* in, size_t n, String& out){
  if (n < 18 || in[0] != 0x1f || in[1] != 0x8b || in[2] != 8) return false;
  size_t pos = 10; uint8_t flg = in[3];
  if (flg & 4){ pos += 2 + (in[pos] | (in[pos + 1] << 8)); }
  if (flg & 8){ while (pos < n && in[pos]) pos++; pos++; }
  if (flg & 16){ while (pos < n && in[pos]) pos++; pos++; }
  if (flg & 2) pos += 2;
  uint32_t isize = in[n - 4] | (in[n - 3] << 8) | (in[n - 2] << 16) | ((uint32_t)in[n - 1] << 24);
  if (pos >= n - 8 || isize == 0 || isize > 60000) return false;
  char* buf = (char*)malloc(isize + 1);
  if (!buf) return false;
  size_t r = tinfl_decompress_mem_to_mem(buf, isize, in + pos, n - 8 - pos, 0);
  bool ok = r == isize;
  if (ok){ buf[isize] = 0; out = buf; }
  free(buf);
  return ok;
}

// predictions d'atterrissage pour quelques sondes (reponse toujours en gzip)
static void fetchPredictions(SondeData& sd, double homeLat, double homeLon){
  String ids;
  for (int i = 0; i < sd.n && i < 3; i++){ if (ids.length()) ids += ","; ids += sd.s[i].serial; }
  if (!ids.length()) return;
  WiFiClientSecure client; client.setInsecure();
  HTTPClient http;
  if (!http.begin(client, "https://api.v2.sondehub.org/predictions?vehicles=" + ids)) return;
  http.setTimeout(8000);
  int rc = http.GET();
  int len = http.getSize();
  if (rc != 200 || len <= 0 || len > 40000){ http.end(); Serial.printf("[radio] prediction -> %d (%d o)\n", rc, len); return; }
  uint8_t* raw = (uint8_t*)malloc(len);
  if (!raw){ http.end(); return; }
  int got = http.getStream().readBytes(raw, len);
  http.end();
  String json;
  bool ok = got == len && gunzip(raw, len, json);
  if (!ok && got == len && raw[0] == '['){ json = String((const char*)raw).substring(0, len); ok = true; }   // deja en clair
  free(raw);
  if (!ok){ Serial.println("[radio] prediction : decompression impossible"); return; }
  JsonDocument d;
  if (deserializeJson(d, json)) return;
  for (JsonObject e : d.as<JsonArray>()){
    const char* v = e["vehicle"] | "";
    JsonDocument t;
    if (deserializeJson(t, (const char*)(e["data"] | "[]"))) continue;   // trajectoire (texte JSON)
    JsonArray tr = t.as<JsonArray>();
    if (!tr.size()) continue;
    JsonObject last = tr[tr.size() - 1];
    for (int i = 0; i < sd.n; i++){
      Sonde& s = sd.s[i];
      if (strcmp(s.serial, v) != 0) continue;
      s.hasLand = true; s.landEstimated = false;
      s.landLat = last["lat"] | 0.0f; s.landLon = last["lon"] | 0.0f;
      s.landTime = last["time"] | 0;
      distBearing(homeLat, homeLon, s.landLat, s.landLon, s.landDist, s.landDir);
    }
  }
  Serial.printf("[radio] predictions SondeHub : %s\n", ids.c_str());
}

bool sondesFetch(double lat, double lon, int rangeKm){
  char url[160];
  snprintf(url, sizeof(url), "https://api.v2.sondehub.org/sondes?lat=%.4f&lon=%.4f&distance=%ld&last=10800",
           lat, lon, (long)rangeKm * 1000L);
  String body;
  if (!httpsGet(url, body)) return false;
  JsonDocument d;
  if (deserializeJson(d, body)) return false;
  body = String();
  SondeData& sd = gSondes;
  sd.n = 0;
  time_t now = time(nullptr);
  for (JsonPair kv : d.as<JsonObject>()){
    JsonObject o = kv.value();
    Sonde s = {};
    copyTo(s.serial, sizeof(s.serial), String(kv.key().c_str()));
    const char* st = o["subtype"] | (const char*)nullptr;
    if (!st) st = o["type"] | "";
    copyTo(s.type, sizeof(s.type), String(st));
    s.freq = o["frequency"] | 0.0f;
    s.lat = o["lat"] | 0.0f;  s.lon = o["lon"] | 0.0f;  s.alt = o["alt"] | 0.0f;
    s.vz = o["vel_v"] | 0.0f; s.vh = o["vel_h"] | 0.0f; s.heading = o["heading"] | 0.0f;
    time_t t = parseIsoUtc(o["datetime"] | "");
    s.ageS = (t && now > t) ? (uint32_t)(now - t) : 0;
    distBearing(lat, lon, s.lat, s.lon, s.dist, s.dir);
    // estimation simple tant qu'il n'y a pas de prediction : chute a vitesse constante
    if (s.vz < -1.0f && s.alt > 0){
      float tSec = s.alt / -s.vz;
      destination(s.lat, s.lon, s.vh * tSec / 1000.0, s.heading, s.landLat, s.landLon);
      distBearing(lat, lon, s.landLat, s.landLon, s.landDist, s.landDir);
      s.landEstimated = true;
    }
    int pos = sd.n;
    while (pos > 0 && sd.s[pos - 1].dist > s.dist) pos--;
    if (pos >= 10) continue;
    for (int k = min(sd.n, 9); k > pos; k--) sd.s[k] = sd.s[k - 1];
    sd.s[pos] = s;
    if (sd.n < 10) sd.n++;
  }
  if (sd.n) fetchPredictions(sd, lat, lon);
  sd.valid = true;
  sd.lastUpdate = millis();
  Serial.printf("[radio] sondes : %d dans %d km\n", sd.n, rangeKm);
  return true;
}


// ---- ISS ---------------------------------------------------------------------------------

// TLE : 3 lignes (nom, ligne 1, ligne 2)
static bool parseTle(const String& t, IssData& d){
  int a = t.indexOf("\n1 "), b = t.indexOf("\n2 ");
  if (a < 0 || b < 0) return false;
  String l1 = t.substring(a + 1, t.indexOf('\n', a + 1)), l2 = t.substring(b + 1, t.indexOf('\n', b + 1));
  l1.trim(); l2.trim();
  if (l1.length() < 69 || l2.length() < 69) return false;
  strlcpy(d.l1, l1.c_str(), sizeof(d.l1)); strlcpy(d.l2, l2.c_str(), sizeof(d.l2));
  return true;
}

bool issTleFetch(){
  String t;
  bool ok = httpsGet("https://live.ariss.org/iss.txt", t) && parseTle("\n" + t, gIss);
  if (!ok) ok = httpsGet("https://celestrak.org/NORAD/elements/gp.php?CATNR=25544&FORMAT=TLE", t) && parseTle("\n" + t, gIss);
  if (ok){ gIss.tleOk = true; gIss.tleTime = millis(); }
  Serial.printf("[radio] ISS : TLE %s\n", ok ? "OK" : "indisponible");
  return ok;
}

// rapports AMSAT : [{"name":..,"reported_time":"2026-11-28T16:06:00Z","callsign":..,"report":"Heard",..}]
static bool amsat(const char* name, int hours, int& heard, int& notHeard, uint32_t& last){
  String body;
  String url = String("https://status.amsat.org/api/v1/sat_info.php?name=") + name + "&hours=" + hours;
  if (!httpsGet(url, body)) return false;
  JsonDocument f; f[0]["reported_time"] = true; f[0]["report"] = true;   // seulement ces champs
  JsonDocument doc;
  if (deserializeJson(doc, body, DeserializationOption::Filter(f))) return false;
  heard = notHeard = 0; last = 0;
  for (JsonObject r : doc.as<JsonArray>()){
    const char* rep = r["report"] | "";
    if (!strcmp(rep, "Heard") || !strcmp(rep, "Crew Active")){
      heard++;
      uint32_t t = parseIsoUtc(r["reported_time"] | "");
      if (t > last) last = t;
    } else if (!strcmp(rep, "Not Heard")) notHeard++;
  }
  return true;
}

bool issStatusFetch(){
  IssData tmp = gIss;
  bool a = amsat("ISS_%5BSSTV%5D", 48, tmp.sstvHeard, tmp.sstvNot, tmp.sstvLast);
  bool b = amsat("ISS_%5BFM%5D", 6, tmp.fmHeard, tmp.fmNot, tmp.fmLast);
  if (!a && !b) return false;
  gIss.sstvHeard = tmp.sstvHeard; gIss.sstvNot = tmp.sstvNot; gIss.sstvLast = tmp.sstvLast;
  gIss.fmHeard = tmp.fmHeard; gIss.fmNot = tmp.fmNot; gIss.fmLast = tmp.fmLast;
  gIss.statusOk = true; gIss.lastUpdate = millis();
  Serial.printf("[radio] ISS : SSTV %d entendu(s) / %d non (48 h), FM %d / %d (6 h)\n",
                tmp.sstvHeard, tmp.sstvNot, tmp.fmHeard, tmp.fmNot);
  return true;
}


// ---- Soleil : NOAA SWPC ---------------------------------------------------------------------
static const char* SWPC = "https://services.swpc.noaa.gov/";
static int8_t scaleOf(JsonVariant v){ const char* t = v | ""; return t[0] >= '0' && t[0] <= '9' ? t[0] - '0' : -1; }
static int probOf(JsonVariant v){ const char* t = v | ""; return t[0] ? atoi(t) : -1; }

// une lecture JSON NOAA : texte et document liberes avant la suivante (une connexion
// HTTPS demande ~40 Ko d'un seul tenant : il ne faut pas garder de gros restes)
// une lecture JSON NOAA, decodee pendant le telechargement (HTTP/1.0 : pas de decoupage
// "chunked") avec un filtre : aucune copie du texte en memoire. Une connexion HTTPS a
// besoin d'un grand bloc libre d'un seul tenant : il ne faut pas morceler la memoire.
template <typename F>
static bool swpcJson(const char* path, JsonDocument& filter, F use){
  if (WiFi.status() != WL_CONNECTED) return false;
  bool ok = false;
  {
    WiFiClientSecure client; client.setInsecure();
    HTTPClient http;
    http.useHTTP10(true);
    if (!http.begin(client, String(SWPC) + path)) return false;
    http.setTimeout(8000);
    int rc = http.GET();
    if (rc == 200){
      JsonDocument doc;
      ok = !deserializeJson(doc, http.getStream(), DeserializationOption::Filter(filter));
      if (ok) use(doc);
    }
    http.end();
    if (!ok) Serial.printf("[radio] NOAA %s -> %d, %u Ko libres (bloc max %u Ko)\n", path, rc,
                           ESP.getFreeHeap() / 1024, heap_caps_get_largest_free_block(MALLOC_CAP_8BIT) / 1024);
  }
  return ok;
}

bool solarFetch(){
  SolarData d = gSolar;
  bool any = false;
  time_t now = time(nullptr);
  { // echelles R / S / G : "0" = actuelles, "1" = previsions du jour
    JsonDocument f; f["0"] = true; f["1"] = true;
    any |= swpcJson("products/noaa-scales.json", f, [&](JsonDocument& doc){
      d.r = scaleOf(doc["0"]["R"]["Scale"]); d.s = scaleOf(doc["0"]["S"]["Scale"]); d.g = scaleOf(doc["0"]["G"]["Scale"]);
      d.rMinor = probOf(doc["1"]["R"]["MinorProb"]); d.rMajor = probOf(doc["1"]["R"]["MajorProb"]);
      d.sProb = probOf(doc["1"]["S"]["Prob"]); d.gToday = scaleOf(doc["1"]["G"]["Scale"]);
    });
  }
  { // Kp : derniere valeur observee, maximum prevu sur les 24 h suivantes
    JsonDocument f; f[0]["kp"] = true; f[0]["observed"] = true; f[0]["time_tag"] = true;
    any |= swpcJson("products/noaa-planetary-k-index-forecast.json", f, [&](JsonDocument& doc){
      float kp = -1, mx = -1;
      for (JsonObject o : doc.as<JsonArray>()){
        float k = o["kp"] | -1.0f;
        if (!strcmp(o["observed"] | "", "observed")) kp = k;
        else {
          time_t t = parseIsoUtc(o["time_tag"] | "");
          if (t >= now - 3 * 3600 && t <= now + 24 * 3600 && k > mx) mx = k;
        }
      }
      d.kp = kp; d.kpMax24 = mx;
    });
  }
  { JsonDocument f; f[0]["current_class"] = true; f[0]["max_class"] = true;
    any |= swpcJson("json/goes/primary/xray-flares-latest.json", f, [&](JsonDocument& doc){
      strlcpy(d.xNow, doc[0]["current_class"] | "--", sizeof(d.xNow));
      strlcpy(d.xMax, doc[0]["max_class"] | "--", sizeof(d.xMax));
    });
  }
  { // eruptions sur 7 jours (12 Ko)
    JsonDocument f; f[0]["max_class"] = true; f[0]["max_time"] = true;
    any |= swpcJson("json/goes/primary/xray-flares-7-day.json", f, [&](JsonDocument& doc){
      d.flC24 = d.flM24 = d.flX24 = d.flC7 = d.flM7 = d.flX7 = 0;
      for (JsonObject o : doc.as<JsonArray>()){
        char c = (o["max_class"] | " ")[0];
        bool day = parseIsoUtc(o["max_time"] | "") > now - 24 * 3600;
        if (c == 'C'){ d.flC7++; if (day) d.flC24++; }
        else if (c == 'M'){ d.flM7++; if (day) d.flM24++; }
        else if (c == 'X'){ d.flX7++; if (day) d.flX24++; }
      }
    });
  }
  { JsonDocument f; f[0]["proton_speed"] = true;
    any |= swpcJson("products/summary/solar-wind-speed.json", f, [&](JsonDocument& doc){ d.wind = doc[0]["proton_speed"] | -1; }); }
  { JsonDocument f; f[0]["bz_gsm"] = true; f[0]["bt"] = true;
    any |= swpcJson("products/summary/solar-wind-mag-field.json", f, [&](JsonDocument& doc){ d.bz = doc[0]["bz_gsm"] | -999; d.bt = doc[0]["bt"] | -1; }); }
  { JsonDocument f; f[0]["flux"] = true;
    any |= swpcJson("products/summary/10cm-flux.json", f, [&](JsonDocument& doc){ d.f107 = doc[0]["flux"] | -1; }); }
  if (!any) return false;
  d.valid = true; d.lastUpdate = millis();
  gSolar = d;
  Serial.printf("[radio] Soleil : R%d S%d G%d, Kp %.1f (max 24 h %.1f), X %s, eruptions 24 h %dC %dM %dX, vent %d km/s, Bz %d, F10.7 %d, %u Ko libres (bloc max %u Ko)\n",
                d.r, d.s, d.g, d.kp, d.kpMax24, d.xNow, d.flC24, d.flM24, d.flX24, d.wind, d.bz, d.f107,
                ESP.getFreeHeap() / 1024, heap_caps_get_largest_free_block(MALLOC_CAP_8BIT) / 1024);
  return true;
}

// ---- Soleil : images SDO (JPEG 256 px -> 128 px, decodeur JPEG de la ROM) -------------------
// Image gardee en luminosite (1 octet / pixel, 16 Ko), teintee a l'ecran selon la vue.
// Memoire prise seulement quand l'onglet SOLEIL est affiche (sdoAlloc / sdoFree) : une
// connexion HTTPS a besoin de ~100 Ko libres. Le JPEG est decode pendant la lecture.
#include "esp32/rom/tjpgd.h"
bool sdoAlloc(){ if (!gSdoImg) gSdoImg = (uint8_t*)calloc(SDO_PX * SDO_PX, 1); return gSdoImg != nullptr; }
void sdoFree(){ free(gSdoImg); gSdoImg = nullptr; gSdoView = -1; }

struct JpgSrc { WiFiClient* st; int left; uint8_t* out; };
static UINT jpgIn(JDEC* jd, BYTE* buf, UINT n){
  JpgSrc* s = (JpgSrc*)jd->device;
  UINT done = 0; uint32_t t0 = millis();
  while (done < n && s->left > 0 && millis() - t0 < 5000){
    int a = s->st->available();
    if (a <= 0){ delay(2); continue; }
    UINT k = min((UINT)a, n - done);
    if (buf) k = s->st->readBytes(buf + done, k);
    else { for (UINT i = 0; i < k; i++) s->st->read(); }      // octets a sauter
    done += k; s->left -= k;
  }
  return done;
}
static UINT jpgOut(JDEC* jd, void* bmp, JRECT* r){
  JpgSrc* s = (JpgSrc*)jd->device;
  const uint8_t* px = (const uint8_t*)bmp;                // RGB888
  for (int y = r->top; y <= r->bottom; y++)
    for (int x = r->left; x <= r->right; x++, px += 3)
      if (x < SDO_PX && y < SDO_PX){
        int l = (px[0] * 77 + px[1] * 150 + px[2] * 29) >> 8;   // luminosite
        s->out[y * SDO_PX + x] = (uint8_t)min(255, l * 5 / 4);
      }
  return 1;
}

bool sdoFetch(int view){
  static const char* const NAME[SDO_VIEWS] = { "HMIIC", "0193", "0304" };
  if (!gSdoImg || WiFi.status() != WL_CONNECTED) return false;
  WiFiClientSecure client; client.setInsecure();
  HTTPClient http;
  String url = String("https://sdo.gsfc.nasa.gov/assets/img/latest/latest_256_") + NAME[view] + ".jpg";
  if (!http.begin(client, url)) return false;
  http.setTimeout(10000);
  int rc = http.GET();
  int len = http.getSize();
  if (rc != 200 || len <= 0){
    http.end();
    Serial.printf("[radio] SDO %s -> %d, %u Ko libres (bloc max %u Ko)\n", NAME[view], rc,
                  ESP.getFreeHeap() / 1024, heap_caps_get_largest_free_block(MALLOC_CAP_8BIT) / 1024);
    return false;
  }
  bool ok = false;
  int r1 = -1, r2 = -1;
  void* work = malloc(4096);                                 // memoire de travail du decodeur
  if (work){
    JpgSrc src = { http.getStreamPtr(), len, gSdoImg };
    JDEC jd;
    r1 = jd_prepare(&jd, jpgIn, work, 4096, &src);
    if (r1 == JDR_OK) r2 = jd_decomp(&jd, jpgOut, jd.width >= 256 ? 1 : 0);   // 256 px -> 128 px
    ok = r1 == JDR_OK && r2 == JDR_OK;
    free(work);
  }
  if (!ok) Serial.printf("[radio] SDO : decodeur %d / %d\n", r1, r2);
  http.end();
  if (ok){ gSdoView = view; gSdoTime = millis(); }
  Serial.printf("[radio] SDO %s : %d o, %s, %u Ko libres\n", NAME[view], len, ok ? "image OK" : "ECHEC", ESP.getFreeHeap() / 1024);
  return ok;
}
