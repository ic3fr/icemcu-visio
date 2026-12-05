// ============================================================================
//  SCAN LAN  —  le materiel connecte au reseau local (WiFi de la carte)
//
//  Liste : adresse IP, nom (mDNS / NetBIOS), adresse MAC et type d'appareil
//  probable ; toucher une ligne : sa fiche, avec la recherche de ses ports
//  ouverts. SCAN (en haut a droite) : nouveau balayage. Double toucher :
//  reglages. Appui long : retour au boot.
//  Rien n'est envoye sur Internet : tout se passe sur le reseau local.
// ============================================================================
#include <Arduino.h>
#include <TFT_eSPI.h>
#include <WiFi.h>
#include <Preferences.h>
#include "config.h"
#include "display.h"
#include "appconfig.h"
#include "theme.h"
#include "bootsel.h"
#include "gesture.h"
#include "version.h"
#include "dmenu.h"
#include "chime.h"
#include "lanscan.h"

SET_LOOP_TASK_STACK_SIZE(16 * 1024);

static const int W = 320, H = 240, BH = 24, TOP_H = 24;
static const int ROWS = 12, ROW_H = 15, ROW_Y0 = 50;

static TFT_eSPI* T;
static TFT_eSprite* spr;
static Palette P;
static uint8_t themeId;
static int oy = 0, page = 0;
static bool menuOn = false, helpOn = false;
static bool autoOn = true, mdnsOn = true, nbOn = true;
static uint32_t selIp = 0;                              // fiche ouverte (0 : liste)

static LanHost rows[ROWS]; static int nRows = 0, nAll = 0, nUp = 0;
static LanHost sel; static bool hasSel = false;
static char status[64] = "";
static int prog = -1;
static uint32_t gw = 0, self = 0, lastScan = 0;

static uint16_t c565(uint32_t h){ return T->color565((h >> 16) & 255, (h >> 8) & 255, h & 255); }
static bool col(){ return themeId == TH_COLOR; }
static uint16_t hot(){ return c565(col() ? 0xFF453A : P.alert); }
static bool present(const LanHost& h){ return !lastScan || h.lastSeen + 180000UL >= lastScan; }   // vu au dernier balayage

static void text(const char* s, int x, int y, uint16_t c, int font = 1, uint8_t datum = TL_DATUM){
  if (y > oy + BH || y + 16 < oy) return;
  spr->setTextDatum(datum); spr->setTextColor(c); spr->drawString(s, x, y - oy, font);
}
static void box(int x, int y, int w, int h, uint16_t c){ spr->fillRect(x, y - oy, w, h, c); }
static void line(int x1, int y1, int x2, int y2, uint16_t c){ spr->drawLine(x1, y1 - oy, x2, y2 - oy, c); }
static void ipStr(uint32_t ip, char* b, size_t n){ IPAddress a(ip); snprintf(b, n, "%u.%u.%u.%u", a[0], a[1], a[2], a[3]); }
static void macStr(const uint8_t* m, char* b, size_t n){ snprintf(b, n, "%02x:%02x:%02x:%02x:%02x:%02x", m[0], m[1], m[2], m[3], m[4], m[5]); }

static uint16_t kindColor(const LanHost& h){
  if (!col()) return c565(h.ip == gw || h.ip == self ? P.accent : P.text);
  if (h.ip == gw) return c565(0xFFD60A);
  if (h.ip == self) return c565(0x30D158);
  if (h.svc & (SV_PRINT | SV_CAST | SV_AIRPLAY | SV_CAMERA)) return c565(0x64D2FF);
  if (lanMaker(h.mac)) return c565(0xBF5AF2);
  if (lanPrivateMac(h.mac)) return c565(0xFF9F0A);
  return c565(P.text);
}

static void drawHeader(){
  uint16_t pan = c565(P.panel), acc = c565(P.accent), dim = c565(P.dim);
  box(0, 0, W, TOP_H, pan);
  line(0, TOP_H, W, TOP_H, c565(P.line));
  text(hasSel ? "< RETOUR" : "SCAN LAN", 6, 12, acc, 2, ML_DATUM);
  char b[24];
  if (prog >= 0){ snprintf(b, sizeof(b), "%d %%", min(100, prog)); text(b, 200, 12, dim, 2, MC_DATUM); }
  else { snprintf(b, sizeof(b), "%d appareils", nUp); text(b, 196, 12, dim, 1, MC_DATUM); }
  spr->fillRoundRect(256, 3 - oy, 60, 19, 4, c565(P.line));
  text(prog >= 0 ? "..." : "SCAN", 286, 12, acc, 2, MC_DATUM);
  if (prog >= 0) box(0, TOP_H - 2, W * prog / 100, 2, acc);
}

