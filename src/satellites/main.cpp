// ============================================================================
//  SATELLITES  —  satellites radioamateurs qui passent au-dessus de chez toi
//
//  Orbites : groupe « amateur » de Celestrak (relu toutes les 12 h), passages
//  calcules sur la carte (SGP4) pour le point de reference du lanceur.
//    - CIEL : la voute celeste vue d'en bas (centre = zenith, bord = horizon,
//      Nord en haut) avec les satellites au-dessus de l'horizon et leur trajet ;
//      toucher un satellite : sa fiche (position, distance, Doppler).
//    - PASSAGES : les prochains passages (heure, duree, hauteur maximale,
//      direction) ; toucher une ligne : ce passage dans le ciel.
//  Double toucher : reglages (noms, trajets, alerte sonore, hauteur minimale).
//  Appui long : retour au lanceur.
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
#include "bell.h"
#include "satdb.h"

SET_LOOP_TASK_STACK_SIZE(16 * 1024);

static const int W = 320, H = 240, BH = 24, TOP_H = 24;
static const int CX = 108, CY = 133, R = 101;           // voute celeste
static const int PX = 220;                              // colonne de droite
static const int ROWS = 13, ROW_H = 14, ROW_Y0 = 44;    // liste des passages
static const int MINEL[] = { 0, 10, 20, 30, 45 };
static const int NMINEL = sizeof(MINEL) / sizeof(MINEL[0]);

static TFT_eSPI* T;
static TFT_eSprite* spr;
static Palette P;
static uint8_t themeId;
static int oy = 0;                                      // bande en cours de dessin
static int screen = 0;                                  // 0 ciel, 1 passages
static int page = 0;
static bool menuOn = false, helpOn = false;
static bool nameOn = true, trackOn = true, alertOn = false;
static int minIdx = 1;
static char selName[16] = "";

// ---- donnees copiees a chaque rafraichissement (hors verrou ensuite) ------------------------------
static const int UP_MAX = 12;
struct Up { Sat s; SatLive l; };
static Up ups[UP_MAX];
static int nUp = 0;
static Sat nextSat; static bool hasNext = false;
static Sat selSat;  static bool hasSel = false; static SatLive selLive; static bool selUp = false;
static Sat rows[ROWS]; static int nRows = 0, nPasses = 0;
static int nList = 0, nDone = 0;
static char status[64] = "";

static uint16_t c565(uint32_t h){ return T->color565((h >> 16) & 255, (h >> 8) & 255, h & 255); }
static bool col(){ return themeId == TH_COLOR; }
static uint16_t elColor(float el){
  if (!col()) return c565(el >= 45 ? P.accent : el >= 20 ? P.text : P.dim);
  return c565(el >= 45 ? 0x30D158 : el >= 20 ? 0xFFD60A : 0xFF9F0A);
}
static uint16_t hotColor(){ return c565(col() ? 0xFF453A : P.alert); }

static const char* compass(float az){
  static const char* C[16] = { "N", "NNE", "NE", "ENE", "E", "ESE", "SE", "SSE", "S", "SSO", "SO", "OSO", "O", "ONO", "NO", "NNO" };
  int i = (int)floorf(fmodf(az + 371.25f, 360.0f) / 22.5f);
  return C[i & 15];
}
static void fmtTime(uint32_t t, char* b, size_t n){
  time_t tt = t; struct tm lt; localtime_r(&tt, &lt);
  snprintf(b, n, "%02d:%02d", lt.tm_hour, lt.tm_min);
}
static void fmtIn(int s, char* b, size_t n){           // "dans 5 min", "dans 2 h 05"
  if (s < 60) snprintf(b, n, "dans %d s", max(0, s));
  else if (s < 3600) snprintf(b, n, "dans %d min", (s + 59) / 60);
  else snprintf(b, n, "dans %d h %02d", s / 3600, (s % 3600) / 60);
}

