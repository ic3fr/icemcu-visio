// ============================================================================
//  AIS  —  bateaux autour des Sables d'Olonne sur une carte, pour NiceMCU-32S
//
//  Meme principe qu'AVIONS : carte vectorielle embarquee (cotes, frontieres,
//  villes : Natural Earth, GeoNames ; code et cache SD d'AVIONS), et par-dessus
//  les navires recus en direct par AIS (AISStream.io, flux WebSocket) :
//  icone selon le type (cargo, petrolier, passagers, peche, voilier...), orientee
//  selon le cap, traine, nom et vitesse.
//
//  Toucher : un bateau = sa fiche (toucher ailleurs pour la fermer) ;
//            double toucher = reglages (portee, etiquettes), fermes par OK ;
//            appui long (5 s) = revenir au lanceur.
//  Portee : 10, 20, 30 (defaut), 50, 100 ou 200 km du centre au bord de l'ecran.
//  Cle AISStream (gratuite) : a saisir dans ICE INSTALLER.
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
#include "../avions/sdview.h"
#include "../avions/vecmap.h"
#include "ships.h"
#include "dmenu.h"
#include "chime.h"

SET_LOOP_TASK_STACK_SIZE(16 * 1024);

// point de reference : port des Sables d'Olonne
static const double SITE_LAT = 46.4964, SITE_LON = -1.7837;
static const char* SITE_NAME = "Les Sables d'Olonne";

static TFT_eSPI* T;
static TFT_eSprite* spr;
static const int W = 320, H = 240, BH = 24;
static const int RANGES[] = { 10, 20, 30, 50, 100, 200 };
static const int NR = sizeof(RANGES) / sizeof(RANGES[0]);

static Palette P;
static uint8_t themeId;
static int rIdx = 2;
static double zoom, mpp;
static long vx0, vy0;
static bool viewOk = false, menuOn = false, helpOn = false;
static bool nameOn = true, speedOn = true, mooredOn = true;   // etiquettes, bateaux a quai / au mouillage
static int menuR0 = -1;
static uint32_t selMmsi = 0;
static const int FICHE_H = 60;
static String status;

static uint16_t c565(uint32_t h){ return T->color565((h >> 16) & 255, (h >> 8) & 255, h & 255); }
static int radiusKm(){ return max(5, (int)(200.0 * mpp / 1000.0 + 0.5)); }   // demi-diagonale de l'ecran

static void toScreen(float lat, float lon, int& x, int& y){
  x = (int)(lonToPx(lon, zoom) - vx0);
  y = (int)(latToPy(lat, zoom) - vy0);
}

static bool stopped(const Ship& s){ return s.nav == 1 || s.nav == 5 || s.sog < 0.5f; }   // mouillage, amarre, arret

// couleur selon le type (theme Couleurs) ; sinon couleur du theme ; bateaux arretes en gris
static const uint32_t KIND_COL[SK_N] = { 0xAEAEB2, 0x30D158, 0xFF453A, 0x0A84FF, 0xFF9F0A, 0xFFFFFF,
                                         0xBF5AF2, 0xFFD60A, 0x8E8E5A, 0xFF375F, 0x64D2FF };
static uint16_t shipColor(const Ship& s){
  if (themeId != TH_COLOR) return c565(stopped(s) ? P.dim : P.accent);
  return c565(stopped(s) ? 0x6E6E73 : KIND_COL[s.kind]);
}