static void drawList(){
  uint16_t acc = c565(P.accent), dim = c565(P.dim), txt = c565(P.text);
  char b[80], ip[16];
  ipStr(self, ip, sizeof(ip));
  IPAddress g(gw);
  snprintf(b, sizeof(b), "carte %s  ·  box .%u  ·  %s", ip, g[3], WiFi.SSID().c_str());
  text(b, 4, TOP_H + 6, dim);
  text("IP    nom                      adresse MAC", 4, TOP_H + 18, acc);
  for (int i = 0; i < nRows; i++){
    const LanHost& h = rows[i];
    int y = ROW_Y0 + i * ROW_H;
    bool up = present(h);
    IPAddress a(h.ip);
    snprintf(b, sizeof(b), ".%u", a[3]); text(b, 4, y, up ? kindColor(h) : dim);
    char nm[25];
    if (h.name[0]) strlcpy(nm, h.name, sizeof(nm));
    else strlcpy(nm, lanKind(h, gw, self), sizeof(nm));
    text(nm, 34, y, up ? (h.name[0] ? txt : dim) : dim);
    char m[20]; macStr(h.mac, m, sizeof(m)); text(m, 190, y, dim);
    if (!up) text("absent", W - 4, y, dim, 1, TR_DATUM);
  }
  if (!nRows) text(status, 4, ROW_Y0, dim);
  int pages = max(1, (nAll + ROWS - 1) / ROWS);
  snprintf(b, sizeof(b), "%s   page %d / %d", prog >= 0 ? status : "toucher une ligne : fiche", page + 1, pages);
  text(b, W / 2, H - 10, dim, 1, TC_DATUM);
  if (page > 0) text("<", 12, H - 17, acc, 2, TC_DATUM);
  if (page < pages - 1) text(">", W - 12, H - 17, acc, 2, TC_DATUM);
}

static void drawDetail(){
  uint16_t acc = c565(P.accent), dim = c565(P.dim), txt = c565(P.text);
  const LanHost& h = sel;
  char b[80], v[24];
  int y = TOP_H + 10;
  text(h.name[0] ? h.name : "(sans nom)", 8, y, acc, 2); y += 22;
  auto row = [&](const char* k, const char* val, uint16_t c){ text(k, 8, y, dim); text(val, 110, y, c); y += 14; };
  ipStr(h.ip, v, sizeof(v)); row("adresse IP", v, txt);
  macStr(h.mac, v, sizeof(v)); row("adresse MAC", v, txt);
  row("type probable", lanKind(h, gw, self), kindColor(h));
  const char* mk = lanMaker(h.mac);
  row("fabricant", mk ? mk : lanPrivateMac(h.mac) ? "adresse privee (aleatoire)" : "inconnu", txt);
  row("nom trouve par", h.nameSrc == 1 ? "mDNS / Bonjour" : h.nameSrc == 2 ? "NetBIOS (Windows)" : "-", txt);
  uint32_t ago = (millis() - h.lastSeen) / 1000;
  if (ago < 120) snprintf(b, sizeof(b), "il y a %lu s", (unsigned long)ago); else snprintf(b, sizeof(b), "il y a %lu min", (unsigned long)ago / 60);
  row("vu", b, present(h) ? txt : dim);
  y += 6;
  text("SERVICES / PORTS OUVERTS", 8, y, acc); y += 14;
  static const struct { uint16_t f; const char* n; } S[] = {
    {SV_WEB, "page web"}, {SV_SSH, "SSH"}, {SV_SMB, "partage de fichiers"}, {SV_PRINT, "impression"},
    {SV_CAST, "Chromecast"}, {SV_AIRPLAY, "AirPlay"}, {SV_CAMERA, "video (RTSP)"}, {SV_HOME, "domotique"},
    {SV_MQTT, "MQTT"}, {SV_APPLE, "Apple (iPhone/iPad)"}, {SV_ESP, "ESPHome / Arduino"}, {SV_PC, "bureau a distance / poste"} };
  String s;
  for (auto& k : S) if (h.svc & k.f){ if (s.length()) s += ", "; s += k.n; }
  if (!s.length()) s = h.portsDone ? "aucun port courant ouvert" : "pas encore cherche";
  int p = 0;
  while (p < (int)s.length() && y < H - 34){
    int k = min((int)s.length() - p, 50);
    if (p + k < (int)s.length()){ int sp = s.lastIndexOf(' ', p + k); if (sp > p) k = sp - p; }
    text(s.substring(p, p + k).c_str(), 8, y, txt); y += 12; p += k; while (p < (int)s.length() && s[p] == ' ') p++;
  }
  bool busy = prog >= 0 || strstr(status, "ports de");
  spr->fillRoundRect(8, H - 30 - oy, 170, 24, 5, c565(P.line));
  text(busy && strstr(status, "ports de") ? "recherche..." : "CHERCHER LES PORTS", 93, H - 18, acc, 1, MC_DATUM);
  if (strstr(status, "ports de")) text(status + 9, 186, H - 22, dim);
}