// ---- dessin par bandes : coordonnees ecran, decalees de oy dans le sprite ---------------------------
static void text(const char* s, int x, int y, uint16_t c, int font = 1, uint8_t datum = TL_DATUM){
  if (y > oy + BH || y + 16 < oy) return;
  spr->setTextFont(font); spr->setTextSize(1); spr->setTextDatum(datum); spr->setTextColor(c, c);
  spr->drawString(s, x, y - oy);
}
static void line(int x1, int y1, int x2, int y2, uint16_t c){ spr->drawLine(x1, y1 - oy, x2, y2 - oy, c); }
static void circle(int x, int y, int r, uint16_t c){ spr->drawCircle(x, y - oy, r, c); }
static void disc(int x, int y, int r, uint16_t c){ spr->fillCircle(x, y - oy, r, c); }
static void box(int x, int y, int w, int h, uint16_t c){ spr->fillRect(x, y - oy, w, h, c); }

static void skyXY(float az, float el, int& x, int& y){
  float r = R * (90.0f - constrain(el, 0.0f, 90.0f)) / 90.0f, a = az * DEG_TO_RAD;
  x = CX + (int)lroundf(r * sinf(a)); y = CY - (int)lroundf(r * cosf(a));
}

static void drawTrack(const Sat& s, uint16_t c, bool thick, bool dashed){
  for (int i = 1; i < s.trkN; i++){
    if (dashed && (i & 1)) continue;
    int x1, y1, x2, y2;
    skyXY(s.trk[i - 1].az, s.trk[i - 1].el, x1, y1); skyXY(s.trk[i].az, s.trk[i].el, x2, y2);
    line(x1, y1, x2, y2, c);
    if (thick){ line(x1 + 1, y1, x2 + 1, y2, c); line(x1, y1 + 1, x2, y2 + 1, c); }
  }
  if (s.trkN >= 2){                                     // fleche : sens du passage (au coucher)
    int x, y; skyXY(s.trk[s.trkN - 1].az, s.trk[s.trkN - 1].el, x, y);
    circle(x, y, 2, c);
  }
}

static void drawWifi(int x, int y){                    // pointe en bas
  uint16_t on = c565(P.accent), off = c565(P.dim);
  bool ok = WiFi.status() == WL_CONNECTED;
  int rssi = ok ? WiFi.RSSI() : -100;
  int bars = !ok ? 0 : rssi > -60 ? 3 : rssi > -72 ? 2 : 1;
  disc(x, y, 1, ok ? on : off);
  for (int k = 1; k <= 3; k++){
    int r = 2 + k * 4;
    spr->drawArc(x, y - oy, r, r - 1, 135, 225, k <= bars ? on : off, c565(P.panel), false);
  }
  if (!ok) line(x - 8, y - 13, x + 7, y + 1, hotColor());
}

static void drawHeader(){
  uint16_t pan = c565(P.panel), acc = c565(P.accent), dim = c565(P.dim);
  box(0, 0, W, TOP_H, pan);
  line(0, TOP_H, W, TOP_H, c565(P.line));
  static const char* TABS[2] = { "CIEL", "PASSAGES" };
  static const int TX[2] = { 2, 70 }, TW[2] = { 64, 96 };
  for (int i = 0; i < 2; i++){
    if (i == screen){ spr->fillRoundRect(TX[i], 3 - oy, TW[i], 19, 4, c565(P.line)); }
    text(TABS[i], TX[i] + TW[i] / 2, 12, i == screen ? acc : dim, 2, MC_DATUM);
  }
  uint32_t now = time(nullptr);
  if (now > 1700000000){ char b[8]; fmtTime(now, b, sizeof(b)); text(b, 268, 12, c565(P.text), 2, MC_DATUM); }
  drawWifi(305, 19);
}

