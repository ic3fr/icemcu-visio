// ============================================================================
//  HORLOGE  —  horloge numerique a 7 segments, pour NiceMCU-32S 2.8IPS
//
//  Heure par le WiFi (NTP, fuseau du lanceur). Grands chiffres a 7 segments
//  dessines directement (segments eteints en filigrane, comme un vrai
//  afficheur), deux points qui clignotent, secondes et date en dessous.
//  Couleurs : theme commun a tous les firmwares.
//
//  Lignes de balayage sombres (une ligne sur 3) facon ecran CRT a phosphore,
//  desactivables dans la barre des menus (bouton CRT).
//
//  Toucher : double toucher = menu (couleurs, luminosite, secondes, CRT),
//            ferme par le bouton OK ;
//            appui long (5 s) = revenir au lanceur.
// ============================================================================
#include <Arduino.h>
#include <TFT_eSPI.h>
#include <WiFi.h>
#include <Preferences.h>
#include <time.h>
#include "config.h"
#include "display.h"
#include "appconfig.h"
#include "theme.h"
#include "bootsel.h"
#include "gesture.h"
#include "version.h"
#include "dmenu.h"
#include "chime.h"

static TFT_eSPI* T;
static Palette P;
static uint8_t themeId = TH_GREEN;
static uint16_t cBg, cOn, cOff, cColon, cDim, cPanel, cLine, cAcc, cScan;
static bool showSec = true, crt = true;
static bool menuOn = false;
static DMenu menu = { "HORLOGE v" APP_VERSION, 2, { "Secondes", "Lignes CRT" }, { true, true } };


static uint16_t c565(uint32_t h){ return T->color565((h >> 16) & 255, (h >> 8) & 255, h & 255); }
static uint32_t mix(uint32_t a, uint32_t b, float k){     // k = part de a
  int r = ((a >> 16) & 255) * k + ((b >> 16) & 255) * (1 - k);
  int g = ((a >> 8) & 255) * k + ((b >> 8) & 255) * (1 - k);
  int bl = (a & 255) * k + (b & 255) * (1 - k);
  return (r << 16) | (g << 8) | bl;
}

static void loadColors(){
  P = PALS[themeId];
  cBg = c565(P.bg); cOn = c565(P.text); cOff = c565(mix(P.text, P.bg, 0.09f));
  cColon = c565(themeId == TH_COLOR ? P.hot : P.accent);
  cDim = c565(P.dim); cPanel = c565(P.panel); cLine = c565(P.line); cAcc = c565(P.accent);
  cScan = c565(mix(P.bg, 0x000000, 0.35f));          // ligne de balayage : fond assombri
  displaySetBacklight(P.backlight);
}

// lignes de balayage CRT : une ligne sur 3, dans la zone (x, y, w, h) qui vient d'etre dessinee
static void scan(int x, int y, int w, int h){
  if (!crt) return;
  for (int r = y; r < y + h; r++) if (r % 3 == 2) T->drawFastHLine(x, r, w, cScan);
}

// ---- 7 segments ------------------------------------------------------------------
//  bits : 0 a (haut), 1 b (haut droite), 2 c (bas droite), 3 d (bas),
//         4 e (bas gauche), 5 f (haut gauche), 6 g (milieu)
static const uint8_t SEG[10] = { 0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F };
static const uint8_t SEG_DASH = 0x40;

static void hseg(int x0, int x1, int cy, int t, uint16_t c){        // segment horizontal hexagonal
  int h = t / 2;
  T->fillRect(x0 + h, cy - h, x1 - x0 - 2 * h + 1, 2 * h + 1, c);
  T->fillTriangle(x0, cy, x0 + h, cy - h, x0 + h, cy + h, c);
  T->fillTriangle(x1, cy, x1 - h, cy - h, x1 - h, cy + h, c);
}
static void vseg(int y0, int y1, int cx, int t, uint16_t c){        // segment vertical hexagonal
  int h = t / 2;
  T->fillRect(cx - h, y0 + h, 2 * h + 1, y1 - y0 - 2 * h + 1, c);
  T->fillTriangle(cx, y0, cx - h, y0 + h, cx + h, y0 + h, c);
  T->fillTriangle(cx, y1, cx - h, y1 - h, cx + h, y1 - h, c);
}

// chiffre de w x h, epaisseur t ; mask = segments allumes
static void digit(int x, int y, int w, int h, int t, uint8_t mask){
  int gp = max(2, t / 5);
  int xl = x + t / 2, xr = x + w - 1 - t / 2;
  int yt = y + t / 2, ym = y + h / 2, yb = y + h - 1 - t / 2;
  auto c = [&](int bit){ return (mask >> bit) & 1 ? cOn : cOff; };
  hseg(xl + gp, xr - gp, yt, t, c(0));
  vseg(yt + gp, ym - gp, xr, t, c(1));
  vseg(ym + gp, yb - gp, xr, t, c(2));
  hseg(xl + gp, xr - gp, yb, t, c(3));
  vseg(ym + gp, yb - gp, xl, t, c(4));
  vseg(yt + gp, ym - gp, xl, t, c(5));
  hseg(xl + gp, xr - gp, ym, t, c(6));
  scan(x, y, w, h);
}

// grands chiffres HH:MM
static const int DW = 64, DH = 124, DT = 14, DY = 46;
static const int DX[4] = { 6, 80, 176, 250 };
// secondes (petits chiffres)
static const int SW = 26, SH = 44, ST = 6, SY = 188;
static const int SX[2] = { 256, 288 };

static int lastMask[6];
static int lastColon = -1, lastDay = -1;
static String lastStatus;

