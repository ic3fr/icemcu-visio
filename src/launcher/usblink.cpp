// ============================================================================
//  usblink.cpp
// ============================================================================
#include "usblink.h"
#include "version.h"
#include "sdfw.h"
#include "lui.h"
#include "display.h"
#include "appconfig.h"
#include "state.h"
#include "mirror.h"
#include "btspk.h"
#include <SD.h>
#include <WiFi.h>
#include <Preferences.h>

static String line;
static bool session = false;
static uint32_t tLast = 0;

// pendant une session, le WiFi est coupe : son activite fait perdre des octets a la
// liaison serie rapide (921 600 bauds) ; il est rallume a la fin (BYE ou silence)
static bool wifiPaused = false;
static void wifiPause(){
  if (WiFi.getMode() != WIFI_OFF){ WiFi.disconnect(true); WiFi.mode(WIFI_OFF); wifiPaused = true; }
}
static void wifiResume(){
  if (!wifiPaused) return;
  wifiPaused = false;
  if (cfgHasWifi()){ WiFi.mode(WIFI_STA); WiFi.begin(gCfg.ssid, gCfg.pass); }
}
bool usbSessionActive(){ return session; }

static void reply(const String& s){ Serial.print(s); Serial.print('\n'); }

// lit une ligne terminee par \n (sans bloquer) ; true quand elle est complete
static bool readLine(String& out){
  while (Serial.available()){
    char c = Serial.read();
    if (c == '\r') continue;
    if (c == '\n'){ out = line; line = ""; return true; }
    if (line.length() < 300) line += c;
  }
  return false;
}

// nom de fichier sur : lettres, chiffres, espace . _ - ( ) '
static bool safeName(const String& n){
  if (!n.length() || n.length() > 80 || n.startsWith(".")) return false;
  for (size_t i = 0; i < n.length(); i++){
    char c = n[i];
    if (!(isalnum((unsigned char)c) || strchr(" ._-()'", c))) return false;
  }
  return true;
}
// chemin autorise ?
static bool allowed(const String& p){
  if (p == "/splash.raw") return true;
  String low = p; low.toLowerCase();
  if (low.startsWith("/firmware/") && low.endsWith(".bin")) return safeName(p.substring(10));
  if (low.startsWith("/spectre/") && low.endsWith(".mp3")) return safeName(p.substring(9));
  if (low.startsWith("/vsisa/")){                       // fichiers de l'appli VSISA (3 niveaux au plus)
    String r = p.substring(7);
    int depth = 0;
    for (int a = 0; a <= (int)r.length();){
      int b = r.indexOf('/', a); if (b < 0) b = r.length();
      if (!safeName(r.substring(a, b)) || ++depth > 3) return false;
      a = b + 1;
    }
    return true;
  }
  return false;
}
// tous les fichiers d'un dossier et de ses sous-dossiers (ICE LS /vsisa)
static void listTree(const String& dir, int depth){
  File d = SD.open(dir);
  if (!d) return;
  for (File e = d.openNextFile(); e; e = d.openNextFile()){
    String n = e.name();
    int s = n.lastIndexOf('/'); if (s >= 0) n = n.substring(s + 1);
    String p = dir + "/" + n;
    bool isDir = e.isDirectory();
    uint32_t sz = e.size();
    e.close();
    if (isDir){ if (depth < 3) listTree(p, depth + 1); }
    else reply("F " + p + "\t" + sz);
  }
  d.close();
}

static void listDir(const char* dir){
  if (!SD.exists(dir)) return;
  File d = SD.open(dir);
  if (!d) return;
  for (File e = d.openNextFile(); e; e = d.openNextFile()){
    String n = e.name();
    int s = n.lastIndexOf('/'); if (s >= 0) n = n.substring(s + 1);
    if (!e.isDirectory()) reply(String("F ") + dir + "/" + n + "\t" + (uint32_t)e.size());
    e.close();
  }
  d.close();
}

static void doPut(const String& path, uint32_t size){
  if (!sdOk()){ reply("ERR carte SD absente"); return; }
  if (!allowed(path)){ reply("ERR chemin refuse"); return; }
  if (size > sdFreeBytes()){ reply("ERR carte SD pleine"); return; }
  int slash = path.lastIndexOf('/');
  for (int k = path.indexOf('/', 1); k > 0 && k <= slash; k = path.indexOf('/', k + 1)){   // dossiers manquants
    String dir = path.substring(0, k);
    if (!SD.exists(dir)) SD.mkdir(dir);
  }
  String tmp = path + ".part";
  if (SD.exists(tmp)) SD.remove(tmp);
  File f = SD.open(tmp, FILE_WRITE);
  if (!f){ reply("ERR ecriture impossible"); return; }
  luiShowInstall(path.substring(slash + 1));
  reply("READY");
  static uint8_t buf[4096];
  uint32_t got = 0;
  bool ok = true;
  while (got < size){
    uint32_t want = min((uint32_t)sizeof(buf), size - got), n = 0, t0 = millis();
    while (n < want){                                  // un bloc entier (ou abandon apres 5 s)
      int a = Serial.available();
      if (a > 0){ n += Serial.readBytes(buf + n, min((uint32_t)a, want - n)); t0 = millis(); }
      else if (millis() - t0 > 5000){ ok = false; break; }
      else delay(1);
    }
    if (!ok) break;
    if (f.write(buf, n) != n){ ok = false; break; }
    got += n;
    reply("ACK " + String(got));
    luiInstallProgress(got, size);
    displayTick();
  }
  f.close();
  if (ok){
    if (SD.exists(path)) SD.remove(path);
    ok = SD.rename(tmp, path);
  }
  if (!ok) SD.remove(tmp);
  luiInstallResult(ok, ok ? "recu" : "echec de la reception");
  Serial.printf(ok ? "DONE\n" : "ERR reception interrompue\n");
}