static void drawSky(){
  uint16_t dim = c565(P.dim), line_ = c565(P.line), txt = c565(P.text), hot = hotColor();
  // voute : horizon, 30 et 60 degres, axes
  circle(CX, CY, R, dim); circle(CX, CY, R * 2 / 3, line_); circle(CX, CY, R / 3, line_);
  line(CX - R, CY, CX + R, CY, line_); line(CX, CY - R, CX, CY + R, line_);
  text("N", CX, CY - R + 2, c565(P.accent), 1, TC_DATUM);
  text("S", CX, CY + R - 9, dim, 1, TC_DATUM);
  text("E", CX + R - 7, CY - 3, dim, 1, TL_DATUM);
  text("O", CX - R + 2, CY - 3, dim, 1, TL_DATUM);
  text("30", CX + 2, CY - R * 2 / 3 + 2, line_, 1); text("60", CX + 2, CY - R / 3 + 2, line_, 1);
  // trajets
  if (trackOn) for (int i = 0; i < nUp; i++) if (strcmp(ups[i].s.name, selName)) drawTrack(ups[i].s, line_, false, false);
  if (hasSel) drawTrack(selSat, hot, true, !selUp);
  if (hasSel && !selUp && selSat.trkN){                 // passage a venir : point de lever
    int x, y; skyXY(selSat.trk[0].az, selSat.trk[0].el, x, y); disc(x, y, 3, hot);
  }
  // satellites
  for (int i = nUp - 1; i >= 0; i--){
    const Up& u = ups[i];
    if (u.l.el < -1) continue;
    int x, y; skyXY(u.l.az, u.l.el, x, y);
    bool sel = !strcmp(u.s.name, selName);
    uint16_t c = sel ? hot : elColor(u.l.el);
    if (sel){ circle(x, y, 7, hot); circle(x, y, 8, hot); }
    disc(x, y, 3, c);
    if (nameOn || sel){
      char n[11]; strlcpy(n, u.s.name, sizeof(n));
      int tx = x + 6 + (int)strlen(n) * 6 > PX - 2 ? x - 6 : x + 6;
      text(n, tx, y - 4, sel ? hot : txt, 1, tx < x ? TR_DATUM : TL_DATUM);
    }
  }
}

static void drawWrapped(const char* s, int x, int y, int chars, int lines, uint16_t c){
  char b[24];
  int n = strlen(s), p = 0;
  for (int l = 0; l < lines && p < n; l++){
    int k = min(chars, n - p);
    if (p + k < n){ int sp = k; while (sp > 0 && s[p + sp] != ' ') sp--; if (sp > 0) k = sp; }
    memcpy(b, s + p, k); b[k] = 0;
    text(b, x, y + l * 10, c); p += k; while (s[p] == ' ') p++;
  }
}