// icone tournee selon le cap (0 = nord). Coordonnees locales : x a droite du bateau, y vers l'avant.
static void drawBoat(TFT_eSPI* g, int x, int y, float hdg, uint8_t kind, bool stop, uint16_t c){
  if (hdg < 0){ g->drawCircle(x, y, 3, c); g->fillCircle(x, y, 1, c); return; }   // cap inconnu
  float a = hdg * DEG_TO_RAD, ca = cosf(a), sa = sinf(a);
  auto X = [&](float lx, float ly){ return x + (int)roundf(lx * ca + ly * sa); };
  auto Y = [&](float lx, float ly){ return y + (int)roundf(lx * sa - ly * ca); };
  auto tri = [&](float x1, float y1, float x2, float y2, float x3, float y3){
    g->fillTriangle(X(x1, y1), Y(x1, y1), X(x2, y2), Y(x2, y2), X(x3, y3), Y(x3, y3), c); };
  float L = kind == SK_CARGO || kind == SK_TANKER || kind == SK_PASSENGER ? 1.25f : kind == SK_PLEASURE || kind == SK_SAIL ? 0.8f : 1.0f;
  if (kind == SK_SAIL){                                   // voilier : coque fine + voile
    tri(0, 7 * L, -2.2f * L, -5 * L, 2.2f * L, -5 * L);
    g->drawLine(X(0, 4 * L), Y(0, 4 * L), X(4.5f * L, -3 * L), Y(4.5f * L, -3 * L), c);
    g->drawLine(X(0, 4 * L), Y(0, 4 * L), X(0, -3 * L), Y(0, -3 * L), c);
    return;
  }
  // coque : etrave pointue, poupe carree
  tri(0, 8 * L, -3 * L, 3 * L, 3 * L, 3 * L);
  tri(-3 * L, 3 * L, 3 * L, 3 * L, 3 * L, -6 * L);
  tri(-3 * L, 3 * L, 3 * L, -6 * L, -3 * L, -6 * L);
  if (stop) return;
  if (kind == SK_FISHING){ g->drawLine(X(0, -6 * L), Y(0, -6 * L), X(0, -11 * L), Y(0, -11 * L), c); }   // filet
  if (kind == SK_TUG || kind == SK_SAR || kind == SK_MILITARY) g->drawCircle(x, y, (int)(9 * L), c);
}