static void handle(const String& cmd){
  tLast = millis();
  if (mirrorHandleLine(cmd)) return;                   // ecran deporte : ICE SCREEN / ICE TOUCH
  if (cmd == "ICE HELLO"){
    session = true;
    wifiPause();
    reply(String("ICE OK ") + APP_VERSION + " " + (uint32_t)(sdOk() ? sdFreeBytes() / (1024 * 1024) : 0));
    luiToast("ICE INSTALLER\nconnecte par USB");
    return;
  }
  if (!cmd.startsWith("ICE ")) return;
  session = true;
  if (cmd == "ICE LS /vsisa"){
    if (sdOk() && SD.exists("/vsisa")) listTree("/vsisa", 1);
    reply("END");
  } else if (cmd == "ICE LS"){
    if (sdOk()){ listDir("/firmware"); listDir("/spectre"); if (SD.exists("/splash.raw")) reply("F /splash.raw\t" + String((uint32_t)SPLASH_BYTES)); }
    reply("END");
  } else if (cmd.startsWith("ICE PUT ")){
    String a = cmd.substring(8);
    int sp = a.lastIndexOf(' ');
    if (sp < 0){ reply("ERR commande"); return; }
    doPut(a.substring(0, sp), (uint32_t)a.substring(sp + 1).toInt());
  } else if (cmd.startsWith("ICE DEL ")){
    String p = cmd.substring(8);
    if (!allowed(p)) reply("ERR chemin refuse");
    else reply(SD.remove(p) ? "OK" : "ERR introuvable");
  } else if (cmd.startsWith("ICE CFG ")){
    String a = cmd.substring(8);
    int sp = a.indexOf(' ');
    String k = sp < 0 ? a : a.substring(0, sp), v = sp < 0 ? "" : a.substring(sp + 1);
    if (k == "city"){ strncpy(gCfg.city, v.c_str(), sizeof(gCfg.city) - 1); gCfg.city[sizeof(gCfg.city) - 1] = 0; }
    else if (k == "lat") gCfg.lat = v.toDouble();
    else if (k == "lon") gCfg.lon = v.toDouble();
    else if (k == "iana"){                                 // fuseau IANA (ex. Europe/Paris) -> POSIX
      const char* px = cfgPosixFromIana(v.c_str());
      if (!px){ reply("ERR fuseau inconnu"); return; }
      strncpy(gCfg.tz, px, sizeof(gCfg.tz) - 1); gCfg.tz[sizeof(gCfg.tz) - 1] = 0;
    }
    else if (k == "aiskey"){                               // cle AISStream (appli AIS), saisie par l'utilisateur
      Preferences pr; pr.begin("ais", false); pr.putString("key", v); pr.end();
      reply("OK"); return;
    }
    else if (k == "bt"){ btEnabledSave(v == "on"); reply("OK"); return; }   // son en Bluetooth (applis)
    else if (k == "tz"){ strncpy(gCfg.tz, v.c_str(), sizeof(gCfg.tz) - 1); gCfg.tz[sizeof(gCfg.tz) - 1] = 0; }
    else { reply("ERR cle inconnue"); return; }
    gCfg.geoPending = false;
    cfgSave();
    reply("OK");
  } else if (cmd.startsWith("ICE RUN ")){                 // lancer une appli (cle d'icone : apps.h)
    reply("OK");
    session = false; wifiPaused = false;
    actPost(ACT_APP, cmd.substring(8));
  } else if (cmd == "ICE BYE"){
    session = false;
    wifiResume();
    reply("OK");
    luiRefreshFiles(); luiRefreshStatus(); luiShowHome();
    luiToast("installation terminee");
  } else reply("ERR commande inconnue");
}

bool usbWaitHello(uint32_t ms){
  mirrorSetExternalReader(true);                       // le lanceur lit lui-meme le port serie
  uint32_t t = millis();
  String cmd;
  while (millis() - t < ms){
    if (readLine(cmd) && cmd == "ICE HELLO"){
      session = true; tLast = millis();
      reply(String("ICE OK ") + APP_VERSION + " " + (uint32_t)(sdOk() ? sdFreeBytes() / (1024 * 1024) : 0));
      return true;
    }
    delay(5);
  }
  return false;
}

bool usbLoop(){
  String cmd;
  while (readLine(cmd)) handle(cmd);
  if (session && millis() - tLast > 120000){ session = false; wifiResume(); }   // page fermee sans au revoir
  return session;
}