static void drawPanel(){
  uint16_t acc = c565(P.accent), dim = c565(P.dim), txt = c565(P.text), hot = hotColor();
  uint32_t now = time(nullptr);
  int x = PX, y = TOP_H + 6;
  char b[40];
  if (hasSel){
    text(selSat.name, x, y, hot); y += 13;
    if (selUp){
      snprintf(b, sizeof(b), "az  %3.0f %s", selLive.az, compass(selLive.az)); text(b, x, y, txt); y += 11;
      snprintf(b, sizeof(b), "haut %2.0f deg", selLive.el); text(b, x, y, elColor(selLive.el)); y += 11;
      snprintf(b, sizeof(b), "dist %.0f km", selLive.distKm); text(b, x, y, txt); y += 11;
      snprintf(b, sizeof(b), "alt  %.0f km", selLive.altKm); text(b, x, y, txt); y += 11;
      snprintf(b, sizeof(b), "%s %.1f km/s", selLive.rate > 0 ? "s'eloigne" : "approche", fabsf(selLive.rate));
      text(b, x, y, dim); y += 15;
      text("Doppler", x, y, acc); y += 11;
      snprintf(b, sizeof(b), "145,9 %+.1f kHz", -selLive.rate / 299792.458f * 145.9e3f); text(b, x, y, txt); y += 11;
      snprintf(b, sizeof(b), "435,0 %+.1f kHz", -selLive.rate / 299792.458f * 435.0e3f); text(b, x, y, txt); y += 15;
      int left = (int)selSat.end - (int)now;
      snprintf(b, sizeof(b), "fin dans %d:%02d", max(0, left) / 60, max(0, left) % 60); text(b, x, y, txt); y += 11;
      char t[8]; fmtTime(selSat.top, t, sizeof(t));
      snprintf(b, sizeof(b), "max %.0f a %s", selSat.maxEl, t); text(b, x, y, dim);
    } else if (selSat.start != NO_PASS && selSat.start){
      text("prochain passage", x, y, acc); y += 13;
      char a[8], z[8]; fmtTime(selSat.start, a, sizeof(a)); fmtTime(selSat.end, z, sizeof(z));
      snprintf(b, sizeof(b), "%s -> %s", a, z); text(b, x, y, txt); y += 11;
      fmtIn((int)selSat.start - (int)now, b, sizeof(b)); text(b, x, y, txt); y += 11;
      snprintf(b, sizeof(b), "max %.0f deg", selSat.maxEl); text(b, x, y, elColor(selSat.maxEl)); y += 11;
      snprintf(b, sizeof(b), "lever   %s", compass(selSat.azS)); text(b, x, y, txt); y += 11;
      snprintf(b, sizeof(b), "coucher %s", compass(selSat.azE)); text(b, x, y, txt); y += 15;
      text("point rouge : lever", x, y, dim);
    } else text("pas de passage 24 h", x, y, dim);
    text("toucher : fermer", x, H - 12, dim);
    return;
  }
  snprintf(b, sizeof(b), "VISIBLES : %d", nUp); text(b, x, y, acc); y += 13;
  for (int i = 0; i < nUp && i < 6; i++){
    char n[17]; strlcpy(n, ups[i].s.name, sizeof(n));
    text(n, x, y, elColor(ups[i].l.el)); y += 10;
    snprintf(b, sizeof(b), " %2.0f deg %s", ups[i].l.el, compass(ups[i].l.az)); text(b, x, y, dim); y += 12;
  }
  if (!nUp){ text("aucun", x, y, dim); y += 14; }
  if (hasNext && y < H - 62){
    y += 4;
    text("PROCHAIN", x, y, acc); y += 13;
    char n[17]; strlcpy(n, nextSat.name, sizeof(n)); text(n, x, y, txt); y += 10;
    fmtIn((int)nextSat.start - (int)now, b, sizeof(b)); text(b, x, y, dim); y += 10;
    snprintf(b, sizeof(b), "max %.0f deg", nextSat.maxEl); text(b, x, y, elColor(nextSat.maxEl)); y += 10;
  }
  drawWrapped(status, x, H - 22, 16, 2, dim);
}

static void drawList(){
  uint16_t acc = c565(P.accent), dim = c565(P.dim), txt = c565(P.text), pan = c565(P.panel);
  uint32_t now = time(nullptr);
  char b[64];
  snprintf(b, sizeof(b), "PROCHAINS PASSAGES (plus de %d deg)", MINEL[minIdx]); text(b, 4, TOP_H + 5, acc);
  text("debut  duree max  direction  satellite", 4, TOP_H + 18 - 1, dim);
  for (int i = 0; i < nRows; i++){
    const Sat& s = rows[i];
    int y = ROW_Y0 + i * ROW_H;
    bool on = s.start <= now;
    bool sel = !strcmp(s.name, selName);
    if (on || sel) box(0, y - 2, W, ROW_H - 1, pan);
    char a[8]; fmtTime(s.start, a, sizeof(a));
    char n[17]; strlcpy(n, s.name, sizeof(n));
    char dir[10]; snprintf(dir, sizeof(dir), "%s>%s", compass(s.azS), compass(s.azE));
    snprintf(b, sizeof(b), "%s %3d' %3.0f  %-8s %s", on ? "maint" : a, (int)((s.end - s.start + 30) / 60), s.maxEl, dir, n);
    text(b, 4, y, sel ? hotColor() : on ? c565(P.accent) : s.maxEl >= 20 ? txt : dim);
    disc(W - 6, y + 3, 2, elColor(s.maxEl));
  }
  if (!nRows) drawWrapped(nList ? "aucun passage dans les 24 h" : status, 4, ROW_Y0, 50, 2, dim);
  int pages = max(1, (nPasses + ROWS - 1) / ROWS);
  snprintf(b, sizeof(b), "page %d / %d", page + 1, pages); text(b, W / 2, H - 9, dim, 1, TC_DATUM);
  if (page > 0) text("<", 14, H - 17, acc, 2, TC_DATUM);
  if (page < pages - 1) text(">", W - 14, H - 17, acc, 2, TC_DATUM);
}