static void render(){
  uint16_t bg = c565(P.bg);
  for (oy = 0; oy < H; oy += BH){
    spr->fillSprite(bg);
    drawHeader();
    if (hasSel) drawDetail(); else drawList();
    spr->pushSprite(0, oy);
  }
}

static void gather(){
  if (!lanLock(200)) return;
  LanHost* L = lanList();
  nAll = lanCount(); nRows = 0; nUp = 0; hasSel = false;
  gw = lanGateway(); self = lanSelf(); lastScan = lanLastScan();
  int skip = page * ROWS;
  for (int i = 0; i < nAll; i++){
    if (present(L[i])) nUp++;
    if (i >= skip && nRows < ROWS) rows[nRows++] = L[i];
    if (selIp && L[i].ip == selIp){ sel = L[i]; hasSel = true; }
  }
  strlcpy(status, lanStatus(), sizeof(status));
  prog = lanProgress();
  lanUnlock();
  if (selIp && !hasSel) selIp = 0;
}

// ---- reglages -------------------------------------------------------------------------------------
static DMenu menu = { "SCAN LAN v" APP_VERSION, 3, { "Scan auto", "Noms mDNS", "Noms Windows" }, { true, true, true },
                      nullptr, 0, {}, 0, true };
static void savePrefs(){
  Preferences p; p.begin("lanscan", false);
  p.putBool("auto", autoOn); p.putBool("mdns", mdnsOn); p.putBool("nb", nbOn); p.end();
  lanSetOptions(autoOn, mdnsOn, nbOn);
}
static void drawMenu(){ menu.optOn[0] = autoOn; menu.optOn[1] = mdnsOn; menu.optOn[2] = nbOn; dmenuDraw(*T, menu); }
static void drawHelp(){
  uint16_t bg = c565(P.bg), pan = c565(P.panel), txt = c565(P.text), dim = c565(P.dim), acc = c565(P.accent), ln = c565(P.line);
  T->fillScreen(bg);
  T->fillRect(0, 0, W, 30, pan); T->drawFastHLine(0, 30, W, ln);
  T->setTextDatum(ML_DATUM); T->setTextColor(acc, pan); T->drawString("AIDE", 8, 15, 2);
  T->fillRoundRect(252, 4, 62, 23, 4, ln); T->drawRoundRect(252, 4, 62, 23, 4, acc);
  T->setTextDatum(MC_DATUM); T->setTextColor(acc, ln); T->drawString("OK", 283, 16, 2);
  T->setTextDatum(TL_DATUM);
  static const char* L[] = {
    "La carte interroge chaque adresse de ton reseau WiFi",
    "(requetes ARP) : tout appareil allume repond, meme",
    "s'il ignore le ping. Rien ne sort sur Internet.",
    "",
    "Noms : annonces mDNS / Bonjour (AirPlay, Chromecast,",
    "imprimantes, Mac...) et NetBIOS (PC Windows, NAS).",
    "Adresse privee : telephone ou tablette qui change",
    "d'adresse MAC par discretion (iPhone, Android).",
    "",
    "Toucher une ligne : la fiche ; CHERCHER LES PORTS",
    "teste quelques services (web, SSH, imprimante...).",
    "Scan auto : nouveau balayage toutes les 5 minutes.",
    "Absent : vu lors d'un balayage precedent seulement.",
  };
  for (int i = 0; i < (int)(sizeof(L) / sizeof(L[0])); i++){ T->setTextColor(L[i][0] ? txt : dim, bg); T->drawString(L[i], 6, 38 + i * 15, 1); }
}
static void openMenu(){ menuOn = true; drawMenu(); }
static void closeMenu(){ menuOn = false; themeId = themeLoad(); P = PALS[themeId]; displaySetBacklight(P.backlight); gather(); render(); }
static void menuTap(int x, int y){
  if (helpOn){ if (y < 34 && x >= 240){ helpOn = false; drawMenu(); } return; }
  int r = dmenuTap(menu, x, y);
  switch (r){
    case DM_CLOSE: closeMenu(); return;
    case DM_HELP:  helpOn = true; drawHelp(); return;
    case DM_NONE: return;
    default: autoOn = menu.optOn[0]; mdnsOn = menu.optOn[1]; nbOn = menu.optOn[2]; savePrefs();
  }
  drawMenu();
}

