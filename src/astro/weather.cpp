// ============================================================================
//  weather.cpp  —  Open-Meteo (meteo + rayonnement) et NOAA SWPC (espace)
// ============================================================================
#include "weather.h"
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <time.h>

WeatherData gWeather;
SpaceData   gSpace;

// code WMO -> texte FR
static const char* wmoFR(int c, bool day){
  switch (c){
    case 0:  return day ? "Ciel degage" : "Nuit claire";
    case 1:  return "Plutot clair";
    case 2:  return "Partiellement nuageux";
    case 3:  return "Couvert";
    case 45: case 48: return "Brouillard";
    case 51: case 53: case 55: return "Bruine";
    case 56: case 57: return "Bruine verglacante";
    case 61: case 63: case 65: return "Pluie";
    case 66: case 67: return "Pluie verglacante";
    case 71: case 73: case 75: return "Neige";
    case 77: return "Grains de neige";
    case 80: case 81: case 82: return "Averses";
    case 85: case 86: return "Averses de neige";
    case 95: return "Orage";
    case 96: case 99: return "Orage avec grele";
    default: return "--";
  }
}

const char* noaaScaleFR(int s){
  switch (s){
    case 0: return "aucune";
    case 1: return "mineure";
    case 2: return "moderee";
    case 3: return "forte";
    case 4: return "severe";
    case 5: return "extreme";
    default: return "--";
  }
}