static void render(){
  uint16_t bg = c565(P.bg);
  for (oy = 0; oy < H; oy += BH){
    spr->fillSprite(bg);
    drawHeader();
    if (screen == 0){ drawSky(); drawPanel(); } else drawList();
    spr->pushSprite(0, oy);
  }
}

// ---- copie des donnees (verrou), positions actuelles, alerte ------------------------------------
static void gather(){
  uint32_t now = time(nullptr);
  int up = 0; hasNext = false; hasSel = false; nRows = 0; nPasses = 0;
  if (satdbLock(200)){
    Sat* L = satdbList();
    nList = satdbCount(); nDone = satdbDone();
    int skip = page * ROWS;
    for (int i = 0; L && i < nList; i++){
      const Sat& s = L[i];
      if (selName[0] && !strcmp(s.name, selName)){ selSat = s; hasSel = true; }
      if (!s.start || s.start == NO_PASS || s.end < now) continue;
      if (s.start <= now && up < UP_MAX) ups[up++].s = s;
      if (s.start > now && !hasNext){ nextSat = s; hasNext = true; }
      if (nPasses >= skip && nRows < ROWS) rows[nRows++] = s;
      nPasses++;
    }
    strlcpy(status, satdbStatus(), sizeof(status));
    satdbUnlock();
  } else return;                                        // la tache ecrit : on garde l'image d'avant
  nUp = 0;
  for (int i = 0; i < up; i++){
    if (!satdbNow(ups[i].s, now, ups[i].l)) continue;
    if (ups[i].l.el < -0.5f) continue;
    if (nUp != i) ups[nUp] = ups[i];
    nUp++;
  }
  for (int i = 1; i < nUp; i++){                        // les plus hauts d'abord
    Up t = ups[i]; int j = i;
    while (j > 0 && ups[j - 1].l.el < t.l.el){ ups[j] = ups[j - 1]; j--; }
    ups[j] = t;
  }
  selUp = false;
  if (hasSel && selSat.start != NO_PASS && selSat.start && selSat.start <= now && now <= selSat.end)
    selUp = satdbNow(selSat, now, selLive) && selLive.el >= -0.5f;
  // alerte : un satellite se leve (une fois par passage)
  static char prev[UP_MAX][16]; static int nPrev = 0; static bool primed = false;
  bool ring = false;
  for (int i = 0; i < nUp; i++){
    bool seen = false;
    for (int k = 0; k < nPrev; k++) if (!strcmp(prev[k], ups[i].s.name)) seen = true;
    if (!seen && primed) ring = true;
  }
  for (int i = 0; i < nUp; i++) strlcpy(prev[i], ups[i].s.name, 16);
  nPrev = nUp;
  if (nDone >= nList && nList) primed = true;           // pas de sonnerie pendant le premier calcul
  if (ring && alertOn){ bellRing(1); Serial.println("[sat] alerte : un satellite se leve"); }
}

// ---- reglages -------------------------------------------------------------------------------------
static DMenu menu = { "SATELLITES v" APP_VERSION, 3, { "Noms", "Trajets", "Alerte" }, { true, true, false },
                      "HAUTEUR MINIMALE DU PASSAGE (degres)", NMINEL, { "0", "10", "20", "30", "45" }, 1, true };