static void tap(int x, int y){
  if (menuOn){ menuTap(x, y); return; }
  if (y < TOP_H + 4){
    if (x >= 250){ if (prog < 0) lanRescan(); }
    else if (hasSel && x < 110) selIp = 0;
    gather(); render(); return;
  }
  if (hasSel){
    if (y >= H - 34 && x < 190 && prog < 0) lanProbePorts(selIp);
    gather(); render(); return;
  }
  if (y >= H - 22){
    int pages = max(1, (nAll + ROWS - 1) / ROWS);
    if (x < 70 && page > 0) page--; else if (x > W - 70 && page < pages - 1) page++;
    gather(); render(); return;
  }
  int i = (y - ROW_Y0 + 3) / ROW_H;
  if (y >= ROW_Y0 - 3 && i >= 0 && i < nRows){ selIp = rows[i].ip; gather(); render(); }
}

void setup(){
  Serial.begin(921600);
  bootReturnToLauncherNext();
  bootClaimName("lanscan");
  chimePlay();
  cfgLoad();
  displayInit();
  T = &displayTft();
  themeId = themeLoad();
  P = PALS[themeId];
  displaySetBacklight(P.backlight);
  { Preferences p; p.begin("lanscan", true);
    autoOn = p.getBool("auto", true); mdnsOn = p.getBool("mdns", true); nbOn = p.getBool("nb", true); p.end(); }
  spr = new TFT_eSprite(T);
  spr->setColorDepth(16);
  spr->createSprite(W, BH);
  T->fillScreen(c565(P.bg));
  T->setTextDatum(MC_DATUM);
  T->setTextColor(c565(P.accent), c565(P.bg));
  T->drawString("SCAN LAN v" APP_VERSION, W / 2, H / 2 - 14, 4);
  T->setTextColor(c565(P.dim), c565(P.bg));
  T->drawString("connexion WiFi...", W / 2, H / 2 + 14, 2);
  WiFi.mode(WIFI_STA);
  WiFi.begin(gCfg.ssid, gCfg.pass);
  uint32_t t0 = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - t0 < 12000) delay(50);
  WiFi.setSleep(false);
  lanSetOptions(autoOn, mdnsOn, nbOn);
  lanBegin();
  gather(); render();
  Serial.printf("[lan] SCAN LAN v" APP_VERSION " pret, WiFi %s, %u Ko libres\n",
                WiFi.status() == WL_CONNECTED ? "OK" : "absent", ESP.getFreeHeap() / 1024);
}

void loop(){
  static Gesture g;
  static uint32_t tDraw = 0, tWifi = 0;
  int x = 0, y = 0;
  bool down = displayTouchRead(x, y);
  g.delayTap = !menuOn;
  switch (g.feed(down, x, y)){
    case GE_TAP:    tap(g.tapX, g.tapY); break;
    case GE_DOUBLE: if (menuOn) menuTap(g.tapX, g.tapY); else openMenu(); break;
    case GE_LONG:   bootOpenLauncherMenu(); break;
    default: break;
  }
  if (millis() - tDraw > (prog >= 0 ? 700u : 2000u)){
    tDraw = millis();
    gather();
    if (!menuOn) render();
  }
  if (WiFi.status() != WL_CONNECTED && millis() - tWifi > 15000){ tWifi = millis(); WiFi.reconnect(); }
  delay(15);
}
