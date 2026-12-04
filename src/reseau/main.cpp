// ============================================================================
//  WIFI BT  —  reglages du WiFi et de l'enceinte Bluetooth, pour tous les
//  firmwares. Tout est garde en NVS (commune a toutes les applis) :
//    - WiFi : namespace "cfg" (appconfig.h), lu par le lanceur et les applis ;
//    - Bluetooth : namespace "bt" (btspk.h) : son en Bluetooth oui / non et
//      nom de l'enceinte, lus par les applis qui font du son (SPECTRE...).
//
//  Ecrans : accueil (etat WiFi + Bluetooth), liste des reseaux WiFi, clavier
//  (mot de passe), recherche des appareils Bluetooth.
//  Le WiFi et la recherche Bluetooth ne tournent pas en meme temps (memoire) :
//  passer de l'un a l'autre redemarre l'appli sur le bon ecran.
//  Appui long (5 s) ou OK : retour au lanceur.
// ============================================================================
#include <Arduino.h>
#include <TFT_eSPI.h>
#include <WiFi.h>
#include <esp_bt.h>
#include <BluetoothA2DPSource.h>
#include "theme.h"
#include "touch.h"
#include "bootsel.h"
#include "version.h"
#include "gesture.h"
#include "appconfig.h"
#include "btspk.h"
#include "chime.h"
#include <Preferences.h>
#include <esp_ota_ops.h>

static TFT_eSPI tft;
static const int W = 320, H = 240;
static Palette P;
static uint16_t cBg, cPanel, cText, cDim, cAcc, cLine, cOk, cBad;

enum Screen : uint8_t { S_MAIN = 0, S_WIFI, S_KEY, S_BT };
static Screen scr = S_MAIN;
// ecran a rouvrir apres un redemarrage (NVS "wifibt") : on redemarre directement
// dans l'appli (sans passer par le lanceur), puis on rouvre cet ecran

static bool wifiUsed = false, btUsed = false;

static uint16_t c565(uint32_t h){ return tft.color565((h >> 16) & 255, (h >> 8) & 255, h & 255); }

static void button(int x, int y, int w, int h, const String& t, bool sel = false){
  tft.fillRoundRect(x, y, w, h, 5, sel ? cLine : cPanel);
  tft.drawRoundRect(x, y, w, h, 5, sel ? cAcc : cDim);
  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(sel ? cAcc : cText, sel ? cLine : cPanel);
  tft.drawString(t, x + w / 2, y + h / 2 + 1, 2);
  tft.setTextDatum(TL_DATUM);
}
static bool in(int x, int y, int bx, int by, int bw, int bh){ return x >= bx - 4 && x < bx + bw + 4 && y >= by - 4 && y < by + bh + 4; }

static void header(const char* title, const char* right = "OK"){
  tft.fillScreen(cBg);
  tft.fillRect(0, 0, W, 30, cPanel);
  tft.drawFastHLine(0, 30, W, cLine);
  tft.setTextDatum(ML_DATUM);
  tft.setTextColor(cAcc, cPanel);
  tft.drawString(title, 8, 15, 2);
  tft.setTextDatum(TL_DATUM);
  if (right) button(240, 4, 74, 23, right, true);
}

static void restartOn(Screen s, const char* msg){
  header("WIFI BT", nullptr);
  tft.setTextDatum(MC_DATUM); tft.setTextColor(cText, cBg);
  tft.drawString(msg, W / 2, H / 2, 2);
  { Preferences p; p.begin("wifibt", false); p.putUChar("scr", (uint8_t)s); p.end(); }
  esp_ota_set_boot_partition(esp_ota_get_running_partition());   // redemarre dans WIFI BT
  delay(300);
  ESP.restart();
}

// ---- WiFi ----------------------------------------------------------------------------------------
static void wifiOn(){
  if (btUsed){ restartOn(S_MAIN, "Arret du Bluetooth..."); return; }
  if (wifiUsed) return;
  esp_bt_controller_mem_release(ESP_BT_MODE_BTDM);         // plus de Bluetooth jusqu'au redemarrage
  WiFi.mode(WIFI_STA);
  wifiUsed = true;
  if (cfgHasWifi()) WiFi.begin(gCfg.ssid, gCfg.pass);
}

struct Net { String ssid; int rssi; bool open; };
static Net nets[8];
static int netN = 0;

