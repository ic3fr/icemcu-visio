// ============================================================================
//  data.cpp (VSISA)
// ============================================================================
#include "data.h"
#include <SD.h>
#include <ArduinoJson.h>

std::vector<Mode> gModes;
std::vector<Lang> gLangs;
static std::vector<std::pair<String, String>> ui;
static String curLang;

// lit une ligne (sans \r\n) ; faux en fin de fichier
static bool readLine(File& f, String& s){
  s = "";
  if (!f.available()) return false;
  s = f.readStringUntil('\n');
  if (s.endsWith("\r")) s.remove(s.length() - 1);
  return true;
}

bool dataLoadIndex(){
  File f = SD.open(VS_DIR "/sig/index.json");
  if (!f) return false;
  JsonDocument doc;
  DeserializationError e = deserializeJson(doc, f);
  f.close();
  if (e){ Serial.printf("[vsisa] index.json : %s\n", e.c_str()); return false; }
  gModes.clear();
  for (JsonObject o : doc.as<JsonArray>()){
    Mode m;
    m.id = o["id"].as<const char*>();
    m.gi = o["gi"] | 0; m.rps = o["rps"] | 36; m.nvar = o["nvar"] | 1;
    m.f0 = o["f0"] | 0.0f; m.f1 = o["f1"] | 6000.0f; m.scale = o["scale"] | 1.0f;
    m.ref = o["ref"] | "";
    m.name = m.id;
    gModes.push_back(m);
  }
  gLangs.clear();
  File l = SD.open(VS_DIR "/lang/langs.txt");
  String s;
  while (l && readLine(l, s)){
    int a = s.indexOf('\t'), b = s.indexOf('\t', a + 1);
    if (a > 0 && b > a) gLangs.push_back({ s.substring(0, a), s.substring(a + 1, b), s.substring(b + 1) });
  }
  if (l) l.close();
  Serial.printf("[vsisa] %d signaux, %d langues\n", (int)gModes.size(), (int)gLangs.size());
  return !gModes.empty() && !gLangs.empty();
}

int langIndex(const String& code){
  for (int i = 0; i < (int)gLangs.size(); i++) if (gLangs[i].code == code) return i;
  return -1;
}

bool dataLoadLang(const String& code){
  File f = SD.open(String(VS_DIR "/lang/") + code + "/ui.txt");
  if (!f) return false;
  ui.clear();
  String s;
  while (readLine(f, s)){
    int e = s.indexOf('=');
    if (e > 0) ui.push_back({ s.substring(0, e), s.substring(e + 1) });
  }
  f.close();
  File n = SD.open(String(VS_DIR "/lang/") + code + "/names.txt");
  while (n && readLine(n, s)){
    int a = s.indexOf('\t'), b = s.indexOf('\t', a + 1);
    if (a <= 0 || b <= a) continue;
    String id = s.substring(0, a);
    for (auto& m : gModes) if (m.id == id){ m.name = s.substring(a + 1, b); m.shortName = s.substring(b + 1); break; }
  }
  if (n) n.close();
  curLang = code;
  return true;
}

String T(const char* key){
  for (auto& p : ui) if (p.first == key) return p.second;
  return key;
}

String groupName(int gi){
  char k[8]; snprintf(k, sizeof(k), "g%d", gi);
  return T(k);
}

bool dataLoadSheet(const Mode& m, Sheet& sh){
  File f = SD.open(String(VS_DIR "/lang/") + curLang + "/" + m.id + ".txt");
  if (!f) return false;
  sh = Sheet();
  String s;
  while (readLine(f, s)){
    int e = s.indexOf('=');
    if (e <= 0) continue;
    String k = s.substring(0, e), v = s.substring(e + 1);
    if (k == "t") sh.title = v;
    else if (k == "h") sh.how = v;
    else if (k == "l") sh.look = v;
    else if (k == "n") sh.note = v;
    else if (k == "r"){ int t = v.indexOf('\t'); if (t > 0) sh.rows.push_back({ v.substring(0, t), v.substring(t + 1) }); }
  }
  f.close();
  return true;
}