static void savePrefs(){
  Preferences p; p.begin("sats", false);
  p.putBool("name", nameOn); p.putBool("trk", trackOn); p.putBool("alert", alertOn); p.putUChar("min", minIdx);
  p.end();
}
static void drawMenu(){
  menu.optOn[0] = nameOn; menu.optOn[1] = trackOn; menu.optOn[2] = alertOn; menu.choice = minIdx;
  dmenuDraw(*T, menu);
}
static void drawHelp(){
  uint16_t bg = c565(P.bg), pan = c565(P.panel), txt = c565(P.text), dim = c565(P.dim), acc = c565(P.accent), ln = c565(P.line);
  T->fillScreen(bg);
  T->fillRect(0, 0, W, 30, pan); T->drawFastHLine(0, 30, W, ln);
  T->setTextDatum(ML_DATUM); T->setTextColor(acc, pan); T->drawString("AIDE", 8, 15, 2);
  T->fillRoundRect(252, 4, 62, 23, 4, ln); T->drawRoundRect(252, 4, 62, 23, 4, acc);
  T->setTextDatum(MC_DATUM); T->setTextColor(acc, ln); T->drawString("OK", 283, 16, 2);
  T->setTextDatum(TL_DATUM);
  static const char* L[] = {
    "CIEL : le ciel vu d'en dessous. Centre = au-dessus",
    "de ta tete, cercle = horizon, Nord en haut,",
    "cercles a 30 et 60 degres de hauteur.",
    "Points : satellites visibles (couleur = hauteur),",
    "lignes : leur trajet ; le petit rond = coucher.",
    "Toucher un satellite : sa fiche (distance, Doppler",
    "a 145,9 et 435 MHz). Toucher ailleurs : fermer.",
    "",
    "PASSAGES : les prochains passages au-dessus de la",
    "hauteur minimale. duree en minutes, max = hauteur",
    "maximale. Toucher une ligne : ce passage dans le ciel.",
    "",
    "Alerte : un ding quand un satellite se leve.",
    "Orbites : Celestrak, groupe amateur (toutes les 12 h).",
  };
  for (int i = 0; i < (int)(sizeof(L) / sizeof(L[0])); i++){
    T->setTextColor(L[i][0] && i != 7 && i != 11 ? txt : dim, bg);
    T->drawString(L[i], 6, 38 + i * 14, 1);
  }
}
static void openMenu(){ menuOn = true; drawMenu(); }
static void closeMenu(){
  menuOn = false;
  themeId = themeLoad(); P = PALS[themeId]; displaySetBacklight(P.backlight);
  gather(); render();
}
static void menuTap(int x, int y){
  if (helpOn){ if (y < 34 && x >= 240){ helpOn = false; drawMenu(); } return; }
  int r = dmenuTap(menu, x, y);
  switch (r){
    case DM_CLOSE: closeMenu(); return;
    case DM_HELP:  helpOn = true; drawHelp(); return;
    case DM_CHOICE: minIdx = menu.choice; satdbSetMinEl(MINEL[minIdx]); page = 0; savePrefs(); break;
    case DM_NONE: return;
    default:
      nameOn = menu.optOn[0]; trackOn = menu.optOn[1]; alertOn = menu.optOn[2];
      if (r == DM_OPT0 + 2 && alertOn) bellRing(1);     // essai du son
      savePrefs();
  }
  drawMenu();
}