// ---- dessin dans la bande ------------------------------------------------------------------------
static void drawOverlay(int oy){
  uint16_t cText = c565(P.text), cDim = c565(P.dim), cHot = c565(themeId == TH_COLOR ? P.hot : P.alert);
  spr->setTextFont(1);
  spr->setTextDatum(TL_DATUM);
  for (int i = gShipN - 1; i >= 0; i--){                  // traines
    const Ship& s = gShips[i];
    if (!mooredOn && stopped(s) && s.mmsi != selMmsi) continue;
    int x, y; toScreen(s.lat, s.lon, x, y);
    int lx = x, ly = y;
    for (int t = 0; t < s.trailN; t++){
      int tx, ty; toScreen(s.tLat[t], s.tLon[t], tx, ty);
      spr->drawLine(lx, ly - oy, tx, ty - oy, cDim);
      lx = tx; ly = ty;
    }
  }
  // bateau choisi : pointilles selon sa route, repere toutes les 10 minutes
  for (int i = 0; i < gShipN; i++){
    const Ship& s = gShips[i];
    if (s.mmsi != selMmsi || s.cog < 0 || stopped(s)) continue;
    int x, y; toScreen(s.lat, s.lon, x, y);
    float a = s.cog * DEG_TO_RAD, dx = sinf(a), dy = -cosf(a);
    for (int d = 14; d < 900; d += 9){
      int x1 = x + (int)(dx * d), y1 = y + (int)(dy * d), x2 = x + (int)(dx * (d + 5)), y2 = y + (int)(dy * (d + 5));
      if ((x1 < -5 && x2 < -5) || (x1 > W + 5 && x2 > W + 5) || (y1 < -5 && y2 < -5) || (y1 > H + 5 && y2 > H + 5)) break;
      spr->drawLine(x1, y1 - oy, x2, y2 - oy, cHot);
    }
    float pxPerMin = s.sog * 1.852f * 1000.0f / 60.0f / mpp;
    for (int m = 10; m <= 120; m += 10){
      float d = pxPerMin * m;
      if (d < 18) continue;
      int tx = x + (int)(dx * d), ty = y + (int)(dy * d);
      if (tx < -10 || tx > W + 10 || ty < -10 || ty > H + 10) break;
      spr->fillCircle(tx, ty - oy, 3, cHot);
      spr->setTextColor(cHot);
      char t[8]; snprintf(t, sizeof(t), "%d'", m);
      spr->drawString(t, tx + 5, ty - oy - 3);
    }
  }
  for (int i = gShipN - 1; i >= 0; i--){                  // bateaux, les plus proches dessus
    const Ship& s = gShips[i];
    bool sel = s.mmsi == selMmsi;
    if (!mooredOn && stopped(s) && !sel) continue;
    int x, y; toScreen(s.lat, s.lon, x, y);
    if (x < -20 || x > W + 20 || y < -20 || y > H + 20) continue;
    uint16_t c = shipColor(s);
    if (sel){ spr->drawCircle(x, y - oy, 12, cHot); spr->drawCircle(x, y - oy, 13, cHot); }
    float hd = s.hdg >= 0 ? s.hdg : s.cog;
    drawBoat(spr, x, y - oy, hd, s.kind, stopped(s), c);
    if ((i < 12 || sel) && !(stopped(s) && !sel && i >= 6)){   // etiquettes : les plus proches
      int tx = x + 9, ty = y - oy - 9;
      if (nameOn){
        spr->setTextColor(sel ? cHot : cText);
        spr->drawString(s.name[0] ? s.name : String(s.mmsi).c_str(), tx, ty);
        ty += 9;
      }
      if (speedOn && !stopped(s)){
        char b[12]; snprintf(b, sizeof(b), "%.1f nd", s.sog);
        spr->setTextColor(themeId == TH_COLOR ? c565(0xFFD60A) : cDim);
        spr->drawString(b, tx, ty);
      }
    }
  }
  // point de reference : port des Sables
  spr->drawFastHLine(W / 2 - 6, H / 2 - oy, 13, cHot);
  spr->drawFastVLine(W / 2, H / 2 - 6 - oy, 13, cHot);
  spr->drawCircle(W / 2, H / 2 - oy, 3, cHot);

  if (oy + BH > H - 14){                                  // echelle et credits
    static const int STEPS[] = {1, 2, 5, 10, 20, 50, 100, 200};
    int km = 1;
    for (int st : STEPS) if (st * 1000.0 / mpp <= 90) km = st;
    int len = (int)(km * 1000.0 / mpp), y = H - 6 - oy;
    spr->drawFastHLine(6, y, len, cText);
    spr->drawFastVLine(6, y - 3, 4, cText);
    spr->drawFastVLine(6 + len, y - 3, 4, cText);
    char b[12]; snprintf(b, sizeof(b), "%d km", km);
    spr->setTextColor(cText); spr->drawString(b, 10 + len, y - 4);
    spr->setTextDatum(BR_DATUM); spr->setTextColor(cDim);
    spr->drawString("AISStream, Natural Earth", W - 3, H - 2 - oy);
    spr->setTextDatum(TL_DATUM);
  }
  if (oy < 12){                                           // en haut : nombre de bateaux
    char b[48];
    snprintf(b, sizeof(b), "%d bateau%s  -  %s", gShipN, gShipN > 1 ? "x" : "", SITE_NAME);
    spr->setTextColor(cDim); spr->drawString(b, 4, 3 - oy);
  }
  if (status.length() && oy < 120 && oy + BH > 36){
    spr->setTextDatum(TC_DATUM); spr->setTextColor(cHot);
    spr->drawString(status, W / 2, 36 - oy);
    spr->setTextDatum(TL_DATUM);
  }
  // fiche du bateau choisi
  const Ship* s = nullptr;
  for (int i = 0; i < gShipN && selMmsi; i++) if (gShips[i].mmsi == selMmsi) s = &gShips[i];
  if (s && oy + BH > H - FICHE_H){
    int y0 = H - FICHE_H - oy;
    spr->fillRect(0, y0, W, FICHE_H, c565(P.panel));
    spr->drawFastHLine(0, y0, W, c565(P.line));
    char b[80];
    spr->setTextColor(cHot);
    spr->drawString(s->name[0] ? s->name : "(nom inconnu)", 6, y0 + 4, 2);
    spr->setTextColor(cText);
    snprintf(b, sizeof(b), "%s  MMSI %lu  %s", shipKindName(s->kind), (unsigned long)s->mmsi, s->cs);
    spr->drawString(b, 6, y0 + 22, 1);
    static const char* const NAV[16] = { "en route", "au mouillage", "non maitre", "manoeuvre restreinte", "tirant d'eau",
      "amarre", "echoue", "en peche", "a la voile", "", "", "", "", "", "", "" };
    snprintf(b, sizeof(b), "%.1f nd (%d km/h)  route %s  %s", s->sog, (int)(s->sog * 1.852f),
             s->cog < 0 ? "--" : String((int)s->cog).c_str(), NAV[s->nav & 15]);
    spr->drawString(b, 6, y0 + 33, 1);
    spr->setTextColor(themeId == TH_COLOR ? c565(0x64D2FF) : c565(P.accent));
    snprintf(b, sizeof(b), "destination : %s", s->dest[0] ? s->dest : "inconnue");
    spr->drawString(b, 6, y0 + 44, 1);
    spr->setTextColor(cDim);
    snprintf(b, sizeof(b), "%s%.1f km des Sables", s->len ? (String(s->len) + " m  -  ").c_str() : "", s->distKm);
    spr->setTextDatum(TR_DATUM); spr->drawString(b, W - 6, y0 + 8, 1); spr->setTextDatum(TL_DATUM);
  }
}

