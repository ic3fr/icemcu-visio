// ============================================================================
//  AVIONS  —  avions autour de chez soi sur une carte, pour NiceMCU-32S 2.8IPS
//
//  Carte vectorielle embarquee (cotes, frontieres, fleuves, autoroutes, villes :
//  Natural Earth, GeoNames), teintee du theme, sans telechargement ;
//  par-dessus : les avions (adsb.lol) orientes selon leur cap, avec traine,
//  indicatif et altitude. Mise a jour toutes les 10 s.
//
//  Rendu sans scintillement : l'image est recomposee par bandes de 24 lignes
//  dans un petit tampon (vue relue sur la SD + avions dessines par-dessus).
//
//  Toucher : un avion = sa fiche (toucher ailleurs pour la fermer) ;
//            double toucher = menu (couleurs, portee), ferme par le bouton OK ;
//            appui long (5 s) = revenir au lanceur.
//  Portee : 10, 20, 30 (defaut), 50, 100 ou 200 km du centre au bord de l'ecran.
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
#include "sdview.h"
#include "bell.h"
#include "planes.h"
#include "vecmap.h"
#include "flags.h"
#include "airlines.h"
#include "dmenu.h"
#include "chime.h"

SET_LOOP_TASK_STACK_SIZE(16 * 1024);    // TLS + JSON en flux

static TFT_eSPI* T;
static TFT_eSprite* spr;
static const int W = 320, H = 240, BH = 24;          // bande de rendu : 320 x 24
static const int RANGES[] = { 10, 20, 30, 50, 100, 200 };   // km, centre -> bord gauche/droit
static const int NR = sizeof(RANGES) / sizeof(RANGES[0]);

static Palette P;
static uint8_t themeId;
static int rIdx = 2;                     // 30 km
static double zoom;                      // zoom Web Mercator (fractionnaire)
static bool viewOk = false;
static bool menuOn = false, helpOn = false;
static bool flagsOn = true;              // etiquettes : drapeau du pays d'immatriculation,
static bool callOn = true, compOn = true; //   indicatif, compagnie
static bool alertOn = true;              // son « ceinture » : avion a moins de 10 km / 2,5 km
static bool iconsOn = true;               // silhouettes par genre d'appareil (sinon petites fleches)
static int menuR0 = -1;                  // portee a l'ouverture du menu
static long vx0, vy0;                    // coin haut-gauche de la vue (pixels globaux)
static double mpp;                       // metres par pixel
static char selHex[8] = "";
static const int FICHE_H = 60;           // fiche de l'avion choisi (en bas)
static String routeTxt;                  // trajet de l'avion choisi ("CDG > NCE  Paris > Nice")
static String status;
// option « Suivi » : toucher un avion ouvre une page plein ecran de ses parametres de vol,
// relus toutes les 3 s (cet avion seul) ; ✕ revient a la carte
static bool suiviOpt = false;                   // option du menu
static bool followOn = false;                   // page de suivi affichee
static const int FHIST = 120;                   // profil d'altitude : 120 points (6 min a 3 s)
static int16_t fAlt[FHIST];                     // metres
static int fN = 0;
static uint32_t fSeenAt = 0;                    // millis() de la derniere position recue
static const int TOP_H = 24;                    // bandeau du haut (page de suivi)
static uint32_t tFetch = 0;

static uint16_t c565(uint32_t h){ return T->color565((h >> 16) & 255, (h >> 8) & 255, h & 255); }

static const float ALERT_KM = 10.0f, CLOSE_KM = 2.5f;      // zones d'alerte (distance au sol)
static void sWatchPrimedReset();
static int radiusKm(){ return max(12, (int)(200.0 * mpp / 1000.0 + 0.5)); }   // demi-diagonale : avions lus

static void toScreen(float lat, float lon, int& x, int& y){
  x = (int)(lonToPx(lon, zoom) - vx0);
  y = (int)(latToPy(lat, zoom) - vy0);
}

// couleur selon l'altitude (theme Couleurs) ; sinon couleur du theme
static uint16_t planeColor(const Plane& p){
  if (themeId != TH_COLOR) return c565(p.ground ? P.dim : P.accent);
  if (p.ground) return c565(0x8E8E93);
  int m = p.altFt * 0.3048f;
  uint32_t c = m < 1000 ? 0xFF9F0A : m < 3000 ? 0xFFD60A : m < 6000 ? 0x30D158 : m < 9000 ? 0x64D2FF : 0xBF5AF2;
  return c565(c);
}

// ---- caps au bord de l'ecran -----------------------------------------------------------------
// la carte Mercator garde les angles : le cap b part de la maison selon (sin b, -cos b) ; on pose
// l'etiquette la ou ce rayon touche un cadre un peu en retrait du bord (le bas laisse la place a
// l'echelle et au credit de la carte)
static void drawBearings(int oy){
  const int X0 = 9, X1 = W - 10, Y0 = 6, Y1 = H - 24;
  const float cx = W / 2, cy = H / 2;
  uint16_t green = c565(0x30D158);
  spr->setTextDatum(MC_DATUM);
  spr->setTextColor(green);
  for (int b = 0; b < 360; b += 30){
    float a = b * DEG_TO_RAD, dx = sinf(a), dy = -cosf(a);
    float t = 1e9f;
    if (dx > 1e-4f)  t = min(t, (X1 - cx) / dx);
    if (dx < -1e-4f) t = min(t, (X0 - cx) / dx);
    if (dy > 1e-4f)  t = min(t, (Y1 - cy) / dy);
    if (dy < -1e-4f) t = min(t, (Y0 - cy) / dy);
    int x = (int)(cx + dx * t), y = (int)(cy + dy * t);
    if (y < oy - 8 || y > oy + BH + 8) continue;           // pas dans cette bande
    char txt[5]; snprintf(txt, sizeof(txt), "%d", b);
    int w = spr->textWidth(txt);
    x = constrain(x, w / 2 + 2, W - w / 2 - 6);            // etiquette entiere (signe degre compris)
    spr->drawString(txt, x, y - oy);
    spr->drawCircle(x + w / 2 + 2, y - oy - 3, 1, green);  // signe degre
  }
  spr->setTextDatum(TL_DATUM);
}