// ---- Bluetooth : enceintes (A2DP) ----------------------------------------------------------------
// La bibliotheque A2DP cherche en boucle les appareils audio ; chacun passe par
// onFound(). Quand l'utilisateur en touche un, il devient la cible : a son
// prochain passage, onFound() renvoie true et la liaison se fait, puis un petit
// carillon est joue sur l'enceinte.
static BluetoothA2DPSource a2dp;
struct BtDev { char name[33]; int rssi; };
static BtDev devs[8];
static volatile int devN = 0;
static volatile bool btDirty = false;
static String target;                                       // enceinte choisie (vide : aucune)
static portMUX_TYPE devMux = portMUX_INITIALIZER_UNLOCKED;
static volatile uint32_t chimeT = 0;                        // echantillons de carillon a jouer
static volatile uint32_t chimePos = 0;

static bool onFound(const char* name, esp_bd_addr_t, int rssi){
  if (!name || !name[0]) return false;
  portENTER_CRITICAL(&devMux);
  int i = 0;
  while (i < devN && strcmp(devs[i].name, name)) i++;
  if (i == devN && devN < 8){ strncpy(devs[i].name, name, 32); devs[i].name[32] = 0; devN = devN + 1; }
  if (i < devN) devs[i].rssi = rssi;
  portEXIT_CRITICAL(&devMux);
  btDirty = true;
  return target.length() && target.equalsIgnoreCase(name);
}

// carillon do-mi-sol-do (44 100 /s, stereo), sinon silence
static int32_t onData(Frame* f, int32_t n){
  static const float NOTES[4] = { 523.25f, 659.25f, 783.99f, 1046.5f };
  const uint32_t NOTE = 44100 / 5;                           // 0,2 s par note
  static float ph = 0;
  for (int32_t i = 0; i < n; i++){
    int16_t v = 0;
    uint32_t pos = chimePos;
    if (pos < chimeT){
      uint32_t k = pos / NOTE, j = pos % NOTE;
      float env = j < 400 ? j / 400.0f : 1.0f - (float)(j - 400) / (NOTE - 400);
      ph += 2 * PI * NOTES[k < 3 ? k : 3] / 44100; if (ph > 2 * PI) ph -= 2 * PI;
      v = (int16_t)(sinf(ph) * 9000 * env);
      chimePos = pos + 1;
    }
    f[i].channel1 = v; f[i].channel2 = v;
  }
  return n;
}
static void playChime(){ chimePos = 0; chimeT = 44100 / 5 * 4; }

static bool btInit(){
  if (btUsed) return true;
  a2dp.set_ssid_callback(onFound);
  a2dp.set_auto_reconnect(false);
  a2dp.start(onData);
  btUsed = true;
  return true;
}

// ---- ecran d'accueil -----------------------------------------------------------------------------
static String wifiState(){
  if (!wifiUsed) return "coupe (Bluetooth utilise)";
  if (!cfgHasWifi()) return "aucun reseau choisi";
  if (WiFi.status() == WL_CONNECTED) return "connecte  " + WiFi.localIP().toString();
  return "connexion...";
}
static void drawMainWifiState(){
  tft.fillRect(14, 82, 200, 16, cPanel);
  tft.setTextColor(WiFi.status() == WL_CONNECTED ? cOk : cDim, cPanel);
  tft.drawString(wifiState(), 14, 84, 1);
}
static void drawMain(){
  header("WIFI BT v" APP_VERSION);
  // WiFi
  tft.fillRoundRect(6, 38, 308, 72, 6, cPanel);
  tft.setTextColor(cDim, cPanel); tft.drawString("WIFI", 14, 44, 1);
  tft.setTextColor(cText, cPanel); tft.drawString(cfgHasWifi() ? gCfg.ssid : "-", 14, 58, 2);
  drawMainWifiState();
  button(222, 54, 84, 40, "CHANGER");
  // Bluetooth
  bool on = btEnabledLoad();
  String spk = btSpeakerLoad();
  tft.fillRoundRect(6, 118, 308, 96, 6, cPanel);
  tft.setTextColor(cDim, cPanel); tft.drawString("BLUETOOTH (son des applis : SPECTRE...)", 14, 124, 1);
  tft.setTextColor(cText, cPanel); tft.drawString(spk.length() ? spk : "auto : premiere enceinte", 14, 140, 2);
  tft.setTextColor(cDim, cPanel); tft.drawString("enceinte memorisee", 14, 158, 1);
  button(14, 174, 92, 32, on ? "SON BT OUI" : "SON BT NON", on);
  button(114, 174, 96, 32, "CHERCHER");
  button(218, 174, 88, 32, "OUBLIER");
  tft.setTextColor(cDim, cBg);
  tft.drawString("reglages gardes pour tous les firmwares     5 s : lanceur", 8, 224, 1);
}
static void tapMain(int x, int y){
  if (y < 34 && x >= 236){ bootOpenLauncherMenu(); return; }
  if (in(x, y, 222, 54, 84, 40)){
    if (btUsed){ restartOn(S_WIFI, "Arret du Bluetooth..."); return; }
    scr = S_WIFI; extern void openWifi(); openWifi(); return;
  }
  if (in(x, y, 14, 174, 92, 32)){ btEnabledSave(!btEnabledLoad()); drawMain(); return; }
  if (in(x, y, 114, 174, 96, 32)){
    if (wifiUsed){ restartOn(S_BT, "Arret du WiFi..."); return; }
    scr = S_BT; extern void openBt(); openBt(); return;
  }
  if (in(x, y, 218, 174, 88, 32)){ btSpeakerSave(""); drawMain(); return; }
}