static void render(){
  uint16_t* buf = (uint16_t*)spr->getPointer();
  uint16_t bg = c565(P.bg);
  for (int oy = 0; oy < H; oy += BH){
    if (viewOk && sdviewRead(oy, BH, buf)){
      for (int i = 0; i < W * BH; i++) buf[i] = (buf[i] >> 8) | (buf[i] << 8);
    } else spr->fillSprite(bg);
    drawOverlay(oy);
    spr->pushSprite(0, oy);
  }
}

// ---- carte ---------------------------------------------------------------------------------------
static void showBand(int y, int h, uint16_t* px){ displayPushRgb565(0, y, W, h, px); }
static void buildView(){
  double mppWanted = RANGES[rIdx] * 1000.0 / (W / 2);
  zoom = log2(156543.03 * cos(SITE_LAT * PI / 180.0) / mppWanted);
  vx0 = (long)lonToPx(SITE_LON, zoom) - W / 2;
  vy0 = (long)latToPy(SITE_LAT, zoom) - H / 2;
  mpp = metersPerPixel(SITE_LAT, zoom);
  if (!sdviewSdOk()){ viewOk = false; status = "pas de carte SD : pas de fond de carte"; return; }
  viewOk = vecBuildView(*spr, vx0, vy0, zoom, themeId, showBand);
  if (!viewOk) status = "fond de carte indisponible";
}
static void setRange(int i){
  i = constrain(i, 0, NR - 1);
  if (i == rIdx) return;
  rIdx = i;
  Preferences p; p.begin("ais", false); p.putUChar("r", rIdx); p.end();
}

// ---- reseau : flux AIS dans une tache a part (coeur 0) --------------------------------------------
static void netTask(void*){
  for (;;){ shipsLoop(); vTaskDelay(pdMS_TO_TICKS(10)); }
}

// ---- reglages (double toucher) -------------------------------------------------------------------
static DMenu menu = { "AIS v" APP_VERSION, 3, { "Noms", "Vitesse", "A quai" }, { true, true, true },
                      "PORTEE (km, du centre au bord)", NR, { "10", "20", "30", "50", "100", "200" }, 2, true };