static void tap(int x, int y){
  if (menuOn){ menuTap(x, y); return; }
  if (y < TOP_H + 4){                                   // onglets
    if (x < 68) screen = 0; else if (x < 170) screen = 1;
    gather(); render(); return;
  }
  if (screen == 1){
    if (y >= H - 26){                                   // pages
      int pages = max(1, (nPasses + ROWS - 1) / ROWS);
      if (x < 80 && page > 0) page--;
      else if (x > W - 80 && page < pages - 1) page++;
      gather(); render(); return;
    }
    int i = (y - ROW_Y0 + 2) / ROW_H;
    if (y >= ROW_Y0 - 2 && i >= 0 && i < nRows){
      strlcpy(selName, rows[i].name, sizeof(selName));
      screen = 0; gather(); render();
    }
    return;
  }
  // ciel : le satellite le plus proche du doigt
  int best = -1, bd = 22 * 22;
  for (int i = 0; i < nUp; i++){
    int sx, sy; skyXY(ups[i].l.az, ups[i].l.el, sx, sy);
    int d = (sx - x) * (sx - x) + (sy - y) * (sy - y);
    if (d < bd){ bd = d; best = i; }
  }
  if (best >= 0 && strcmp(ups[best].s.name, selName)) strlcpy(selName, ups[best].s.name, sizeof(selName));
  else selName[0] = 0;
  gather(); render();
}

void setup(){
  Serial.begin(921600);
  bootReturnToLauncherNext();
  bootClaimName("satellites");
  chimePlay();
  cfgLoad();
  displayInit();
  T = &displayTft();
  themeId = themeLoad();
  P = PALS[themeId];
  displaySetBacklight(P.backlight);
  { Preferences p; p.begin("sats", true);
    nameOn = p.getBool("name", true); trackOn = p.getBool("trk", true); alertOn = p.getBool("alert", false);
    minIdx = constrain((int)p.getUChar("min", 1), 0, NMINEL - 1); p.end(); }
  spr = new TFT_eSprite(T);
  spr->setColorDepth(16);
  spr->createSprite(W, BH);
  T->fillScreen(c565(P.bg));
  T->setTextDatum(MC_DATUM);
  T->setTextColor(c565(P.accent), c565(P.bg));
  T->drawString("SATELLITES v" APP_VERSION, W / 2, H / 2 - 14, 4);
  T->setTextColor(c565(P.dim), c565(P.bg));
  T->drawString("connexion WiFi...", W / 2, H / 2 + 14, 2);

  WiFi.mode(WIFI_STA);
  WiFi.setTxPower(WIFI_POWER_11dBm);
  WiFi.begin(gCfg.ssid, gCfg.pass);
  uint32_t t0 = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - t0 < 12000) delay(50);
  WiFi.setSleep(false);
  configTzTime(gCfg.tz, NTP_SERVER, "time.nist.gov");
  t0 = millis();
  while (time(nullptr) < 1700000000 && millis() - t0 < 8000) delay(50);

  satdbSetMinEl(MINEL[minIdx]);
  satdbBegin(gCfg.lat, gCfg.lon);
  gather(); render();
  Serial.printf("[sat] SATELLITES v" APP_VERSION " pret, %s, %u Ko libres (bloc max %u Ko)\n",
                time(nullptr) > 1700000000 ? "heure OK" : "sans heure", ESP.getFreeHeap() / 1024,
                heap_caps_get_largest_free_block(MALLOC_CAP_8BIT) / 1024);
}

void loop(){
  static Gesture g;
  static uint32_t tDraw = 0, tLog = 0, tWifi = 0;
  int x = 0, y = 0;
  bool down = displayTouchRead(x, y);
  g.delayTap = !menuOn;
  switch (g.feed(down, x, y)){
    case GE_TAP:    tap(g.tapX, g.tapY); break;
    case GE_DOUBLE: if (menuOn) menuTap(g.tapX, g.tapY); else openMenu(); break;
    case GE_LONG:   bootOpenLauncherMenu(); break;
    default: break;
  }
  if (millis() - tDraw > 2000){                         // rafraichi toutes les 2 s
    tDraw = millis();
    gather();
    if (!menuOn) render();
  }
  if (WiFi.status() != WL_CONNECTED && millis() - tWifi > 15000){ tWifi = millis(); WiFi.reconnect(); }
  if (millis() - tLog > 60000){
    tLog = millis();
    Serial.printf("[sat] %d visibles, %d / %d calcules, %s, %u Ko libres\n", nUp, nDone, nList, status,
                  ESP.getFreeHeap() / 1024);
  }
  delay(15);
}