// ---- liste des reseaux WiFi ------------------------------------------------------------------------
static void drawWifi(){
  header("RESEAUX WIFI", "RETOUR");
  for (int i = 0; i < netN; i++){
    int y = 36 + i * 24;
    bool cur = nets[i].ssid == gCfg.ssid;
    tft.fillRoundRect(6, y, 308, 21, 4, cur ? cLine : cPanel);
    tft.setTextColor(cur ? cAcc : cText, cur ? cLine : cPanel);
    tft.drawString(nets[i].ssid.substring(0, 24), 12, y + 3, 2);
    tft.setTextDatum(TR_DATUM);
    tft.drawString(String(nets[i].open ? "libre " : "") + nets[i].rssi + " dBm", 308, y + 7, 1);
    tft.setTextDatum(TL_DATUM);
  }
  if (!netN){ tft.setTextColor(cDim, cBg); tft.drawString("aucun reseau trouve", 12, 60, 2); }
  button(200, 210, 112, 26, "ACTUALISER");
}
void openWifi(){
  wifiOn();
  header("RESEAUX WIFI", nullptr);
  tft.setTextColor(cText, cBg); tft.drawString("Recherche des reseaux...", 12, 60, 2);
  int n = WiFi.scanNetworks();
  netN = 0;
  for (int i = 0; i < n && netN < 7; i++){
    String s = WiFi.SSID(i);
    if (!s.length()) continue;
    bool dup = false;
    for (int k = 0; k < netN; k++) if (nets[k].ssid == s) dup = true;
    if (dup) continue;
    nets[netN++] = { s, WiFi.RSSI(i), WiFi.encryptionType(i) == WIFI_AUTH_OPEN };
  }
  WiFi.scanDelete();
  if (cfgHasWifi() && WiFi.status() != WL_CONNECTED) WiFi.begin(gCfg.ssid, gCfg.pass);
  drawWifi();
}

// ---- clavier (mot de passe) ------------------------------------------------------------------------
static String keySsid, keyText;
static uint8_t keyMode = 0;                                  // 0 minuscules, 1 majuscules, 2 symboles
static const char* ROWS[3][4] = {
  { "1234567890", "azertyuiop", "qsdfghjklm", "wxcvbn,." },
  { "1234567890", "AZERTYUIOP", "QSDFGHJKLM", "WXCVBN;:" },
  { "!@#$%&*()-", "_=+/\\'\"?<>", "[]{}~^`|", "-_.@,;" },
};
static const int KY = 70, KH = 30, KW = 30, KG = 2;