static void drawMenu(){
  menu.optOn[0] = nameOn; menu.optOn[1] = speedOn; menu.optOn[2] = mooredOn;
  menu.choice = rIdx;
  dmenuDraw(*T, menu);
}
static void drawHelp(){
  uint16_t bg = c565(P.bg), cPanel = c565(P.panel), cText = c565(P.text), cDim = c565(P.dim),
           cAcc = c565(P.accent), cLine = c565(P.line), cHot = c565(themeId == TH_COLOR ? P.hot : P.alert);
  bool col = themeId == TH_COLOR;
  T->fillScreen(bg);
  T->fillRect(0, 0, W, 30, cPanel);
  T->drawFastHLine(0, 30, W, cLine);
  T->setTextDatum(ML_DATUM); T->setTextColor(cAcc, cPanel); T->drawString("LEGENDE", 8, 15, 2);
  T->fillRoundRect(252, 4, 62, 23, 4, cLine); T->drawRoundRect(252, 4, 62, 23, 4, cAcc);
  T->setTextDatum(MC_DATUM); T->setTextColor(cAcc, cLine); T->drawString("OK", 283, 16, 2);
  T->setTextDatum(TL_DATUM); T->setTextColor(cDim, bg);
  T->drawString(col ? "NAVIRES (couleur = type, l'avant montre le cap)" : "NAVIRES (theme Couleurs : couleur = type)", 8, 36, 1);
  static const uint8_t KL[10] = { SK_CARGO, SK_TANKER, SK_PASSENGER, SK_FISHING, SK_SAIL, SK_PLEASURE, SK_TUG, SK_SAR, SK_MILITARY, SK_OTHER };
  for (int i = 0; i < 10; i++){
    int x = 16 + (i % 2) * 156, y = 56 + (i / 2) * 21;
    uint16_t c = col ? c565(KIND_COL[KL[i]]) : cAcc;
    drawBoat(T, x, y, 45, KL[i], false, c);
    T->setTextColor(cText, bg); T->drawString(shipKindName(KL[i]), x + 16, y - 4, 1);
  }
  int y = 166;
  drawBoat(T, 16, y, 45, SK_CARGO, true, col ? c565(0x6E6E73) : c565(P.dim));
  T->setTextColor(cText, bg); T->drawString("a quai / au mouillage", 32, y - 4, 1);
  T->drawCircle(172, y, 3, cAcc); T->fillCircle(172, y, 1, cAcc);
  T->drawString("cap inconnu", 186, y - 4, 1);
  y += 20; T->drawCircle(16, y, 7, cHot); T->drawCircle(16, y, 8, cHot);
  T->drawString("bateau choisi (fiche en bas)", 32, y - 4, 1);
  y += 20; T->drawFastHLine(10, y, 13, cHot); T->drawFastVLine(16, y - 6, 13, cHot); T->drawCircle(16, y, 3, cHot);
  T->drawString(String("centre : ") + SITE_NAME, 32, y - 4, 1);
  T->setTextColor(cDim, bg);
  T->drawString(shipsHasKey() ? "donnees : AISStream.io (en direct)" : "cle AISStream manquante : ICE INSTALLER", 8, 226, 1);
}
static void openMenu(){ menuOn = true; menuR0 = rIdx; drawMenu(); }
static void closeMenu(){
  menuOn = false;
  if (menuR0 != rIdx){ buildView(); shipsSetRadius(radiusKm()); }
  render();
}
static void menuTap(int x, int y){
  if (helpOn){ if (y < 34 && x >= 240){ helpOn = false; drawMenu(); } return; }
  int r = dmenuTap(menu, x, y);
  switch (r){
    case DM_CLOSE: closeMenu(); return;
    case DM_HELP:  helpOn = true; drawHelp(); return;
    case DM_CHOICE: setRange(menu.choice); break;
    case DM_NONE: return;
    default: {
      nameOn = menu.optOn[0]; speedOn = menu.optOn[1]; mooredOn = menu.optOn[2];
      Preferences p; p.begin("ais", false);
      p.putBool("name", nameOn); p.putBool("speed", speedOn); p.putBool("moored", mooredOn); p.end();
    }
  }
  drawMenu();
}