// ---- dessin dans la bande (oy = premiere ligne de la bande) ---------------------------------
// silhouette selon le genre d'appareil, tournee selon le cap (0 = nord, en haut).
// Coordonnees locales : x vers la droite de l'appareil, y vers son nez.
static void drawCraft(TFT_eSPI* g, int x, int y, float track, uint8_t kind, bool mil, uint16_t c){
  if (kind == K_BALLOON){                                  // ballon : enveloppe + nacelle (pas de cap)
    g->fillCircle(x, y - 2, 5, c);
    g->fillTriangle(x - 4, y, x + 4, y, x, y + 5, c);
    g->fillRect(x - 1, y + 5, 3, 3, c);
    return;
  }
  bool known = track >= 0;
  float a = (known ? track : 0) * DEG_TO_RAD, ca = cosf(a), sa = sinf(a);
  auto X = [&](float lx, float ly){ return x + (int)roundf(lx * ca + ly * sa); };
  auto Y = [&](float lx, float ly){ return y + (int)roundf(lx * sa - ly * ca); };
  auto tri = [&](float x1, float y1, float x2, float y2, float x3, float y3){
    g->fillTriangle(X(x1, y1), Y(x1, y1), X(x2, y2), Y(x2, y2), X(x3, y3), Y(x3, y3), c); };
  auto quad = [&](float x1, float y1, float x2, float y2, float x3, float y3, float x4, float y4){
    tri(x1, y1, x2, y2, x3, y3); tri(x1, y1, x3, y3, x4, y4); };
  if (!known && kind != K_HELI && kind != K_DRONE){ g->fillCircle(x, y, 3, c); return; }   // cap inconnu
  if (mil && kind != K_HELI){                              // militaire : chasseur en delta
    tri(0, 9, -6.5f, -5, 6.5f, -5);
    tri(-1.2f, -5, 1.2f, -5, 0, -8);                       // tuyere
    tri(-2.5f, -5, -0.5f, -2, -3.5f, -8); tri(2.5f, -5, 0.5f, -2, 3.5f, -8);   // empennages
    return;
  }
  switch (kind){
    case K_HELI:                                           // corps, poutre de queue, rotor en croix
      g->fillCircle(x, y, 3, c);
      tri(-0.8f, 0, 0.8f, 0, 0, -9);
      tri(-2.5f, -9, 2.5f, -9, 0, -7.5f);                  // rotor de queue
      g->drawLine(X(-7, 7), Y(-7, 7), X(7, -7), Y(7, -7), c);
      g->drawLine(X(-7, -7), Y(-7, -7), X(7, 7), Y(7, 7), c);
      if (mil) g->drawCircle(x, y, 5, c);                  // helicoptere militaire : cercle autour
      break;
    case K_LIGHT:                                          // avion leger : ailes droites
      quad(-0.9f, 6, 0.9f, 6, 0.9f, -6, -0.9f, -6);
      quad(-6.5f, 2.5f, 6.5f, 2.5f, 6.5f, 0.5f, -6.5f, 0.5f);
      quad(-2.8f, -4.5f, 2.8f, -4.5f, 2.8f, -6, -2.8f, -6);
      break;
    case K_GLIDER:                                         // planeur : tres grandes ailes fines
      quad(-0.7f, 5, 0.7f, 5, 0.7f, -6, -0.7f, -6);
      quad(-10, 1.5f, 10, 1.5f, 10, 0.5f, -10, 0.5f);
      quad(-2.2f, -5, 2.2f, -5, 2.2f, -6, -2.2f, -6);
      break;
    case K_DRONE:                                          // drone : croix et 4 rotors
      g->drawLine(X(-4, 4), Y(-4, 4), X(4, -4), Y(4, -4), c);
      g->drawLine(X(-4, -4), Y(-4, -4), X(4, 4), Y(4, 4), c);
      for (int k = 0; k < 4; k++){ float lx = (k & 1) ? 4 : -4, ly = (k & 2) ? 4 : -4; g->drawCircle(X(lx, ly), Y(lx, ly), 2, c); }
      break;
    default:                                               // avion de ligne : ailes en fleche
      quad(-1.1f, 7, 1.1f, 7, 1.1f, -7, -1.1f, -7);         // fuselage
      tri(0, 9, -1.1f, 7, 1.1f, 7);                        // nez
      quad(-1, 2.5f, 1, 2.5f, 8, -1.5f, -8, -1.5f);         // ailes
      tri(-1, 2.5f, -8, -1.5f, -7.5f, -0.2f); tri(1, 2.5f, 8, -1.5f, 7.5f, -0.2f);
      tri(0, -4.5f, -3.5f, -8, 3.5f, -8);                  // empennage
      break;
  }
}
// petite fleche (affichage d'origine), si l'option "Icones" est coupee
static void drawArrow(TFT_eSPI* g, int x, int y, float track, uint16_t c){
  if (track < 0){ g->fillCircle(x, y, 3, c); return; }
  float a = track * DEG_TO_RAD;
  auto px = [&](float ang, float r){ return x + (int)roundf(sinf(ang) * r); };
  auto py = [&](float ang, float r){ return y - (int)roundf(cosf(ang) * r); };
  g->fillTriangle(px(a, 8), py(a, 8), px(a + 2.5f, 6), py(a + 2.5f, 6), px(a, -2), py(a, -2), c);
  g->fillTriangle(px(a, 8), py(a, 8), px(a - 2.5f, 6), py(a - 2.5f, 6), px(a, -2), py(a, -2), c);
}
static void drawPlane(const Plane& p, int x, int y, uint16_t c, int oy){
  if (iconsOn) drawCraft(spr, x, y - oy, p.track, p.kind, p.mil, c);
  else drawArrow(spr, x, y - oy, p.track, c);
}

static void altText(const Plane& p, char* b, size_t n){
  if (p.ground) snprintf(b, n, "sol");
  else snprintf(b, n, "%d m", (int)(p.altFt * 0.3048f / 10) * 10);
}