static void drawKeyText(){
  tft.fillRect(6, 40, 308, 24, cPanel);
  tft.drawRect(6, 40, 308, 24, cDim);
  tft.setTextColor(cText, cPanel);
  String t = keyText; if (t.length() > 34) t = t.substring(t.length() - 34);
  tft.drawString(t + "_", 12, 45, 2);
}
static void drawKeys(){
  tft.fillRect(0, KY, W, H - KY, cBg);
  for (int r = 0; r < 4; r++){
    const char* row = ROWS[keyMode][r];
    int n = strlen(row), x0 = (r == 3 ? 46 : (W - n * (KW + KG)) / 2);
    for (int i = 0; i < n; i++) button(x0 + i * (KW + KG), KY + r * (KH + KG), KW, KH, String(row[i]));
  }
  int y3 = KY + 3 * (KH + KG);
  button(4, y3, 40, KH, keyMode == 1 ? "maj" : "MAJ", keyMode == 1);
  button(276, y3, 40, KH, "<-");
  int y4 = KY + 4 * (KH + KG);
  button(4, y4, 56, KH, keyMode == 2 ? "abc" : "123", keyMode == 2);
  button(64, y4, 150, KH, "espace");
  button(218, y4, 98, KH, "VALIDER", true);
}
static void openKey(const String& ssid){
  scr = S_KEY; keySsid = ssid; keyText = ssid == gCfg.ssid ? String(gCfg.pass) : String(""); keyMode = 0;
  header(("MOT DE PASSE : " + ssid.substring(0, 16)).c_str(), "RETOUR");
  drawKeyText(); drawKeys();
}
static void connectAndSave(const String& ssid, const String& pass){
  header("WIFI", nullptr);
  tft.setTextColor(cText, cBg); tft.drawString("Connexion a " + ssid + "...", 12, 60, 2);
  WiFi.disconnect(); delay(100);
  WiFi.begin(ssid.c_str(), pass.c_str());
  uint32_t t = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - t < 12000) delay(200);
  bool ok = WiFi.status() == WL_CONNECTED;
  if (ok){
    strncpy(gCfg.ssid, ssid.c_str(), sizeof(gCfg.ssid) - 1); gCfg.ssid[sizeof(gCfg.ssid) - 1] = 0;
    strncpy(gCfg.pass, pass.c_str(), sizeof(gCfg.pass) - 1); gCfg.pass[sizeof(gCfg.pass) - 1] = 0;
    cfgSave();
  }
  tft.setTextColor(ok ? cOk : cBad, cBg);
  tft.drawString(ok ? "Connecte, reseau enregistre." : "Echec : mot de passe ou signal ?", 12, 90, 2);
  delay(1500);
  if (ok){ scr = S_MAIN; drawMain(); }
  else {
    if (cfgHasWifi()) WiFi.begin(gCfg.ssid, gCfg.pass);       // on revient a l'ancien reseau
    openKey(ssid);
  }
}
static void tapKey(int x, int y){
  if (y < 34 && x >= 236){ scr = S_WIFI; drawWifi(); return; }
  if (y < KY - 4) return;
  int r = (y - KY) / (KH + KG);
  int y3 = KY + 3 * (KH + KG);
  if (r == 3 && x < 46){ keyMode = keyMode == 1 ? 0 : 1; drawKeys(); return; }
  if (r == 3 && x >= 272){ if (keyText.length()) keyText.remove(keyText.length() - 1); drawKeyText(); return; }
  if (r >= 4){
    if (x < 62){ keyMode = keyMode == 2 ? 0 : 2; drawKeys(); }
    else if (x < 216){ if (keyText.length() < 63){ keyText += ' '; drawKeyText(); } }
    else connectAndSave(keySsid, keyText);
    return;
  }
  (void)y3;
  const char* row = ROWS[keyMode][constrain(r, 0, 3)];
  int n = strlen(row), x0 = (r == 3 ? 46 : (W - n * (KW + KG)) / 2);
  int i = (x - x0) / (KW + KG);
  if (x < x0 || i >= n || keyText.length() >= 63) return;
  keyText += row[i];
  if (keyMode == 1) { keyMode = 0; drawKeys(); }             // majuscule : une seule lettre
  drawKeyText();
}
static void tapWifi(int x, int y){
  if (y < 34 && x >= 236){ scr = S_MAIN; drawMain(); return; }
  if (in(x, y, 200, 210, 112, 26)){ openWifi(); return; }
  int i = (y - 36) / 24;
  if (y >= 36 && i < netN){
    if (nets[i].open) connectAndSave(nets[i].ssid, "");
    else openKey(nets[i].ssid);
  }
}