// ---- Open-Meteo ------------------------------------------------------------
bool weatherFetch(double lat, double lon){
  if (WiFi.status() != WL_CONNECTED) return false;

  char url[640];
  snprintf(url, sizeof(url),
    "https://api.open-meteo.com/v1/forecast?latitude=%.4f&longitude=%.4f"
    "&current=temperature_2m,relative_humidity_2m,apparent_temperature,"
    "weather_code,wind_speed_10m,wind_direction_10m,wind_gusts_10m,is_day,"
    "dew_point_2m,pressure_msl,cloud_cover,precipitation,visibility,"
    "uv_index,shortwave_radiation,direct_radiation,diffuse_radiation"
    "&daily=temperature_2m_max,temperature_2m_min,uv_index_max,"
    "sunshine_duration,shortwave_radiation_sum,precipitation_sum,"
    "precipitation_probability_max"
    "&hourly=cloud_cover,temperature_2m,weather_code,wind_speed_10m,is_day"
    "&timezone=auto&forecast_days=2",
    lat, lon);

  WiFiClientSecure client;
  client.setInsecure();                 // pas de verif de certificat (simple)
  HTTPClient http;
  http.useHTTP10(true);                 // pas de reponse "chunked" -> flux JSON propre
  if (!http.begin(client, url)){ Serial.println("[meteo] begin() echoue"); return false; }
  http.setTimeout(8000);
  int rc = http.GET();
  Serial.printf("[meteo] HTTP %d (heap %u)\n", rc, ESP.getFreeHeap());
  if (rc != 200){ http.end(); return false; }

  JsonDocument filter;
  filter["current"] = true;
  JsonObject fd = filter["daily"].to<JsonObject>();
  fd["temperature_2m_max"] = true;
  fd["temperature_2m_min"] = true;
  fd["uv_index_max"] = true;
  fd["sunshine_duration"] = true;
  fd["shortwave_radiation_sum"] = true;
  fd["precipitation_sum"] = true;
  fd["precipitation_probability_max"] = true;
  JsonObject fh = filter["hourly"].to<JsonObject>();
  fh["cloud_cover"] = true;
  fh["temperature_2m"] = true;
  fh["weather_code"] = true;
  fh["wind_speed_10m"] = true;
  fh["is_day"] = true;

  JsonDocument doc;
  DeserializationError err =
    deserializeJson(doc, http.getStream(), DeserializationOption::Filter(filter));
  http.end();
  if (err){ Serial.printf("[meteo] JSON erreur: %s\n", err.c_str()); return false; }

  JsonObject cur = doc["current"];
  WeatherData& w = gWeather;
  w.tempC    = cur["temperature_2m"]       | 0.0f;
  w.feelsC   = cur["apparent_temperature"] | 0.0f;
  w.dewC     = cur["dew_point_2m"]         | 0.0f;
  w.pressure = cur["pressure_msl"]         | 0.0f;
  w.humidity = cur["relative_humidity_2m"] | 0;
  w.windKmh  = cur["wind_speed_10m"]       | 0.0f;
  w.gustKmh  = cur["wind_gusts_10m"]       | 0.0f;
  w.windDir  = cur["wind_direction_10m"]   | 0;
  w.cloud    = cur["cloud_cover"]          | 0;
  w.precip   = cur["precipitation"]        | 0.0f;
  w.visKm    = (cur["visibility"]          | 0.0f) / 1000.0f;
  w.code     = cur["weather_code"]         | 0;
  w.isDay    = (int)(cur["is_day"] | 1) == 1;
  w.uv       = cur["uv_index"]             | 0.0f;
  w.swRad    = cur["shortwave_radiation"]  | 0.0f;
  w.dirRad   = cur["direct_radiation"]     | 0.0f;
  w.difRad   = cur["diffuse_radiation"]    | 0.0f;

  JsonObject dl = doc["daily"];
  w.tMax       = dl["temperature_2m_max"][0]            | 0.0f;
  w.tMin       = dl["temperature_2m_min"][0]            | 0.0f;
  w.uvMax      = dl["uv_index_max"][0]                  | 0.0f;
  w.sunshineH  = (dl["sunshine_duration"][0]            | 0.0f) / 3600.0f;
  w.radSumMJ   = dl["shortwave_radiation_sum"][0]       | 0.0f;
  w.precipSum  = dl["precipitation_sum"][0]             | 0.0f;
  w.precipProb = dl["precipitation_probability_max"][0] | 0;

  JsonObject hr = doc["hourly"];
  JsonArray hc = hr["cloud_cover"], ht = hr["temperature_2m"], hw = hr["weather_code"],
            hv = hr["wind_speed_10m"], hd = hr["is_day"];
  int n = hc.size();
  if (n > 48) n = 48;
  for (int i = 0; i < n; i++){
    w.cloudH[i] = (int8_t)(hc[i] | 0);
    w.tempH[i]  = ht[i] | 0.0f;
    w.codeH[i]  = (uint8_t)(hw[i] | 0);
    w.windH[i]  = (uint8_t)lroundf(hv[i] | 0.0f);
    w.dayH[i]   = (int)(hd[i] | 1) == 1;
  }
  w.cloudN = n;
  time_t now = time(nullptr);
  struct tm l; localtime_r(&now, &l);
  w.fetchYday = l.tm_yday;

  w.descFR = wmoFR(w.code, w.isDay);
  w.valid = true;
  w.lastUpdate = millis();
  Serial.printf("[meteo] OK %.1fC code=%d uv=%.1f ray=%.0fW/m2\n",
                w.tempC, w.code, w.uv, w.swRad);
  return true;
}

// ---- NOAA SWPC (meteo spatiale) -----------------------------------------------
static int jInt(JsonVariantConst v, int def){
  if (v.isNull()) return def;
  if (v.is<const char*>()) return atoi(v.as<const char*>());
  return v.as<int>();
}