static void drawOverlay(int oy){
  uint16_t cText = c565(P.text), cDim = c565(P.dim), cHot = c565(themeId == TH_COLOR ? P.hot : P.alert);
  spr->setTextFont(1);
  spr->setTextDatum(TL_DATUM);

  // traines, puis avions (les plus lointains d'abord : les proches restent dessus)
  for (int i = gPlaneN - 1; i >= 0; i--){
    const Plane& p = gPlanes[i];
    int x, y; toScreen(p.lat, p.lon, x, y);
    uint16_t c = planeColor(p);
    int lx = x, ly = y;
    for (int t = 0; t < p.trailN; t++){
      int tx, ty; toScreen(p.tLat[t], p.tLon[t], tx, ty);
      spr->drawLine(lx, ly - oy, tx, ty - oy, cDim);
      lx = tx; ly = ty;
    }
  }
  // avion choisi : pointilles dans la direction ou il va (jusqu'au bord de l'ecran),
  // avec un repere toutes les 5 minutes de vol a sa vitesse actuelle
  for (int i = 0; i < gPlaneN; i++){
    const Plane& p = gPlanes[i];
    if (!selHex[0] || strcmp(selHex, p.hex) || p.track < 0 || p.ground) continue;
    int x, y; toScreen(p.lat, p.lon, x, y);
    // carte Mercator : le cap vrai garde son angle a l'ecran
    float a = p.track * DEG_TO_RAD, dx = sinf(a), dy = -cosf(a);
    for (int d = 14; d < 900; d += 9){                   // traits de 5 px, espaces de 4 px
      int x1 = x + (int)(dx * d), y1 = y + (int)(dy * d);
      int x2 = x + (int)(dx * (d + 5)), y2 = y + (int)(dy * (d + 5));
      if ((x1 < -5 && x2 < -5) || (x1 > W + 5 && x2 > W + 5) || (y1 < -5 && y2 < -5) || (y1 > H + 5 && y2 > H + 5)) break;
      spr->drawLine(x1, y1 - oy, x2, y2 - oy, cHot);
    }
    if (p.gs > 30 && mpp > 0){                         // reperes : +5, +10, +15... min
      float pxPerMin = p.gs * 1.852f * 1000.0f / 60.0f / mpp;
      for (int m = 5; m <= 60; m += 5){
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
  }

  for (int i = gPlaneN - 1; i >= 0; i--){
    const Plane& p = gPlanes[i];
    int x, y; toScreen(p.lat, p.lon, x, y);
    if (x < -20 || x > W + 20 || y < -20 || y > H + 20) continue;
    bool sel = selHex[0] && strcmp(selHex, p.hex) == 0;
    uint16_t c = planeColor(p);
    if (sel){ spr->drawCircle(x, y - oy, 12, cHot); spr->drawCircle(x, y - oy, 13, cHot); }
    drawPlane(p, x, y, c, oy);
    if (i < 14 || sel){                                    // etiquettes : les plus proches
      char a[12]; altText(p, a, sizeof(a));
      // ligne 1 : drapeau + indicatif (ou compagnie) ; ligne 2 : compagnie ; puis altitude
      int tx = x + 9, ty = y - oy - 9;
      const FlagRange* f = flagsOn ? flagOf(p.hex) : nullptr;
      bool hasFlag = f && f->type != FL_NONE;
      const char* comp = compOn ? airlineOf(p.flight) : nullptr;
      if (hasFlag){ flagDraw(*spr, tx, ty, f); }
      int nx = hasFlag ? tx + FLAG_W + 3 : tx;
      if (callOn){
        spr->setTextColor(sel ? cHot : cText);
        spr->drawString(p.flight[0] ? p.flight : p.hex, nx, ty);
        ty += 9; nx = tx;
      }
      if (comp){
        spr->setTextColor(sel ? cHot : (themeId == TH_COLOR ? c565(0x64D2FF) : cText));
        spr->drawString(comp, nx, ty);
        ty += 9;
      } else if (!callOn && hasFlag) ty += 9;
      spr->setTextColor(themeId == TH_COLOR ? c565(0xFFD60A) : cDim);   // altitude en jaune (Couleurs)
      spr->drawString(a, tx, ty);
    }
  }

  // caps vrais en vert au bord de l'ecran, comme les heures d'une horloge (0 a 12 h, 30 a 1 h...)
  if (alertOn) drawBearings(oy);
  int hx, hy; toScreen(gCfg.lat, gCfg.lon, hx, hy);         // maison (centre, sauf en suivi)

  // zone d'alerte : cercle rouge pointille de 10 km autour de la maison (si Alerte est choisie)
  if (alertOn && mpp > 0){
    float r = ALERT_KM * 1000.0f / mpp;
    int cx = hx, cy = hy;
    if (cy - r < oy + BH && cy + r > oy){                    // le cercle touche la bande
      uint16_t red = c565(0xFF3B30);
      int segs = max(24, (int)(2 * PI * r / 9));              // traits de ~5 px, espaces de ~4 px
      for (int k = 0; k < segs; k++){
        float a0 = 2 * PI * k / segs, a1 = a0 + 2 * PI * 5.0f / 9.0f / segs;
        int x1 = cx + (int)(r * cosf(a0)), y1 = cy + (int)(r * sinf(a0));
        int x2 = cx + (int)(r * cosf(a1)), y2 = cy + (int)(r * sinf(a1));
        if ((y1 < oy - 2 && y2 < oy - 2) || (y1 > oy + BH + 2 && y2 > oy + BH + 2)) continue;
        spr->drawLine(x1, y1 - oy, x2, y2 - oy, red);
      }
    }
  }

  // maison
  spr->drawFastHLine(hx - 6, hy - oy, 13, cHot);
  spr->drawFastVLine(hx, hy - 6 - oy, 13, cHot);
  spr->drawCircle(hx, hy - oy, 3, cHot);

  // echelle et credit de la carte (en bas)
  if (oy + BH > H - 14){
    static const int STEPS[] = {1, 2, 5, 10, 20, 50, 100, 200};
    int km = 1;
    for (int s : STEPS) if (s * 1000.0 / mpp <= 90) km = s;
    int len = (int)(km * 1000.0 / mpp);
    int y = H - 6 - oy;
    spr->drawFastHLine(6, y, len, cText);
    spr->drawFastVLine(6, y - 3, 4, cText);
    spr->drawFastVLine(6 + len, y - 3, 4, cText);
    char b[12]; snprintf(b, sizeof(b), "%d km", km);
    spr->setTextColor(cText);
    spr->drawString(b, 10 + len, y - 4);
    spr->setTextDatum(BR_DATUM);
    spr->setTextColor(cDim);
    spr->drawString("Natural Earth, GeoNames", W - 3, H - 2 - oy);
    spr->setTextDatum(TL_DATUM);
  }

  // message d'etat (chargement, erreur)
  if (status.length() && oy < 120 && oy + BH > 36){
    spr->setTextDatum(TC_DATUM);
    spr->setTextColor(cHot);
    spr->drawString(status, W / 2, 36 - oy);
    spr->setTextDatum(TL_DATUM);
  }

  // fiche de l'avion choisi
  const Plane* s = nullptr;
  for (int i = 0; i < gPlaneN && selHex[0]; i++) if (strcmp(gPlanes[i].hex, selHex) == 0) s = &gPlanes[i];
  if (s && oy + BH > H - FICHE_H){
    int y0 = H - FICHE_H - oy;
    spr->fillRect(0, y0, W, FICHE_H, c565(P.panel));
    spr->drawFastHLine(0, y0, W, c565(P.line));
    char b[72], a[12];
    altText(*s, a, sizeof(a));
    spr->setTextColor(cHot);
    snprintf(b, sizeof(b), "%s", s->flight[0] ? s->flight : s->hex);
    spr->drawString(b, 6, y0 + 4, 2);
    spr->setTextColor(cText);
    const char* cn = airlineOf(s->flight);
    static const char* const KN[K_N] = { "", "leger", "helico", "planeur", "ballon", "drone" };
    snprintf(b, sizeof(b), "%s  %s  %s%s%s", cn ? cn : "", s->type[0] ? s->type : "type ?", s->reg,
             s->mil ? "  MILITAIRE" : (KN[s->kind][0] ? "  " : ""), s->mil ? "" : KN[s->kind]);
    spr->drawString(b, 100, y0 + 8, 1);
    snprintf(b, sizeof(b), "alt %s   vit %d km/h   cap %s", a, (int)(s->gs * 1.852f),
             s->track < 0 ? "--" : String((int)s->track).c_str());
    spr->drawString(b, 6, y0 + 23, 1);
    // trajet prevu (depart > destination), d'apres l'indicatif
    spr->setTextColor(themeId == TH_COLOR ? c565(0x64D2FF) : c565(P.accent));
    spr->drawString(routeTxt.length() ? routeTxt.c_str() : "trajet inconnu", 6, y0 + 35, 1);
    const FlagRange* f = flagOf(s->hex);              // pays d'immatriculation
    int fx = 6;
    if (f && f->type != FL_NONE){ flagDraw(*spr, fx, y0 + 46, f); fx += FLAG_W + 4; }
    snprintf(b, sizeof(b), "%s  -  a %.1f km de %s", f ? f->name : "pays ?", s->distKm, gCfg.city);
    spr->setTextColor(cDim);
    spr->drawString(b, fx, y0 + 47, 1);
  }


}

// ---- page de suivi plein ecran ----------------------------------------------------------------
static const char* compass16(float deg){
  static const char* const N[16] = { "N","NNE","NE","ENE","E","ESE","SE","SSE","S","SSO","SO","OSO","O","ONO","NO","NNO" };
  return N[((int)((deg + 11.25f) / 22.5f)) & 15];
}
static float bearingTo(double la1, double lo1, double la2, double lo2){
  double p = PI / 180.0, y = sin((lo2 - lo1) * p) * cos(la2 * p);
  double x = cos(la1 * p) * sin(la2 * p) - sin(la1 * p) * cos(la2 * p) * cos((lo2 - lo1) * p);
  float b = atan2(y, x) / p; return b < 0 ? b + 360 : b;
}
static const Plane* followed(){
  for (int i = 0; i < gPlaneN; i++) if (strcmp(gPlanes[i].hex, selHex) == 0) return &gPlanes[i];
  return nullptr;
}

// une case : titre (petit), valeur (grande), unite, ligne de detail
static void tile(int x, int y, int w, int h, int oy, const char* title, const char* val, const char* unit,
                 const char* sub, uint16_t cVal){
  if (y - oy > BH || y + h - oy < 0) return;                  // hors de la bande
  int yy = y - oy;
  spr->fillRoundRect(x, yy, w, h, 5, c565(P.panel));
  spr->drawRoundRect(x, yy, w, h, 5, c565(P.line));
  spr->setTextDatum(TL_DATUM);
  spr->setTextColor(c565(P.dim));
  spr->drawString(title, x + 6, yy + 4, 1);
  spr->setTextColor(cVal);
  spr->drawString(val, x + 6, yy + 14, 4);
  int vw = spr->textWidth(val, 4);
  spr->setTextColor(c565(P.text));
  if (unit[0]) spr->drawString(unit, x + 8 + vw, yy + 22, 2);
  spr->setTextColor(c565(P.dim));
  spr->drawString(sub, x + 6, yy + h - 11, 1);
}

static void drawFollowPage(int oy){
  uint16_t cText = c565(P.text), cDim = c565(P.dim), cAcc = c565(P.accent),
           cHot = c565(themeId == TH_COLOR ? P.hot : P.alert), red = c565(0xFF3B30), green = c565(0x30D158);
  spr->fillSprite(c565(P.bg));
  const Plane* s = followed();
  // bandeau : SUIVI, fraicheur, bouton fermer
  if (oy < TOP_H){
    spr->fillRect(0, -oy, W, TOP_H, c565(P.panel));
    spr->drawFastHLine(0, TOP_H - 1 - oy, W, c565(P.line));
    spr->setTextDatum(ML_DATUM);
    spr->setTextColor(cHot); spr->drawString("SUIVI", 6, TOP_H / 2 - oy, 2);
    uint32_t age = fSeenAt ? (millis() - fSeenAt) / 1000 : 0;
    char b[40];
    if (age < 20){ snprintf(b, sizeof(b), "en direct  -  il y a %lu s", (unsigned long)age); spr->setTextColor(green); }
    else { snprintf(b, sizeof(b), "signal perdu depuis %lu s", (unsigned long)age); spr->setTextColor(red); }
    spr->drawString(b, 56, TOP_H / 2 - oy, 1);
    spr->drawRoundRect(286, 2 - oy, 30, TOP_H - 4, 4, cAcc);
    for (int d = 0; d < 2; d++){ spr->drawLine(295 + d, 7 - oy, 306 + d, 17 - oy, cAcc); spr->drawLine(306 + d, 7 - oy, 295 + d, 17 - oy, cAcc); }
    spr->setTextDatum(TL_DATUM);
  }
  if (!s) return;
  char v[24], u[12], sub[40];
  // identite : drapeau, indicatif, compagnie ; type, immatriculation, pays ; trajet
  const FlagRange* f = flagOf(s->hex);
  int x = 6;
  if (f && f->type != FL_NONE){ flagDraw(*spr, x, 32 - oy, f); x += FLAG_W + 6; }
  spr->setTextColor(cHot);
  spr->drawString(s->flight[0] ? s->flight : s->hex, x, 27 - oy, 4);
  int cw = spr->textWidth(s->flight[0] ? s->flight : s->hex, 4);
  const char* cn = airlineOf(s->flight);
  spr->setTextColor(cText);
  if (cn) spr->drawString(cn, x + cw + 10, 31 - oy, 2);
  static const char* const KN[K_N] = { "", "leger", "helico", "planeur", "ballon", "drone" };
  snprintf(sub, sizeof(sub), "%s  %s  %s  %s%s", s->type[0] ? s->type : "type ?", s->reg, f ? f->name : "",
           s->mil ? "MILITAIRE" : KN[s->kind], "");
  spr->setTextColor(cDim);
  spr->drawString(sub, 6, 52 - oy, 1);
  spr->setTextColor(themeId == TH_COLOR ? c565(0x64D2FF) : cAcc);
  spr->drawString(routeTxt.length() ? routeTxt.c_str() : "trajet inconnu", 6, 63 - oy, 1);

  // cases : 3 colonnes x 2 rangees
  const int TW = 100, TH = 50, X0 = 6, GX = 7, Y0 = 76, GY = 5;
  int altM = (int)(s->altFt * 0.3048f);
  if (s->ground){ strcpy(v, "SOL"); u[0] = 0; sub[0] = 0; }
  else { snprintf(v, sizeof(v), "%d", altM); strcpy(u, "m"); snprintf(sub, sizeof(sub), "%d ft  FL%03d", s->altFt, (s->altFt + 50) / 100); }
  tile(X0, Y0, TW, TH, oy, "ALTITUDE", v, u, sub, c565(0xFFD60A));
  snprintf(v, sizeof(v), "%d", (int)(s->gs * 1.852f)); snprintf(sub, sizeof(sub), "%d kt", (int)s->gs);
  tile(X0 + TW + GX, Y0, TW, TH, oy, "VITESSE SOL", v, "km/h", sub, cText);
  if (s->track < 0){ strcpy(v, "--"); sub[0] = 0; }
  else { snprintf(v, sizeof(v), "%d", (int)s->track); snprintf(sub, sizeof(sub), "vers le %s", compass16(s->track)); }
  tile(X0 + 2 * (TW + GX), Y0, TW, TH, oy, "CAP", v, s->track < 0 ? "" : "deg", sub, cText);
  // vario
  uint16_t cv = cText;
  if (s->ground){ strcpy(v, "--"); u[0] = 0; strcpy(sub, "au sol"); }
  else if (abs(s->vrate) < 100){ strcpy(v, "0"); strcpy(u, "m/min"); strcpy(sub, "en palier"); }
  else { snprintf(v, sizeof(v), "%+d", (int)(s->vrate * 0.3048f)); strcpy(u, "m/min");
         snprintf(sub, sizeof(sub), "%s  %+d ft/min", s->vrate > 0 ? "montee" : "descente", s->vrate);
         cv = s->vrate > 0 ? green : c565(0xFF9F0A); }
  tile(X0, Y0 + TH + GY, TW, TH, oy, "VARIO", v, u, sub, cv);
  float brg = bearingTo(gCfg.lat, gCfg.lon, s->lat, s->lon);
  snprintf(v, sizeof(v), "%.1f", s->distKm); snprintf(sub, sizeof(sub), "au %s de %s", compass16(brg), gCfg.city);
  tile(X0 + TW + GX, Y0 + TH + GY, TW, TH, oy, "DISTANCE", v, "km", sub, s->distKm < 10 ? red : cText);
  bool emerg = !strcmp(s->squawk, "7700") || !strcmp(s->squawk, "7600") || !strcmp(s->squawk, "7500");
  strlcpy(v, s->squawk[0] ? s->squawk : "----", sizeof(v));
  strcpy(sub, !strcmp(s->squawk, "7700") ? "URGENCE" : !strcmp(s->squawk, "7600") ? "PANNE RADIO" :
              !strcmp(s->squawk, "7500") ? "DETOURNEMENT" : s->hex);
  tile(X0 + 2 * (TW + GX), Y0 + TH + GY, TW, TH, oy, "TRANSPONDEUR", v, "", sub, emerg ? red : cText);

  // profil d'altitude des 6 dernieres minutes
  const int GY0 = Y0 + 2 * (TH + GY) + 2, GH = H - GY0 - 4;     // ~ 54 px
  if (GY0 - oy < BH && GY0 + GH - oy > 0){
    int yy = GY0 - oy;
    spr->drawRoundRect(X0, yy, W - 12, GH, 5, c565(P.line));
    spr->setTextColor(cDim);
    spr->drawString("PROFIL D'ALTITUDE (6 min)", X0 + 6, yy + 3, 1);
    if (fN > 1){
      int mx = 0; for (int i = 0; i < fN; i++) mx = max(mx, (int)fAlt[i]);
      mx = max(1000, (mx + 999) / 1000 * 1000);
      char t[12]; snprintf(t, sizeof(t), "%d m", mx);
      spr->setTextDatum(TR_DATUM); spr->drawString(t, W - 12, yy + 3, 1); spr->setTextDatum(TL_DATUM);
      int gx0 = X0 + 4, gw = W - 20, gy1 = yy + GH - 4, gh = GH - 16;
      int lx = -1, ly = 0;
      for (int i = 0; i < fN; i++){
        int px = gx0 + (FHIST - fN + i) * gw / (FHIST - 1);
        int py = gy1 - fAlt[i] * gh / mx;
        if (lx >= 0){ spr->drawLine(lx, ly, px, py, c565(0xFFD60A)); spr->drawLine(lx, ly + 1, px, py + 1, c565(0xFFD60A)); }
        lx = px; ly = py;
      }
    }
  }
}

static void renderFollow(){
  for (int oy = 0; oy < H; oy += BH){
    drawFollowPage(oy);
    spr->pushSprite(0, oy);
  }
}

static void render(){
  if (followOn){ renderFollow(); return; }
  uint16_t* buf = (uint16_t*)spr->getPointer();
  uint16_t bg = c565(P.bg);
  for (int oy = 0; oy < H; oy += BH){
    if (viewOk && sdviewRead(oy, BH, buf)){
      for (int i = 0; i < W * BH; i++) buf[i] = (buf[i] >> 8) | (buf[i] << 8);   // ordre du sprite
    } else spr->fillSprite(bg);
    drawOverlay(oy);
    spr->pushSprite(0, oy);
  }
  sdviewClose();      // fichier referme a chaque image : une poignee gardee ouverte des minutes
                      // pendant le Wi-Fi finissait invalide (plantage dans f_read)
}

// ---- carte -----------------------------------------------------------------------------------------
static void showBand(int y, int h, uint16_t* px){ displayPushRgb565(0, y, W, h, px); }

static void buildView(){
  double mppWanted = RANGES[rIdx] * 1000.0 / (W / 2);              // portee = centre -> bord
  zoom = log2(156543.03 * cos(gCfg.lat * PI / 180.0) / mppWanted);
  vx0 = (long)lonToPx(gCfg.lon, zoom) - W / 2;
  vy0 = (long)latToPy(gCfg.lat, zoom) - H / 2;
  mpp = metersPerPixel(gCfg.lat, zoom);
  if (!sdviewSdOk()){ viewOk = false; status = "pas de carte SD : pas de fond de carte"; return; }
  viewOk = vecBuildView(*spr, vx0, vy0, zoom, themeId, showBand);
  if (!viewOk) status = "fond de carte indisponible";
}

static void enterFollow(){
  const Plane* p = followed();
  if (!p) return;
  followOn = true;
  fN = 0; fAlt[fN++] = p->ground ? 0 : (int16_t)(p->altFt * 0.3048f);
  fSeenAt = millis();
  render();
  tFetch = 0;                                   // premiere lecture tout de suite
}

static void exitFollow(){
  followOn = false;
  sWatchPrimedReset();
  render();                                     // la carte n'a pas change : rien a recalculer
  tFetch = 0;
}

static void setRange(int i){
  i = constrain(i, 0, NR - 1);
  if (i == rIdx) return;
  rIdx = i;
  Preferences p; p.begin("avions", false); p.putUChar("r", rIdx); p.end();
  if (menuOn) return;                           // la carte sera recalculee a la fermeture du menu
  buildView();
  render();
  tFetch = 0;                                   // nouveau rayon : relire les avions tout de suite
}

static void setTheme(uint8_t id){
  if (id >= THEME_N || id == themeId) return;
  themeId = id; themeSave(id);
  P = PALS[themeId];
  displaySetBacklight(P.backlight);
  menuR0 = -1;                                  // couleurs changees : carte a redessiner
  if (menuOn) return;
  buildView();
  render();
}

// ---- reseau dans une tache a part (coeur 0) : l'ecran et le tactile restent reactifs ---------------
static volatile bool wantFetch = false, fetchBusy = false, fetchDone = false, fetchOk = false;
static volatile bool fetchWasFollow = false;     // la lecture finie etait-elle celle du suivi ?
static char followHex[8];
static volatile int wantRadius = 30;
static volatile bool routeAsk = false, routeReady = false;
static char routeCs[12];                 // indicatif demande (copie : pas de partage avec l'affichage)
static char routeBuf[64];                // resultat ecrit par la tache
static void fetchRoute();

static void netTask(void*){
  uint32_t tLost = 0, tRetry = 0;
  for (;;){
    // Wi-Fi perdu : on relance la connexion nous-memes (toutes les 15 s tant qu'elle ne revient pas)
    if (WiFi.status() != WL_CONNECTED){
      if (!tLost){ tLost = millis(); Serial.printf("[avions] WiFi perdu (etat %d)\n", (int)WiFi.status()); }
      if (millis() - tLost > 5000 && millis() - tRetry > 15000){
        tRetry = millis();
        Serial.println("[avions] WiFi : reconnexion...");
        WiFi.disconnect();
        WiFi.begin(gCfg.ssid, gCfg.pass);
      }
    } else if (tLost){
      Serial.printf("[avions] WiFi revenu apres %lu s\n", (millis() - tLost) / 1000);
      tLost = 0; WiFi.setSleep(false);
    }
    if (wantFetch){
      wantFetch = false; fetchBusy = true;
      bool fol = followOn; fetchWasFollow = fol;
      fetchOk = WiFi.status() == WL_CONNECTED &&
                (fol ? planesFetchHex(followHex, gCfg.lat, gCfg.lon) : planesFetch(gCfg.lat, gCfg.lon, wantRadius));
      fetchBusy = false; fetchDone = true;
    }
    if (routeAsk){ routeAsk = false; fetchRoute(); routeReady = true; }
    vTaskDelay(pdMS_TO_TICKS(40));
  }
}

// ---- alertes « ceinture » : un ding quand un avion entre dans les 10 km, cinq sous 2,5 km -----------
// (distance au sol a la maison, altitude non comprise ; un peu d'hysteresis pour ne pas resonner
//  quand un avion longe la limite)
struct Watch { char hex[8]; uint8_t zone; uint32_t seen; };   // zone : 0 dehors, 1 < 10 km, 2 < 2,5 km
static Watch sWatch[MAX_PLANES];
static bool sWatchPrimed = false;          // 1re liste : on note sans sonner (pas de rafale au lancement)
static void sWatchPrimedReset(){ sWatchPrimed = false; }
static void checkAlerts(){
  uint32_t now = millis();
  int rings = 0;
  for (int i = 0; i < gPlaneN; i++){
    const Plane& p = gPlanes[i];
    Watch* w = nullptr;
    for (auto& x : sWatch) if (x.hex[0] && strcmp(x.hex, p.hex) == 0){ w = &x; break; }
    if (!w){                               // nouvel avion : place libre ou la plus ancienne
      w = &sWatch[0];
      for (auto& x : sWatch){ if (!x.hex[0]){ w = &x; break; } if (x.seen < w->seen) w = &x; }
      strlcpy(w->hex, p.hex, sizeof(w->hex)); w->zone = 0;
    }
    w->seen = now;
    uint8_t z = w->zone;
    float d = p.distKm;
    uint8_t nz = d < CLOSE_KM ? 2 : d < ALERT_KM ? 1 : 0;
    if (nz < z){                           // sortie : seulement nettement au-dela de la limite
      if (z == 2 && d < CLOSE_KM + 0.5f) nz = 2;
      else if (z >= 1 && d < ALERT_KM + 0.5f) nz = max(nz, (uint8_t)1);
    }
    if (nz > z && sWatchPrimed && !p.ground){
      int n = nz == 2 ? 5 : 1;
      if (n > rings) rings = n;
      Serial.printf("[avions] alerte : %s a %.1f km -> %d ding(s)\n", p.flight[0] ? p.flight : p.hex, d, n);
    }
    w->zone = nz;
  }
  for (auto& x : sWatch) if (x.hex[0] && now - x.seen > 120000) x.hex[0] = 0;   // disparu depuis 2 min
  sWatchPrimed = true;
  if (rings && alertOn) bellRing(rings);
}

// lecture terminee (boucle principale) : affiche la nouvelle liste
static void fetchFinished(){
  static int fails = 0;
  if (fetchWasFollow != followOn) return;       // lecture d'avant le changement de page : ignoree
  if (followOn){
    if (!fetchOk){ status = ""; return; }       // bandeau : « signal perdu depuis ... »
    planesCommit();
    const Plane* p = followed();
    if (!p) return;
    fSeenAt = millis();
    if (fN == FHIST){ memmove(fAlt, fAlt + 1, sizeof(int16_t) * (FHIST - 1)); fN--; }
    fAlt[fN++] = p->ground ? 0 : (int16_t)(p->altFt * 0.3048f);
    return;
  }
  if (!fetchOk){
    // un echec isole (serveur lent, Wi-Fi qui vient de se connecter) : on garde la liste
    // affichee et on reessaie dans 3 s ; le message n'apparait qu'apres deux echecs de suite
    if (++fails >= 2) status = WiFi.status() != WL_CONNECTED ? "pas de WiFi" : "avions : pas de reponse";
    tFetch = millis() - 7000;
    return;
  }
  fails = 0;
  planesCommit();
  status = "";
  checkAlerts();
  if (selHex[0]){                               // l'avion choisi est-il toujours la ?
    bool found = false;
    for (int i = 0; i < gPlaneN; i++) if (strcmp(gPlanes[i].hex, selHex) == 0) found = true;
    if (!found) selHex[0] = 0;
  }
}

// ---- trajet d'un vol : fichiers publics de routes d'adsb.lol (un par indicatif) ---------------------
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <ArduinoJson.h>
static void fetchRoute(){                       // tache reseau : routeCs -> routeBuf
  String routeTxt;
  const char* cs = routeCs;
  routeBuf[0] = 0;
  if (strlen(cs) < 3 || WiFi.status() != WL_CONNECTED) return;
  char url[96];
  snprintf(url, sizeof(url), "https://vrs-standing-data.adsb.lol/routes/%.2s/%s.json", cs, cs);
  WiFiClientSecure client; client.setInsecure();
  client.setHandshakeTimeout(8);
  HTTPClient http;
  if (!http.begin(client, url)) return;
  http.setConnectTimeout(6000);
  http.setTimeout(6000);
  int rc = http.GET();
  if (rc != 200){ http.end(); Serial.printf("[avions] route %s -> %d\n", cs, rc); return; }
  String body = http.getString();
  http.end();
  JsonDocument filter;
  filter["_airport_codes_iata"] = true;
  filter["_airports"][0]["location"] = true;
  JsonDocument d;
  if (deserializeJson(d, body, DeserializationOption::Filter(filter))) return;
  String codes = d["_airport_codes_iata"] | "";
  codes.replace("-", " > ");
  String towns;
  for (JsonVariant a : d["_airports"].as<JsonArray>()){
    if (towns.length()) towns += " > ";
    towns += (const char*)(a["location"] | "?");
  }
  routeTxt = codes;
  if (towns.length()) routeTxt += "  " + towns;
  // pas d'accents dans la police : on les retire grossierement
  const char* A[][2] = {{"\xC3\xA9","e"},{"\xC3\xA8","e"},{"\xC3\xAA","e"},{"\xC3\xA0","a"},{"\xC3\xA2","a"},
                        {"\xC3\xB4","o"},{"\xC3\xAE","i"},{"\xC3\xA7","c"},{"\xC3\xBC","u"},{"\xC3\xB6","o"},{"\xC3\xA4","a"}};
  for (auto& r : A) routeTxt.replace(r[0], r[1]);
  if (routeTxt.length() > 52) routeTxt = routeTxt.substring(0, 52);
  strlcpy(routeBuf, routeTxt.c_str(), sizeof(routeBuf));
  Serial.printf("[avions] route %s : %s\n", cs, routeBuf);
}

// ---- reglages (double toucher) : menu commun dmenu.h -------------------------------------------
// couleurs, luminosite, portee (6 choix), etiquettes (drapeau / indicatif / compagnie), aide H
static DMenu menu = { "AVIONS v" APP_VERSION, 6, { "Drapeau", "Indicatif", "Compagnie", "Icones", "Alerte", "Suivi" }, { true, true, true, true, true, false },
                      "PORTEE (km, du centre au bord)", NR, { "10", "20", "30", "50", "100", "200" }, 2, true };
// icone Wi-Fi de l'en-tete du menu (entre le titre et le bouton H) : arcs allumes selon le signal
static void drawWifiIcon(){
  const Palette& Q = PALS[themeLoad()];
  uint16_t bg = c565(Q.panel), on = c565(Q.accent), off = c565(Q.dim);
  const int x = 186, y = 22;                       // pointe de l'icone (en bas)
  T->fillRect(x - 14, 2, 29, 27, bg);
  bool ok = WiFi.status() == WL_CONNECTED;
  int rssi = ok ? WiFi.RSSI() : -100;
  int bars = !ok ? 0 : rssi > -60 ? 3 : rssi > -72 ? 2 : 1;
  T->fillCircle(x, y, 2, ok ? on : off);
  for (int k = 1; k <= 3; k++){
    int r = 4 + k * 5;
    T->drawArc(x, y, r, r - 2, 135, 225, k <= bars ? on : off, bg, true);
  }
  if (!ok){ T->drawLine(x - 10, y - 16, x + 8, y + 2, c565(0xFF3B30)); T->drawLine(x - 9, y - 16, x + 9, y + 2, c565(0xFF3B30)); }
}

static void drawMenu(){
  menu.optOn[0] = flagsOn; menu.optOn[1] = callOn; menu.optOn[2] = compOn; menu.optOn[3] = iconsOn; menu.optOn[4] = alertOn; menu.optOn[5] = suiviOpt;
  menu.choice = rIdx;
  dmenuDraw(*T, menu);
  drawWifiIcon();
}

// ---- legende (case H du menu) ------------------------------------------------------------------
static void legendPlane(int x, int y, float track, uint16_t c){ if (iconsOn) drawCraft(T, x, y, track, K_JET, false, c); else drawArrow(T, x, y, track, c); }

static void drawHelp(){
  uint16_t bg = c565(P.bg), cPanel = c565(P.panel), cText = c565(P.text), cDim = c565(P.dim),
           cAcc = c565(P.accent), cLine = c565(P.line), cHot = c565(themeId == TH_COLOR ? P.hot : P.alert);
  bool col = themeId == TH_COLOR;
  T->fillScreen(bg);
  T->fillRect(0, 0, W, 30, cPanel);
  T->drawFastHLine(0, 30, W, cLine);
  T->setTextDatum(ML_DATUM);
  T->setTextColor(cAcc, cPanel);
  T->drawString("LEGENDE", 8, 15, 2);
  T->fillRoundRect(252, 4, 62, 23, 4, cLine);
  T->drawRoundRect(252, 4, 62, 23, 4, cAcc);
  T->setTextDatum(MC_DATUM);
  T->setTextColor(cAcc, cLine);
  T->drawString("OK", 283, 16, 2);

  // couleurs d'altitude (theme Couleurs) ; sinon une seule couleur
  T->setTextDatum(TL_DATUM);
  T->setTextColor(cDim, bg);
  T->drawString(col ? "COULEUR = ALTITUDE" : "AVIONS (theme Couleurs : couleur = altitude)", 8, 36, 1);
  static const uint32_t AC[6] = { 0xFF9F0A, 0xFFD60A, 0x30D158, 0x64D2FF, 0xBF5AF2, 0x8E8E93 };
  static const char* AL[6] = { "< 1 000 m", "1 000-3 000 m", "3 000-6 000 m", "6 000-9 000 m", "> 9 000 m", "au sol" };
  for (int i = 0; i < 6; i++){
    int x = 14 + (i % 2) * 156, y = 56 + (i / 2) * 20;
    if (!col && i != 5 && i != 0) continue;              // monochrome : "en vol" et "au sol" seulement
    uint16_t c = col ? c565(AC[i]) : c565(i == 5 ? P.dim : P.accent);
    legendPlane(x, y, 45, c);
    T->setTextColor(cText, bg);
    T->drawString(!col && i == 0 ? "en vol" : AL[i], x + 14, y - 4, 1);
  }

  // genres d'appareils (2 colonnes), puis symboles
  T->setTextColor(cDim, bg);
  T->drawString(iconsOn ? "APPAREILS (le nez montre le cap)" : "APPAREILS (option Icones : coupee, fleches)", 8, 118, 1);
  uint16_t ck = col ? c565(AC[2]) : cAcc;
  static const struct { uint8_t k; bool mil; const char* n; } KL[6] = {
    { K_JET, false, "avion de ligne" }, { K_LIGHT, false, "avion leger, ULM" }, { K_HELI, false, "helicoptere" },
    { K_JET, true, "militaire" }, { K_GLIDER, false, "planeur" }, { K_BALLOON, false, "ballon a air chaud" } };
  for (int i = 0; i < 6; i++){
    int x = 16 + (i % 2) * 156, yy = 136 + (i / 2) * 19;
    drawCraft(T, x, yy, 0, KL[i].k, KL[i].mil, ck);
    T->setTextColor(cText, bg); T->drawString(KL[i].n, x + 14, yy - 4, 1);
  }
  int y = 196;
  T->fillCircle(16, y, 3, ck);
  T->drawString("cap inconnu", 34, y - 4, 1);
  T->setTextColor(cText, bg);
  T->drawString("cap inconnu", 30, y - 4, 1);
  T->drawCircle(172, y, 7, cHot); T->drawCircle(172, y, 8, cHot);
  T->drawString("avion choisi", 186, y - 4, 1);
  y += 19; T->drawLine(6, y + 3, 14, y - 1, cDim); T->drawLine(14, y - 1, 22, y + 1, cDim);
  T->drawString("traine", 30, y - 4, 1);
  T->drawFastHLine(166, y, 13, cHot); T->drawFastVLine(172, y - 6, 13, cHot); T->drawCircle(172, y, 3, cHot);
  T->drawString(String("maison : ") + gCfg.city, 186, y - 4, 1);
}

static void openMenu(){ menuOn = true; menuR0 = rIdx; drawMenu(); }
static void closeMenu(){
  menuOn = false;
  if (menuR0 != rIdx){ buildView(); tFetch = 0; }       // portee ou couleurs changees
  render();
}

static void menuTap(int x, int y){
  if (helpOn){                                    // legende : OK revient au menu
    if (y < 34 && x >= 240){ helpOn = false; drawMenu(); }
    return;
  }
  int r = dmenuTap(menu, x, y);
  switch (r){
    case DM_CLOSE:  closeMenu(); return;
    case DM_HELP:   helpOn = true; drawHelp(); return;
    case DM_THEME:  setTheme(themeLoad()); break;
    case DM_BRIGHT: displaySetBrightness(brightLoad()); break;
    case DM_CHOICE: setRange(menu.choice); break;
    case DM_NONE:   return;
    default: {                                    // etiquettes : drapeau / indicatif / compagnie
      flagsOn = menu.optOn[0]; callOn = menu.optOn[1]; compOn = menu.optOn[2]; iconsOn = menu.optOn[3]; alertOn = menu.optOn[4]; suiviOpt = menu.optOn[5];
      Preferences p; p.begin("avions", false);
      p.putBool("flag", flagsOn); p.putBool("call", callOn); p.putBool("comp", compOn); p.putBool("icons", iconsOn); p.putBool("alert", alertOn); p.putBool("suivi", suiviOpt); p.end();
      if (r == DM_OPT0 + 4 && alertOn) bellRing(1);          // « Alerte » active : un ding pour entendre le son
    }
  }
  drawMenu();
}

// ---- toucher ---------------------------------------------------------------------------------------
static void tap(int x, int y){
  if (menuOn){ menuTap(x, y); return; }
  if (followOn){                                // page de suivi : seul le X compte
    if (x >= 270 && y < TOP_H + 10) exitFollow();
    return;
  }
  int best = -1, bd = 24 * 24;
  for (int i = 0; i < gPlaneN; i++){
    int px, py; toScreen(gPlanes[i].lat, gPlanes[i].lon, px, py);
    int d = (px - x) * (px - x) + (py - y) * (py - y);
    if (d < bd){ bd = d; best = i; }
  }
  if (best >= 0 && strcmp(selHex, gPlanes[best].hex) != 0){
    strcpy(selHex, gPlanes[best].hex);
    routeTxt = "recherche du trajet...";
    strlcpy(routeCs, gPlanes[best].flight, sizeof(routeCs));
    if (!routeAsk && strlen(routeCs) >= 3) routeAsk = true;   // lu par la tache reseau
    else if (strlen(routeCs) < 3) routeTxt = "";
    if (suiviOpt){ enterFollow(); return; }    // option Suivi : page plein ecran de cet avion
  }
  else if (best >= 0 && suiviOpt){ enterFollow(); return; }
  else selHex[0] = 0;
  render();
}

void setup(){
  Serial.begin(921600);                 // meme vitesse que le lanceur : ICE INSTALLER reste connecte (ecran deporte)
  bootReturnToLauncherNext();                  // un redemarrage ramene au lanceur
  bootClaimName("avions");
  chimePlay();                               // petites notes de demarrage (haut-parleur)
  cfgLoad();
  displayInit();                               // paysage 320 x 240
  T = &displayTft();
  themeId = themeLoad();
  P = PALS[themeId];
  displaySetBacklight(P.backlight);
  { Preferences p; p.begin("avions", true); rIdx = constrain((int)p.getUChar("r", 2), 0, NR - 1);
    flagsOn = p.getBool("flag", true); callOn = p.getBool("call", true); compOn = p.getBool("comp", true); iconsOn = p.getBool("icons", true); alertOn = p.getBool("alert", true); suiviOpt = p.getBool("suivi", false); p.end(); }

  spr = new TFT_eSprite(T);
  spr->setColorDepth(16);
  spr->createSprite(W, BH);

  T->fillScreen(c565(P.bg));
  T->setTextDatum(MC_DATUM);
  T->setTextColor(c565(P.accent), c565(P.bg));
  T->drawString("AVIONS v" APP_VERSION, W / 2, H / 2 - 14, 4);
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
  xTaskCreatePinnedToCore(netTask, "net", 16384, nullptr, 1, nullptr, 0);   // reseau sur le coeur 0
  wantRadius = radiusKm(); wantFetch = true;
  tFetch = millis();
  render();
  Serial.printf("[avions] AVIONS v" APP_VERSION " pret, portee %d km, %u Ko libres\n",
                RANGES[rIdx], ESP.getFreeHeap() / 1024);
}

void loop(){
  static Gesture g;
  int x = 0, y = 0;
  bool now = displayTouchRead(x, y);
  g.delayTap = !menuOn && !followOn;                          // menu ouvert : toucher pris tout de suite
  switch (g.feed(now, x, y)){
    case GE_TAP:    tap(g.tapX, g.tapY); break;
    case GE_DOUBLE:                              // menu ouvert : un double toucher compte comme
      if (menuOn) menuTap(g.tapX, g.tapY);       // un simple choix ; on ferme seulement avec OK
      else if (!followOn) openMenu();
      break;
    case GE_LONG:   bootOpenLauncherMenu(); break;
    default: break;
  }
  if (routeReady){                              // trajet trouve par la tache reseau
    routeReady = false;
    routeTxt = routeBuf;
    if (!menuOn) render();
  }
  if (fetchDone){                               // nouvelle liste d'avions
    fetchDone = false;
    fetchFinished();
    if (!menuOn) render();
  }
  static uint32_t tIcon = 0;                    // menu ouvert : icone Wi-Fi tenue a jour
  if (menuOn && !helpOn && millis() - tIcon > 2000){ tIcon = millis(); drawWifiIcon(); }
  if (followOn){                                // bandeau « il y a N s » tenu a jour
    static uint32_t tBar = 0;
    if (!menuOn && millis() - tBar > 1000){ tBar = millis(); render(); }
  }
  if (!fetchBusy && !wantFetch && millis() - tFetch > (followOn ? 3000u : 10000u)){
    strlcpy(followHex, selHex, sizeof(followHex));   // lecture toutes les 10 s, en tache de fond
    tFetch = millis();
    wantRadius = radiusKm();
    wantFetch = true;
  }
  delay(15);
}