static void colon(bool on){
  uint16_t c = on ? cColon : cOff;
  int s = DT;
  T->fillRect(160 - s / 2, DY + DH * 30 / 100 - s / 2, s, s, c);
  T->fillRect(160 - s / 2, DY + DH * 70 / 100 - s / 2, s, s, c);
  scan(160 - s / 2, DY, s, DH);
}

static void redrawAll(){
  T->fillScreen(cBg);
  scan(0, 0, 320, 240);
  for (int i = 0; i < 6; i++) lastMask[i] = -1;
  lastColon = -1; lastDay = -1; lastStatus = "";
}

static void drawBottom(const char* l1, const char* l2, uint16_t c1){
  T->fillRect(0, 184, 250, 56, cBg);
  T->setTextDatum(TL_DATUM);
  T->setTextColor(c1, cBg);
  T->drawString(l1, 8, 188, 4);
  T->setTextColor(cDim, cBg);
  T->drawString(l2, 8, 216, 2);
  scan(0, 184, 250, 56);
}

static void render(){
  time_t now = time(nullptr);
  bool ok = now > 1700000000;
  struct timeval tv; gettimeofday(&tv, nullptr);
  bool colOn = !ok || tv.tv_usec < 500000;            // clignote : allume la 1re demi-seconde

  int m[6];
  struct tm l;
  if (ok){
    localtime_r(&now, &l);
    m[0] = SEG[l.tm_hour / 10]; m[1] = SEG[l.tm_hour % 10];
    m[2] = SEG[l.tm_min / 10];  m[3] = SEG[l.tm_min % 10];
    m[4] = SEG[l.tm_sec / 10];  m[5] = SEG[l.tm_sec % 10];
  } else for (int i = 0; i < 6; i++) m[i] = SEG_DASH;

  for (int i = 0; i < 4; i++)
    if (m[i] != lastMask[i]){ lastMask[i] = m[i]; digit(DX[i], DY, DW, DH, DT, m[i]); }
  if (showSec){
    for (int i = 4; i < 6; i++)
      if (m[i] != lastMask[i]){ lastMask[i] = m[i]; digit(SX[i - 4], SY, SW, SH, ST, m[i]); }
  } else if (lastMask[4] != -2){
    lastMask[4] = lastMask[5] = -2;
    T->fillRect(250, 184, 70, 56, cBg);
    scan(250, 184, 70, 56);
  }
  if ((int)colOn != lastColon){ lastColon = colOn; colon(colOn); }

  if (ok){
    if (l.tm_yday != lastDay){
      lastDay = l.tm_yday; lastStatus = "";
      static const char* J[7] = {"dimanche","lundi","mardi","mercredi","jeudi","vendredi","samedi"};
      static const char* M[12] = {"janvier","fevrier","mars","avril","mai","juin","juillet",
                                  "aout","septembre","octobre","novembre","decembre"};
      char b[40];
      snprintf(b, sizeof(b), "%d %s %d", l.tm_mday, M[l.tm_mon], l.tm_year + 1900);
      drawBottom(J[l.tm_wday], b, cAcc);
    }
  } else {
    String st = WiFi.status() == WL_CONNECTED ? "heure..." : millis() > 15000 ? "pas de WiFi" : "connexion WiFi...";
    if (st != lastStatus){ lastStatus = st; drawBottom(st.c_str(), gCfg.ssid, cDim); }
  }
}

// ---- menu (double toucher) ----------------------------------------------------------------
static void openMenu(){
  menuOn = true;
  menu.optOn[0] = showSec; menu.optOn[1] = crt;
  dmenuDraw(*T, menu);
}
static void menuTap(int x, int y){
  int r = dmenuTap(menu, x, y);
  if (r == DM_CLOSE){ menuOn = false; redrawAll(); return; }
  if (r == DM_THEME){ themeId = themeLoad(); loadColors(); }
  if (r == DM_BRIGHT) displaySetBrightness(brightLoad());
  if (r == DM_OPT0 || r == DM_OPT0 + 1){
    showSec = menu.optOn[0]; crt = menu.optOn[1];
    Preferences p; p.begin("horloge", false); p.putBool("sec", showSec); p.putBool("crt", crt); p.end();
  }
  if (r != DM_NONE) dmenuDraw(*T, menu);
}

void setup(){
  Serial.begin(921600);                 // meme vitesse que le lanceur : ICE INSTALLER reste connecte (ecran deporte)
  bootReturnToLauncherNext();                  // un redemarrage ramene au lanceur
  bootClaimName("horloge");
  chimePlay();                               // petites notes de demarrage (haut-parleur)
  cfgLoad();
  displayInit();                               // paysage 320 x 240
  T = &displayTft();
  themeId = themeLoad();
  { Preferences p; p.begin("horloge", true); showSec = p.getBool("sec", true); crt = p.getBool("crt", true); p.end(); }
  loadColors();
  redrawAll();
  render();

  WiFi.mode(WIFI_STA);
  WiFi.setTxPower(WIFI_POWER_11dBm);
  WiFi.begin(gCfg.ssid, gCfg.pass);
  configTzTime(gCfg.tz, NTP_SERVER, "time.nist.gov");   // SNTP resynchronise ensuite tout seul
  Serial.println("[horloge] HORLOGE v" APP_VERSION " pret");
}

void loop(){
  static Gesture g;
  int x = 0, y = 0;
  bool now = displayTouchRead(x, y);
  g.delayTap = !menuOn;                          // menu ouvert : toucher pris tout de suite
  switch (g.feed(now, x, y)){
    case GE_TAP:    if (menuOn) menuTap(g.tapX, g.tapY); break;
    case GE_DOUBLE: if (menuOn) menuTap(g.tapX, g.tapY); else openMenu(); break;   // OK seul ferme
    case GE_LONG:   bootOpenLauncherMenu(); break;
    default: break;
  }
  if (!menuOn) render();
  delay(20);
}