static void tap(int x, int y){
  if (menuOn){ menuTap(x, y); return; }
  int best = -1, bd = 24 * 24;
  for (int i = 0; i < gShipN; i++){
    if (!mooredOn && stopped(gShips[i])) continue;
    int px, py; toScreen(gShips[i].lat, gShips[i].lon, px, py);
    int d = (px - x) * (px - x) + (py - y) * (py - y);
    if (d < bd){ bd = d; best = i; }
  }
  selMmsi = (best >= 0 && gShips[best].mmsi != selMmsi) ? gShips[best].mmsi : 0;
  render();
}

void setup(){
  Serial.begin(921600);                 // meme vitesse que le lanceur : ICE INSTALLER reste connecte (ecran deporte)
  bootReturnToLauncherNext();
  bootClaimName("ais");
  chimePlay();                               // petites notes de demarrage (haut-parleur)
  cfgLoad();
  displayInit();
  T = &displayTft();
  themeId = themeLoad();
  P = PALS[themeId];
  displaySetBacklight(P.backlight);
  { Preferences p; p.begin("ais", true); rIdx = constrain((int)p.getUChar("r", 2), 0, NR - 1);
    nameOn = p.getBool("name", true); speedOn = p.getBool("speed", true); mooredOn = p.getBool("moored", true); p.end(); }
  spr = new TFT_eSprite(T);
  spr->setColorDepth(16);
  spr->createSprite(W, BH);
  T->fillScreen(c565(P.bg));
  T->setTextDatum(MC_DATUM);
  T->setTextColor(c565(P.accent), c565(P.bg));
  T->drawString("AIS v" APP_VERSION, W / 2, H / 2 - 14, 4);
  T->setTextColor(c565(P.dim), c565(P.bg));
  T->drawString("connexion WiFi...", W / 2, H / 2 + 14, 2);

  sdviewInit();
  WiFi.mode(WIFI_STA);
  WiFi.setTxPower(WIFI_POWER_11dBm);
  WiFi.begin(gCfg.ssid, gCfg.pass);
  uint32_t t0 = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - t0 < 12000) delay(50);
  WiFi.setSleep(false);

  buildView();
  shipsBegin(SITE_LAT, SITE_LON, radiusKm());
  xTaskCreatePinnedToCore(netTask, "net", 12288, nullptr, 1, nullptr, 0);
  render();
  Serial.printf("[ais] AIS v" APP_VERSION " pret, portee %d km, %u Ko libres (bloc max %u Ko)\n", RANGES[rIdx],
                ESP.getFreeHeap() / 1024, heap_caps_get_largest_free_block(MALLOC_CAP_8BIT) / 1024);
}

void loop(){
  static Gesture g;
  static uint32_t tSnap = 0, tLog = 0;
  int x = 0, y = 0;
  bool now = displayTouchRead(x, y);
  g.delayTap = !menuOn;
  switch (g.feed(now, x, y)){
    case GE_TAP:    tap(g.tapX, g.tapY); break;
    case GE_DOUBLE: if (menuOn) menuTap(g.tapX, g.tapY); else openMenu(); break;
    case GE_LONG:   bootOpenLauncherMenu(); break;
    default: break;
  }
  if (millis() - tSnap > 2000){                    // la carte est redessinee toutes les 2 s
    tSnap = millis();
    shipsSnapshot();
    if (selMmsi){ bool f = false; for (int i = 0; i < gShipN; i++) if (gShips[i].mmsi == selMmsi) f = true; if (!f) selMmsi = 0; }
    status = shipsStatus();
    if (!menuOn) render();
  }
  if (millis() - tLog > 30000){
    tLog = millis();
    Serial.printf("[ais] %d bateaux, %lu messages, %s, %u Ko libres\n", gShipN, (unsigned long)shipsMsgCount(),
                  shipsStatus(), ESP.getFreeHeap() / 1024);
  }
  delay(15);
}