// ---- recherche Bluetooth ---------------------------------------------------------------------------
static bool chimed = false;
static void drawBt(){
  header("ENCEINTES BLUETOOTH", "RETOUR");
  String cur = btSpeakerLoad();
  int n = devN;
  for (int i = 0; i < n && i < 7; i++){
    int y = 36 + i * 24;
    bool sel = target.length() ? target == devs[i].name : cur.equalsIgnoreCase(devs[i].name);
    tft.fillRoundRect(6, y, 308, 21, 4, sel ? cLine : cPanel);
    tft.setTextColor(sel ? cAcc : cText, sel ? cLine : cPanel);
    tft.drawString(devs[i].name, 12, y + 3, 2);
    tft.setTextDatum(TR_DATUM);
    tft.drawString(String(devs[i].rssi) + " dBm", 308, y + 7, 1);
    tft.setTextDatum(TL_DATUM);
  }
  String msg;
  bool ok = a2dp.is_connected();
  if (ok) msg = "Connecte a " + target + " : carillon joue";
  else if (target.length()) msg = "Connexion a " + target + "...";
  else msg = n ? "Touchez votre enceinte" : "Recherche... (enceinte en mode appairage)";
  tft.setTextColor(ok ? cOk : cDim, cBg);
  tft.drawString(msg, 8, 214, 2);
}
void openBt(){
  header("ENCEINTES BLUETOOTH", nullptr);
  tft.setTextColor(cText, cBg); tft.drawString("Demarrage du Bluetooth...", 12, 60, 2);
  btInit();
  drawBt();
}
static void tapBt(int x, int y){
  if (y < 34 && x >= 236){ restartOn(S_MAIN, "Arret du Bluetooth..."); return; }   // libere la radio
  int i = (y - 36) / 24;
  if (y >= 36 && i < devN && i < 7 && !a2dp.is_connected()){
    target = devs[i].name; chimed = false;
    Serial.printf("[wifibt] connexion a %s\n", target.c_str());
    drawBt();
  }
}
// suivi de la connexion (dans loop)
static void btPoll(){
  if (!target.length()) return;
  bool ok = a2dp.is_connected();
  if (ok && !chimed){
    chimed = true;
    btSpeakerSave(target); btEnabledSave(true);
    Serial.printf("[wifibt] connecte a %s, enceinte memorisee\n", target.c_str());
    delay(400);                                              // l'enceinte demarre son flux
    playChime();
    drawBt();
  }
  if (!ok && chimed){ chimed = false; drawBt(); }
}

// ---------------------------------------------------------------------------------------------------
void setup(){
  Serial.begin(921600);                 // meme vitesse que le lanceur : ICE INSTALLER reste connecte (ecran deporte)
  bootReturnToLauncherNext();
  bootClaimName("reseau");
  chimePlay();                               // petites notes de demarrage (haut-parleur)
  directInit(tft);
  cfgLoad();
  P = PALS[themeLoad()];
  cBg = c565(P.bg); cPanel = c565(P.panel); cText = c565(P.text); cDim = c565(P.dim);
  cAcc = c565(P.accent); cLine = c565(P.line); cOk = c565(P.ok); cBad = c565(P.bad);
  Screen start = S_MAIN;
  { Preferences p; p.begin("wifibt", false);
    uint8_t v = p.getUChar("scr", 0); if (v <= S_BT) start = (Screen)v;
    if (v) p.putUChar("scr", 0);
    p.end(); }
  Serial.printf("[wifibt] pret, ecran %d, %u Ko libres\n", (int)start, ESP.getFreeHeap() / 1024);
  if (start == S_BT){ scr = S_BT; openBt(); }
  else {
    wifiOn();
    if (start == S_WIFI){ scr = S_WIFI; openWifi(); }
    else { scr = S_MAIN; drawMain(); }
  }
}

void loop(){
  static Gesture g;
  g.delayTap = false;                                        // clavier : chaque toucher compte
  int x = 0, y = 0;
  bool now = touchReadLandscape(x, y);
  GestEvt ev = g.feed(now, x, y);
  if (ev == GE_LONG) bootOpenLauncherMenu();
  if (ev == GE_TAP || ev == GE_DOUBLE){
    if (scr == S_MAIN) tapMain(g.tapX, g.tapY);
    else if (scr == S_WIFI) tapWifi(g.tapX, g.tapY);
    else if (scr == S_KEY) tapKey(g.tapX, g.tapY);
    else tapBt(g.tapX, g.tapY);
  }
  static uint32_t tState = 0;
  static wl_status_t last = WL_IDLE_STATUS;
  if (scr == S_MAIN && wifiUsed && millis() - tState > 1000){
    tState = millis();
    if (WiFi.status() != last){ last = WiFi.status(); drawMainWifiState(); }
  }
  static uint32_t tBt = 0;
  if (scr == S_BT){
    btPoll();
    if (btDirty && millis() - tBt > 500){ tBt = millis(); btDirty = false; drawBt(); }
  }
  delay(10);
}