bool spaceFetch(){
  if (WiFi.status() != WL_CONNECTED) return false;

  WiFiClientSecure client;
  client.setInsecure();
  HTTPClient http;
  http.setReuse(true);                  // meme hote : une seule poignee de main TLS

  auto get = [&](const char* path, String& out) -> bool {
    String url = String("https://services.swpc.noaa.gov/") + path;
    int rc = -1;
    for (int attempt = 0; attempt < 2 && rc != 200; attempt++){   // 2e essai si raté reseau/DNS
      if (attempt > 0) delay(500);
      if (!http.begin(client, url)) continue;
      http.setTimeout(8000);
      rc = http.GET();
      if (rc == 200) out = http.getString();   // getString gere le "chunked"
      http.end();
    }
    Serial.printf("[espace] %s -> %d (%u o)\n", path, rc, out.length());
    return rc == 200;
  };

  SpaceData& s = gSpace;
  bool any = false;
  String body;
  JsonDocument doc;

  // echelles R / S / G (actuel "0", previsions du jour "1")
  if (get("products/noaa-scales.json", body)){
    JsonDocument f; f["0"] = true; f["1"] = true;
    if (!deserializeJson(doc, body, DeserializationOption::Filter(f))){
      JsonVariantConst c = doc["0"], p = doc["1"];
      s.R = jInt(c["R"]["Scale"], 0);
      s.S = jInt(c["S"]["Scale"], 0);
      s.G = jInt(c["G"]["Scale"], 0);
      s.probR1 = jInt(p["R"]["MinorProb"], -1);
      s.probR3 = jInt(p["R"]["MajorProb"], -1);
      s.probS1 = jInt(p["S"]["Prob"], -1);
      s.gNext  = jInt(p["G"]["Scale"], -1);
      any = true;
    }
  }
  body = "";
  if (get("products/summary/solar-wind-speed.json", body) && !deserializeJson(doc, body)){
    s.windSpeed = jInt(doc[0]["proton_speed"], -1); any = true;
  }
  body = "";
  if (get("products/summary/solar-wind-mag-field.json", body) && !deserializeJson(doc, body)){
    s.bt = jInt(doc[0]["bt"], -999);
    s.bz = jInt(doc[0]["bz_gsm"], -999); any = true;
  }
  body = "";
  if (get("products/summary/10cm-flux.json", body) && !deserializeJson(doc, body)){
    s.flux = jInt(doc[0]["flux"], -1); any = true;
  }
  body = "";
  if (get("products/noaa-planetary-k-index.json", body)){
    JsonDocument f; f[0]["Kp"] = true; f[0]["time_tag"] = true;
    if (!deserializeJson(doc, body, DeserializationOption::Filter(f))){
      JsonArrayConst a = doc.as<JsonArrayConst>();
      if (a.size() > 0){
        JsonVariantConst last = a[a.size() - 1];
        s.kp = last["Kp"] | -1.0f;
        const char* tt = last["time_tag"] | "";
        if (strlen(tt) >= 13) snprintf(s.kpTime, sizeof(s.kpTime), "%.2sh", tt + 11);
        any = true;
      }
    }
  }

  if (any){ s.valid = true; s.lastUpdate = millis(); }
  Serial.printf("[espace] R%d S%d G%d Kp=%.1f vent=%d Bz=%d flux=%d\n",
                s.R, s.S, s.G, s.kp, s.windSpeed, s.bz, s.flux);
  return any;
}

// ---- nebulosite moyenne sur une fenetre --------------------------------------
int weatherCloudAvg(double relFrom, double relTo){
  const WeatherData& w = gWeather;
  if (!w.valid || w.cloudN == 0 || w.fetchYday < 0) return -1;
  time_t now = time(nullptr);
  struct tm l; localtime_r(&now, &l);
  int dayShift = l.tm_yday - w.fetchYday;      // 0 en general, 1 apres minuit
  if (dayShift < 0) dayShift = 1;              // passage d'annee
  int from = (int)floor(relFrom) + 24 * dayShift;
  int to   = (int)floor(relTo)   + 24 * dayShift;
  if (from < 0) from = 0;
  if (to >= w.cloudN) to = w.cloudN - 1;
  if (to < from) return -1;
  int sum = 0;
  for (int i = from; i <= to; i++) sum += w.cloudH[i];
  return sum / (to - from + 1);
}

// ---- index de l'heure en cours dans les donnees horaires ----------------------
int weatherHourIndexNow(){
  const WeatherData& w = gWeather;
  if (!w.valid || w.cloudN == 0 || w.fetchYday < 0) return -1;
  time_t now = time(nullptr);
  struct tm l; localtime_r(&now, &l);
  int dayShift = l.tm_yday - w.fetchYday;
  if (dayShift < 0) dayShift = 1;              // passage d'annee
  int idx = l.tm_hour + 24 * dayShift;
  return idx < w.cloudN ? idx : -1;
}
