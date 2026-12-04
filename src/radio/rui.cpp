// ============================================================================
//  rui.cpp  —  Interface LVGL du firmware RADIO (paysage 320x240, theme partage)
//  Onglets : HF, VHF, Avions, Sondes, Etat. Un radar reutilisable sert aux
//  avions (milles nautiques) et aux radiosondes (kilometres).
// ============================================================================
#include "rui.h"
#include "bell.h"
#include "rdata.h"
#include "../astro/astro.h"
#include "theme.h"
#include "themeui.h"
#include "display.h"
#include "appconfig.h"
#include "bootsel.h"
#include "version.h"
#include "icons.h"
#include "fonts.h"
#include <lvgl.h>
#include <WiFi.h>
#include <Preferences.h>
#include <time.h>

#define DEG "\xC2\xB0"

static uint8_t sTheme = TH_GREEN;
static const Palette& pal(){ return PALS[sTheme]; }
static inline lv_color_t C(uint32_t h){ return lv_color_hex(h); }
static lv_font_t F8, F16;

enum { T_HF = 0, T_VHF, T_PLANES, T_SONDES, T_ISS, T_SUN, T_STATE, TAB_N };
static const IconKind TAB_KIND[TAB_N] = { IK_EARTH, IK_ANTENNA, IK_PLANE, IK_BALLOON, IK_ROCKET, IK_SUN, IK_GEAR };   // HF : Terre (propagation) ; SOLEIL : soleil
static uint32_t kc(IconKind k){ return themeKindColor(sTheme, k); }   // couleur propre (accent si monochrome)
static lv_obj_t *tv, *sTab[TAB_N];
static const lv_coord_t W_FULL = 308, W_HALF = 151;

// HF
static lv_obj_t *lblBands, *hfCell[10], *lblGrey, *lblHfAge;
// VHF
static lv_obj_t *vhfCell[6], *tropoCell[6], *trendBar[13], *lblTrendHours, *lblVhfAge;

// ---- radar reutilisable ----------------------------------------------------------------
static const int RADAR = 196, RR = 92, RMAX = 24;
struct Radar {
  lv_obj_t *box, *range;
  lv_obj_t *dot[RMAX], *line[RMAX], *lbl[RMAX], *mark[RMAX];
  lv_point_t pts[RMAX][2];
};
static Radar rdPlanes, rdSondes;
static lv_obj_t *lblPlaneHead, *lblPlaneList, *lblSondeHead, *lblSondeList;
static lv_obj_t *lblIssPos = nullptr, *lblIssSky, *lblIssPass, *lblIssRadio;
// SOLEIL : image SDO (toucher : vue suivante), echelles R / S / G, indices
static lv_obj_t *imgSdo = nullptr, *lblSdo, *scaleBox[3], *scaleVal[3], *lblSun, *lblSunAge;
static lv_font_t FU8;                         // police 8 px a chasse fixe (tableau des bandes)
static lv_img_dsc_t sdoDsc;
static int sSdoWant = 0;                       // vue demandee : 0 taches, 1 couronne, 2 chromosphere
static const char* const SDO_NAME[3] = { "Taches (visible)", "Couronne (193)", "Chromosph\xC3\xA8re (304)" };

// Etat
// unite des distances : km, miles terrestres (mi) ou milles nautiques (NM, aviation)
static const int NU = 3, NR = 4, NSR = 5;
static const float UF[NU] = { 1.0f, 1.609344f, 1.852f };     // km par unite
static const char* const UN[NU] = { "km", "mi", "NM" };
static const int RANGES[NU][NR]   = { {20, 50, 100, 150}, {10, 30, 60, 90}, {10, 25, 50, 80} };   // avions ; plafond ~150 km : memoire
static const int SRANGES[NU][NSR] = { {20, 50, 100, 200, 400}, {10, 30, 60, 120, 250}, {10, 25, 50, 100, 200} };   // sondes
static lv_obj_t *btnUnit[NU], *btnRange[NR], *btnSRange[NSR];
// alarmes sonores : avion / ballon-sonde a moins de 20 km, ISS a portee radio (CQ en morse)
static bool sAlP = true, sAlS = true, sAlI = true;
static lv_obj_t* btnAl[3];
static lv_obj_t* imgAl[3];
// icones kaki (style du lanceur) : scripts/make_menu_icons.py -> menuicons.c
LV_IMG_DECLARE(menuicon_terre); LV_IMG_DECLARE(menuicon_antenne); LV_IMG_DECLARE(menuicon_avion);
LV_IMG_DECLARE(menuicon_ballon); LV_IMG_DECLARE(menuicon_iss); LV_IMG_DECLARE(menuicon_soleil_ondes);
LV_IMG_DECLARE(menuicon_param);
LV_IMG_DECLARE(menuicon_terre_30); LV_IMG_DECLARE(menuicon_avion_30); LV_IMG_DECLARE(menuicon_ballon_30);
LV_IMG_DECLARE(menuicon_cloche_30); LV_IMG_DECLARE(menuicon_iss_30);
static lv_obj_t* sHelp = nullptr;                // aide des parametres (bouton H)
// bandeau des parametres (onglet ETAT) : heure, Wi-Fi, croix qui ramene a l'onglet precedent
static lv_obj_t *lblStClock = nullptr, *lblStWifi = nullptr, *lblStDate = nullptr;
static int sLastTab = 0;
static int sUnit = 0, sRi = 1, sSri = 3;                   // unite, portee avions, portee sondes (index)
static int sRange = 50, sSRange = 200;                      // portees en km (requetes, radar)
static void applyRanges(){ sRange = (int)(RANGES[sUnit][sRi] * UF[sUnit] + 0.5f); sSRange = (int)(SRANGES[sUnit][sSri] * UF[sUnit] + 0.5f); }
static float toU(float km){ return km / UF[sUnit]; }         // distance affichee

// ---- helpers ----------------------------------------------------------------------
static lv_obj_t* mkCell(lv_obj_t* parent, lv_coord_t w){
  lv_obj_t* l = lv_label_create(parent);
  lv_obj_set_style_text_font(l, &F8, 0);
  lv_label_set_recolor(l, true);
  lv_obj_set_width(l, w);
  lv_label_set_text(l, "");
  return l;
}
static void setKV(lv_obj_t* l, const char* key, const char* val, bool hl = false){
  const Palette& p = pal();
  char b[112];
  if (hl) snprintf(b, sizeof(b), "#%06lx %s# #%06lx %s#", (unsigned long)p.dim, key, (unsigned long)p.hot, val);
  else    snprintf(b, sizeof(b), "#%06lx %s# %s", (unsigned long)p.dim, key, val);
  lv_label_set_text(l, b);
}
static lv_obj_t* mkTab(){
  lv_obj_t* t = lv_tabview_add_tab(tv, " ");
  lv_obj_set_style_pad_all(t, 6, 0);
  lv_obj_set_flex_flow(t, LV_FLEX_FLOW_ROW_WRAP);
  lv_obj_set_style_pad_row(t, 4, 0);
  lv_obj_set_style_pad_column(t, 6, 0);
  lv_obj_set_style_bg_color(t, C(pal().bg), 0);
  lv_obj_set_style_text_color(t, C(pal().text), 0);
  lv_obj_set_style_bg_color(t, C(pal().dim), LV_PART_SCROLLBAR);
  return t;
}
static void fmtHour(double h, char* out, size_t n){
  if (h < 0){ snprintf(out, n, "--:--"); return; }
  h = fmod(h + 24.0, 24.0);
  int hh = (int)h, mm = (int)round((h - hh) * 60.0);
  if (mm == 60){ mm = 0; hh = (hh + 1) % 24; }
  snprintf(out, n, "%02d:%02d", hh, mm);
}
static String ago(uint32_t t){
  if (!t) return "--";
  uint32_t s = (millis() - t) / 1000;
  char b[16];
  if (s < 120) snprintf(b, sizeof(b), "%lu s", (unsigned long)s);
  else snprintf(b, sizeof(b), "%lu min", (unsigned long)(s / 60));
  return b;
}
static lv_obj_t* mkBtn(lv_obj_t* parent, lv_coord_t w, lv_coord_t h, const char* txt, lv_event_cb_t cb, void* ud){
  const Palette& p = pal();
  lv_obj_t* b = lv_btn_create(parent);
  lv_obj_set_size(b, w, h);
  lv_obj_set_style_radius(b, 4, 0);
  lv_obj_set_style_shadow_width(b, 0, 0);
  lv_obj_set_style_bg_color(b, C(p.panel), 0);
  lv_obj_set_style_border_color(b, C(p.dim), 0);
  lv_obj_set_style_border_width(b, 1, 0);
  lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, ud);
  lv_obj_t* l = lv_label_create(b);
  lv_obj_set_style_text_font(l, &F8, 0);
  lv_obj_set_style_text_color(l, C(p.accent), 0);
  lv_label_set_text(l, txt);
  lv_obj_center(l);
  return b;
}


// ---- radar ------------------------------------------------------------------------------------
// cercle du radar : polygone de 48 segments (lv_line). Un objet a bord arrondi
// de ce diametre coute ~0,7 s de rendu (masque d'arrondi calcule pixel par pixel).
static const int RING_SEG = 48;
static lv_point_t ringPts[3][RING_SEG + 1];
static lv_obj_t* ring(lv_obj_t* parent, int k, int r){
  lv_point_t* pts = ringPts[k];
  for (int i = 0; i <= RING_SEG; i++){
    float a = i * 2 * PI / RING_SEG;
    pts[i].x = (lv_coord_t)lroundf(RADAR / 2 + r * cosf(a));
    pts[i].y = (lv_coord_t)lroundf(RADAR / 2 + r * sinf(a));
  }
  lv_obj_t* l = lv_line_create(parent);
  lv_line_set_points(l, pts, RING_SEG + 1);
  lv_obj_set_style_line_color(l, C(pal().line), 0);
  lv_obj_set_style_line_width(l, 1, 0);
  return l;
}

static void buildRadar(lv_obj_t* parent, Radar& R){
  const Palette& p = pal();
  R.box = lv_obj_create(parent);
  lv_obj_remove_style_all(R.box);
  lv_obj_set_size(R.box, RADAR, RADAR);
  lv_obj_clear_flag(R.box, LV_OBJ_FLAG_SCROLLABLE);
  ring(R.box, 0, RR / 3); ring(R.box, 1, 2 * RR / 3); ring(R.box, 2, RR);
  static lv_point_t hx[2] = {{(lv_coord_t)(RADAR / 2 - RR), RADAR / 2}, {(lv_coord_t)(RADAR / 2 + RR), RADAR / 2}};
  static lv_point_t vy[2] = {{RADAR / 2, (lv_coord_t)(RADAR / 2 - RR)}, {RADAR / 2, (lv_coord_t)(RADAR / 2 + RR)}};
  for (lv_point_t* pts : {hx, vy}){
    lv_obj_t* l = lv_line_create(R.box);
    lv_line_set_points(l, pts, 2);
    lv_obj_set_style_line_color(l, C(p.line), 0);
    lv_obj_set_style_line_width(l, 1, 0);
  }
  lv_obj_t* n = lv_label_create(R.box);
  lv_obj_set_style_text_font(n, &F8, 0);
  lv_obj_set_style_text_color(n, C(p.dim), 0);
  lv_label_set_text(n, "N");
  lv_obj_set_pos(n, RADAR / 2 + 3, RADAR / 2 - RR);
  R.range = lv_label_create(R.box);
  lv_obj_set_style_text_font(R.range, &F8, 0);
  lv_obj_set_style_text_color(R.range, C(p.dim), 0);
  lv_obj_set_pos(R.range, 0, RADAR - 10);
  lv_obj_t* home = lv_obj_create(R.box);               // chez toi
  lv_obj_remove_style_all(home);
  lv_obj_set_size(home, 5, 5);
  lv_obj_set_style_radius(home, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_color(home, C(p.accent), 0);
  lv_obj_set_style_bg_opa(home, LV_OPA_COVER, 0);
  lv_obj_set_pos(home, RADAR / 2 - 2, RADAR / 2 - 2);
  for (int i = 0; i < RMAX; i++){
    R.line[i] = lv_line_create(R.box);
    lv_obj_set_style_line_width(R.line[i], 2, 0);
    R.mark[i] = lv_obj_create(R.box);                  // point d'arrivee (atterrissage)
    lv_obj_remove_style_all(R.mark[i]);
    lv_obj_set_size(R.mark[i], 5, 5);
    lv_obj_set_style_border_width(R.mark[i], 1, 0);
    R.dot[i] = lv_obj_create(R.box);
    lv_obj_remove_style_all(R.dot[i]);
    lv_obj_set_size(R.dot[i], 5, 5);
    lv_obj_set_style_bg_opa(R.dot[i], LV_OPA_COVER, 0);
    R.lbl[i] = lv_label_create(R.box);
    lv_obj_set_style_text_font(R.lbl[i], &F8, 0);
    lv_obj_add_flag(R.line[i], LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(R.mark[i], LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(R.dot[i], LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(R.lbl[i], LV_OBJ_FLAG_HIDDEN);
  }
}

static void radarPos(float dist, float range, float dir, int& x, int& y){
  float r = fminf(dist / range, 1.0f) * RR, a = dir * DEG_TO_RAD;
  x = RADAR / 2 + (int)(r * sinf(a));
  y = RADAR / 2 - (int)(r * cosf(a));
}

static void radarHide(Radar& R, int i){
  lv_obj_add_flag(R.dot[i], LV_OBJ_FLAG_HIDDEN);
  lv_obj_add_flag(R.line[i], LV_OBJ_FLAG_HIDDEN);
  lv_obj_add_flag(R.mark[i], LV_OBJ_FLAG_HIDDEN);
  lv_obj_add_flag(R.lbl[i], LV_OBJ_FLAG_HIDDEN);
}

static void radarDot(Radar& R, int i, int x, int y, uint32_t col, const char* label){
  lv_obj_set_style_bg_color(R.dot[i], C(col), 0);
  lv_obj_set_pos(R.dot[i], x - 2, y - 2);
  lv_obj_clear_flag(R.dot[i], LV_OBJ_FLAG_HIDDEN);
  if (label){
    lv_label_set_text(R.lbl[i], label);
    lv_obj_set_style_text_color(R.lbl[i], C(col), 0);
    lv_obj_set_pos(R.lbl[i], constrain(x + 5, 0, RADAR - 64), constrain(y - 4, 0, RADAR - 10));
    lv_obj_clear_flag(R.lbl[i], LV_OBJ_FLAG_HIDDEN);
  } else lv_obj_add_flag(R.lbl[i], LV_OBJ_FLAG_HIDDEN);
}

static void radarLine(Radar& R, int i, int x0, int y0, int x1, int y1, uint32_t col){
  R.pts[i][0] = {(lv_coord_t)x0, (lv_coord_t)y0};
  R.pts[i][1] = {(lv_coord_t)x1, (lv_coord_t)y1};
  lv_line_set_points(R.line[i], R.pts[i], 2);
  lv_obj_set_style_line_color(R.line[i], C(col), 0);
  lv_obj_clear_flag(R.line[i], LV_OBJ_FLAG_HIDDEN);
}

// ---- portees (memorisees) et couleurs ----------------------------------------------------
static void styleRow(lv_obj_t** btn, int n, int cur){
  const Palette& p = pal();
  for (int i = 0; i < n; i++){
    bool sel = i == cur;
    lv_obj_set_style_bg_color(btn[i], C(sel ? p.line : p.panel), 0);
    lv_obj_set_style_border_color(btn[i], C(sel ? p.accent : p.dim), 0);
    lv_obj_set_style_border_width(btn[i], sel ? 2 : 1, 0);
  }
}
static void saveRanges(){
  Preferences pr; pr.begin("radio", false);
  pr.putUChar("unit", sUnit); pr.putUChar("ri", sRi); pr.putUChar("sri", sSri);
  pr.end();
}
static void labelRanges(){                               // textes des boutons dans l'unite choisie
  char b[16];
  for (int i = 0; i < NR; i++){ snprintf(b, sizeof(b), "%d %s", RANGES[sUnit][i], UN[sUnit]); lv_label_set_text(lv_obj_get_child(btnRange[i], 0), b); }
  for (int i = 0; i < NSR; i++){ snprintf(b, sizeof(b), "%d %s", SRANGES[sUnit][i], UN[sUnit]); lv_label_set_text(lv_obj_get_child(btnSRange[i], 0), b); }
  styleRow(btnUnit, NU, sUnit); styleRow(btnRange, NR, sRi); styleRow(btnSRange, NSR, sSri);
}
static void unit_cb(lv_event_t* e){
  sUnit = (int)(intptr_t)lv_event_get_user_data(e);
  applyRanges(); saveRanges(); labelRanges();
  gAdsb.valid = false; gSondes.valid = false;            // nouvelles requetes rapides
  ruiUpdatePlanes(); ruiUpdateSondes();
}
static void range_cb(lv_event_t* e){
  sRi = (int)(intptr_t)lv_event_get_user_data(e);
  applyRanges(); saveRanges(); labelRanges();
  gAdsb.valid = false;
  ruiUpdatePlanes();
}
static void srange_cb(lv_event_t* e){
  sSri = (int)(intptr_t)lv_event_get_user_data(e);
  applyRanges(); saveRanges(); labelRanges();
  gSondes.valid = false;
  ruiUpdateSondes();
}

static void styleAlarms(){
  const Palette& p = pal();
  bool on[3] = { sAlP, sAlS, sAlI };
  for (int i = 0; i < 3; i++){
    lv_obj_set_style_bg_color(btnAl[i], C(on[i] ? p.line : p.panel), 0);
    lv_obj_set_style_border_color(btnAl[i], C(on[i] ? p.accent : p.dim), 0);
    lv_obj_set_style_border_width(btnAl[i], on[i] ? 2 : 1, 0);
    lv_obj_set_style_img_opa(imgAl[i], on[i] ? LV_OPA_COVER : LV_OPA_40, 0);
  }
}
static void alarm_cb(lv_event_t* e){
  int i = (int)(intptr_t)lv_event_get_user_data(e);
  bool& v = i == 0 ? sAlP : i == 1 ? sAlS : sAlI;
  v = !v;
  Preferences pr; pr.begin("radio", false);
  pr.putBool("alP", sAlP); pr.putBool("alS", sAlS); pr.putBool("alI", sAlI); pr.end();
  styleAlarms();
  if (v){ if (i == 2) bellMorse("CQ"); else bellRing(1); }   // on entend le son en l'activant
}
static void stateHelpClose(lv_event_t*){ if (sHelp){ lv_obj_del_async(sHelp); sHelp = nullptr; } }
static void stateHelpOpen(){
  if (sHelp) return;
  const Palette& p = pal();
  sHelp = lv_obj_create(lv_layer_top());
  lv_obj_remove_style_all(sHelp);
  lv_obj_set_size(sHelp, 320, 240);
  lv_obj_set_style_bg_color(sHelp, C(p.bg), 0);
  lv_obj_set_style_bg_opa(sHelp, LV_OPA_COVER, 0);
  lv_obj_add_flag(sHelp, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_event_cb(sHelp, stateHelpClose, LV_EVENT_CLICKED, nullptr);    // toucher n'importe ou : fermer
  lv_obj_t* t = lv_label_create(sHelp);
  lv_obj_set_width(t, 304);
  lv_obj_set_pos(t, 8, 6);
  lv_obj_set_style_text_font(t, &F8, 0);
  lv_obj_set_style_text_color(t, C(p.text), 0);
  lv_obj_set_style_text_line_space(t, 1, 0);
  lv_label_set_recolor(t, true);
  char b[900];
  unsigned long a = p.accent, d = p.dim;
  snprintf(b, sizeof(b),
    "#%06lx AIDE DES PARAMETRES#\n\n"
    "#%06lx Terre# : unite des distances (km, miles, NM).\n"
    "#%06lx Avion# : portee du radar avions.\n"
    "#%06lx Ballon# : portee du radar ballons-sondes.\n\n"
    "#%06lx Cloche# : alarmes sonores (allumee = active,\n"
    "un toucher fait entendre le son) :\n"
    " avion : ding si un avion passe a moins de 20 km\n"
    " ballon : ding si un ballon passe a moins de 20 km\n"
    " ISS : CQ CQ CQ en morse quand l'ISS passe\n"
    "         l'horizon (a portee radio)\n\n"
    "#%06lx X# : fermer les parametres.\n\n"
    "#%06lx toucher l'ecran pour fermer cette aide#",
    a, a, a, a, a, a, d);
  lv_label_set_text(t, b);
}

bool ruiAlarmPlanes(){ return sAlP; }
bool ruiAlarmSondes(){ return sAlS; }
bool ruiAlarmIss(){ return sAlI; }

// theme choisi dans le menu commun : on reconstruit en gardant l'onglet affiche
static void rebuildKeepTab(void*){
  uint16_t t = lv_tabview_get_tab_act(tv);
  lv_obj_del(tv);
  ruiBuild();
  lv_tabview_set_act(tv, t, LV_ANIM_OFF);
}
static void radioMenuTheme(uint8_t){ lv_async_call(rebuildKeepTab, NULL); }

int  ruiRangeKm(){ return sRange; }
int  ruiSondeRangeKm(){ return sSRange; }
void ruiShowTab(int t){ if (t >= 0 && t < TAB_N) lv_tabview_set_act(tv, t, LV_ANIM_OFF); }
bool ruiPlanesTabActive(){ return lv_tabview_get_tab_act(tv) == T_PLANES; }
bool ruiIssTabActive(){ return lv_tabview_get_tab_act(tv) == T_ISS; }
bool ruiSunTabActive(){ return lv_tabview_get_tab_act(tv) == T_SUN; }
int  ruiSdoWanted(){ return sSdoWant; }
bool ruiSondesTabActive(){ return lv_tabview_get_tab_act(tv) == T_SONDES; }

// ---- construction ---------------------------------------------------------------------------
static void buildRadarTab(lv_obj_t* tab, Radar& R, lv_obj_t*& head, lv_obj_t*& list){
  lv_obj_set_flex_flow(tab, LV_FLEX_FLOW_ROW);
  lv_obj_set_style_pad_all(tab, 2, 0);
  lv_obj_clear_flag(tab, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_style_pad_ver(tab, 3, 0);            // barre d'onglets 38 px : le radar (196) tient juste
  buildRadar(tab, R);
  lv_obj_t* col = lv_obj_create(tab);
  lv_obj_remove_style_all(col);
  lv_obj_set_size(col, 112, RADAR);
  lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_row(col, 3, 0);
  lv_obj_set_style_bg_color(col, C(pal().dim), LV_PART_SCROLLBAR);
  head = mkCell(col, 112);
  list = mkCell(col, 112);
}

void ruiBuild(){
  F8  = font_glcd;          F8.fallback  = &lv_font_montserrat_12;   // 5x7, accents
  F16 = lv_font_unscii_16;  F16.fallback = &lv_font_montserrat_16;
  FU8 = lv_font_unscii_8;   FU8.fallback = &lv_font_montserrat_12;   // bandes : 8 px, chasse fixe
  sTheme = themeLoad();
  {
    Preferences pr; pr.begin("radio", false);
    sUnit = constrain((int)pr.getUChar("unit", 0), 0, NU - 1);
    sRi = constrain((int)pr.getUChar("ri", 1), 0, NR - 1);
    sSri = constrain((int)pr.getUChar("sri", 3), 0, NSR - 1);
    sAlP = pr.getBool("alP", true); sAlS = pr.getBool("alS", true); sAlI = pr.getBool("alI", true);
    pr.end();
    applyRanges();
  }
  const Palette& p = pal();

  lv_obj_t* scr = lv_scr_act();
  lv_obj_set_style_bg_color(scr, C(p.bg), 0);
  lv_obj_set_style_text_font(scr, &F8, 0);
  tv = lv_tabview_create(scr, LV_DIR_TOP, TAB_BAR_H);
  lv_obj_set_size(tv, 320, 240);
  lv_obj_set_style_bg_color(tv, C(p.bg), 0);
  lv_obj_t* btns = lv_tabview_get_tab_btns(tv);
  lv_obj_set_style_bg_color(btns, C(p.panel), 0);
  lv_obj_set_style_border_color(btns, C(p.line), 0);
  lv_obj_set_style_border_width(btns, 1, 0);
  lv_obj_set_style_border_side(btns, LV_BORDER_SIDE_BOTTOM, 0);
  lv_obj_set_style_bg_opa(btns, LV_OPA_TRANSP, LV_PART_ITEMS | LV_STATE_CHECKED);
  lv_obj_set_style_border_color(btns, C(p.accent), LV_PART_ITEMS | LV_STATE_CHECKED);
  lv_obj_set_style_border_width(btns, 2, LV_PART_ITEMS | LV_STATE_CHECKED);
  lv_obj_set_style_border_side(btns, LV_BORDER_SIDE_BOTTOM, LV_PART_ITEMS | LV_STATE_CHECKED);
  lv_obj_set_style_bg_color(btns, C(p.line), LV_PART_ITEMS | LV_STATE_PRESSED);
  menuAttach("RADIO v" APP_VERSION, radioMenuTheme, tv, TAB_KIND, nullptr, TAB_N);   // icones sans noms   // 1 toucher : sections ; 2 : reglages
  // grille des sections : icones kaki (HF : Terre ; VHF : antenne ; avions ; ballons ; ISS ;
  // soleil et ses ondes ; parametres : engrenage du lanceur)
  static const lv_img_dsc_t* const NAV_IMG[TAB_N] = { &menuicon_terre, &menuicon_antenne, &menuicon_avion,
      &menuicon_ballon, &menuicon_iss, &menuicon_soleil_ondes, &menuicon_param };
  menuSetImages(NAV_IMG);

  // HF : bandes en tete, puis valeurs solaires
  sTab[T_HF] = mkTab();
  lblBands = mkCell(sTab[T_HF], W_FULL);
  lv_obj_set_style_text_font(lblBands, &FU8, 0);           // bandes (valeurs solaires : onglet SOLEIL)
  lv_obj_set_style_text_line_space(lblBands, 5, 0);
  lblGrey  = mkCell(sTab[T_HF], W_FULL);
  lblHfAge = mkCell(sTab[T_HF], W_FULL);

  // VHF
  sTab[T_VHF] = mkTab();
  for (int i = 0; i < 6; i++) vhfCell[i] = mkCell(sTab[T_VHF], W_HALF);
  lv_obj_t* tt = mkCell(sTab[T_VHF], W_FULL);
  lv_label_set_text_fmt(tt, "#%06lx TROPO à %s (gradient de réfractivité)#", (unsigned long)kc(IK_ANTENNA), gCfg.city);
  lv_obj_set_style_pad_top(tt, 4, 0);
  for (int i = 0; i < 6; i++) tropoCell[i] = mkCell(sTab[T_VHF], W_HALF);
  lv_obj_t* bars = lv_obj_create(sTab[T_VHF]);
  lv_obj_remove_style_all(bars);
  lv_obj_set_size(bars, W_FULL, 34);
  lv_obj_set_flex_flow(bars, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(bars, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
  lv_obj_set_style_pad_column(bars, 3, 0);
  for (int i = 0; i < 13; i++){
    trendBar[i] = lv_obj_create(bars);
    lv_obj_remove_style_all(trendBar[i]);
    lv_obj_set_size(trendBar[i], 20, 4);
    lv_obj_set_style_bg_opa(trendBar[i], LV_OPA_COVER, 0);
  }
  lblTrendHours = mkCell(sTab[T_VHF], W_FULL);
  lblVhfAge = mkCell(sTab[T_VHF], W_FULL);

  // AVIONS et SONDES
  sTab[T_PLANES] = mkTab();
  buildRadarTab(sTab[T_PLANES], rdPlanes, lblPlaneHead, lblPlaneList);
  sTab[T_SONDES] = mkTab();
  buildRadarTab(sTab[T_SONDES], rdSondes, lblSondeHead, lblSondeList);

  // ISS : position (calculee chaque seconde), passages, SSTV et repeteur FM
  sTab[T_ISS] = mkTab();
  lblIssPos   = mkCell(sTab[T_ISS], W_FULL);
  lblIssSky   = mkCell(sTab[T_ISS], W_FULL);
  lblIssPass  = mkCell(sTab[T_ISS], W_FULL);
  lblIssRadio = mkCell(sTab[T_ISS], W_FULL);
  for (lv_obj_t* o : { lblIssSky, lblIssPass, lblIssRadio }) lv_obj_set_style_pad_top(o, 5, 0);

  // SOLEIL : image a gauche, echelles et indices a droite
  {
    lv_obj_t* st = sTab[T_SUN] = mkTab();
    lv_obj_set_style_bg_color(st, lv_color_black(), 0);   // fond noir : le Soleil ressort
    lv_obj_set_style_bg_opa(st, LV_OPA_COVER, 0);
    lv_obj_set_flex_flow(st, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_style_pad_column(st, 6, 0);
    lv_obj_set_style_pad_row(st, 4, 0);
    lv_obj_t* left = lv_obj_create(st);
    lv_obj_remove_style_all(left);
    lv_obj_set_size(left, 128, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(left, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(left, 2, 0);
    lv_obj_clear_flag(left, LV_OBJ_FLAG_SCROLLABLE);
    imgSdo = lv_img_create(left);
    lv_obj_set_size(imgSdo, SDO_PX, SDO_PX);
    lv_obj_set_style_bg_color(imgSdo, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(imgSdo, LV_OPA_COVER, 0);
    lv_obj_add_flag(imgSdo, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(imgSdo, [](lv_event_t*){
      sSdoWant = (sSdoWant + 1) % SDO_VIEWS;               // la boucle telecharge la vue demandee
      ruiUpdateSdo();
    }, LV_EVENT_CLICKED, NULL);
    lblSdo = mkCell(left, 128);
    lv_obj_t* right = lv_obj_create(st);
    lv_obj_remove_style_all(right);
    lv_obj_set_size(right, W_FULL - 128 - 6, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(right, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_style_pad_column(right, 4, 0);
    lv_obj_set_style_pad_row(right, 4, 0);
    lv_obj_clear_flag(right, LV_OBJ_FLAG_SCROLLABLE);
    for (int i = 0; i < 3; i++){                             // R / S / G : pastille + texte, une ligne chacune
      scaleBox[i] = lv_obj_create(right);                    // pastille de couleur
      lv_obj_remove_style_all(scaleBox[i]);
      lv_obj_set_size(scaleBox[i], 10, 10);
      lv_obj_set_style_radius(scaleBox[i], LV_RADIUS_CIRCLE, 0);
      lv_obj_set_style_bg_opa(scaleBox[i], LV_OPA_COVER, 0);
      scaleVal[i] = mkCell(right, W_FULL - 128 - 6 - 16);
    }
    lblSun = mkCell(right, W_FULL - 128 - 6);
    lv_obj_t* hq = mkCell(st, W_FULL);                       // valeurs solaires de N0NBH (ex-onglet HF)
    lv_label_set_text_fmt(hq, "#%06lx Indices N0NBH (hamqsl.com)#", (unsigned long)kc(IK_SUN));
    lv_obj_set_style_pad_top(hq, 4, 0);
    for (int i = 0; i < 10; i++) hfCell[i] = mkCell(st, W_HALF);
    lblSunAge = mkCell(st, W_FULL);
  }

  // ETAT (parametres) : tout tient a l'ecran, sans defilement. Une rangee par reglage, reperee par
  // une icone (globe : unite ; avion, ballon : portees ; cloche : alarmes) ; H explique tout
  lv_obj_t* st = sTab[T_STATE] = mkTab();
  lv_obj_set_flex_flow(st, LV_FLEX_FLOW_ROW_WRAP);
  lv_obj_set_style_pad_row(st, 6, 0);
  lv_obj_set_style_pad_column(st, 4, 0);
  lv_obj_clear_flag(st, LV_OBJ_FLAG_SCROLLABLE);
  auto icon = [&](lv_obj_t* par, const lv_img_dsc_t* img){
    lv_obj_t* im = lv_img_create(par);
    lv_img_set_src(im, img);
    lv_obj_clear_flag(im, LV_OBJ_FLAG_CLICKABLE);
    return im;
  };
  auto marker = [&](const lv_img_dsc_t* img){                 // repere de rangee (icone 30 px)
    lv_obj_t* m = lv_obj_create(st);
    lv_obj_remove_style_all(m);
    lv_obj_set_size(m, 34, 38);
    lv_obj_clear_flag(m, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_center(icon(m, img));
  };
  {                                                    // bandeau : heure + date, aide, Wi-Fi, fermer
    lv_obj_t* bar = lv_obj_create(st);
    lv_obj_remove_style_all(bar);
    lv_obj_set_size(bar, W_FULL, 30);
    lv_obj_set_style_bg_color(bar, C(p.panel), 0);
    lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(bar, 4, 0);
    lv_obj_clear_flag(bar, LV_OBJ_FLAG_SCROLLABLE);
    lblStClock = lv_label_create(bar);
    lv_obj_set_style_text_font(lblStClock, &FU8, 0);
    lv_obj_set_style_text_color(lblStClock, C(p.accent), 0);
    lv_label_set_text(lblStClock, "--:--");
    lv_obj_align(lblStClock, LV_ALIGN_LEFT_MID, 6, 1);
    lblStDate = lv_label_create(bar);                  // date en petit, a cote de l'heure
    lv_obj_set_style_text_font(lblStDate, &F8, 0);
    lv_obj_set_style_text_color(lblStDate, C(p.text), 0);
    lv_label_set_text(lblStDate, "");
    lv_obj_align(lblStDate, LV_ALIGN_LEFT_MID, 52, 1);
    lblStWifi = lv_label_create(bar);
    lv_obj_set_style_text_font(lblStWifi, &lv_font_montserrat_16, 0);
    lv_label_set_text(lblStWifi, LV_SYMBOL_WIFI);
    lv_obj_align(lblStWifi, LV_ALIGN_RIGHT_MID, -54, 0);
    auto barBtn = [&](int dx, const char* t, const lv_font_t* f, lv_event_cb_t cb){
      lv_obj_t* x = lv_btn_create(bar);
      lv_obj_set_size(x, 42, 26);
      lv_obj_align(x, LV_ALIGN_RIGHT_MID, dx, 0);
      lv_obj_set_style_radius(x, 4, 0);
      lv_obj_set_style_shadow_width(x, 0, 0);
      lv_obj_set_style_bg_color(x, C(p.bg), 0);
      lv_obj_set_style_bg_color(x, C(p.line), LV_STATE_PRESSED);
      lv_obj_set_style_border_width(x, 2, 0);
      lv_obj_set_style_border_color(x, C(p.accent), 0);
      lv_obj_set_ext_click_area(x, 6);
      lv_obj_add_event_cb(x, cb, LV_EVENT_CLICKED, nullptr);
      lv_obj_t* xl = lv_label_create(x);
      lv_obj_set_style_text_font(xl, f, 0);
      lv_obj_set_style_text_color(xl, C(p.accent), 0);
      lv_label_set_text(xl, t);
      lv_obj_center(xl);
    };
    barBtn(-2, LV_SYMBOL_CLOSE, &lv_font_montserrat_16, [](lv_event_t*){ lv_tabview_set_act(tv, sLastTab, LV_ANIM_OFF); });
    barBtn(-100, "H", &FU8, [](lv_event_t*){ stateHelpOpen(); });
  }
  menuSetNoTapTab(T_STATE);                            // ici un toucher vise un bouton : pas de grille
  // unite
  marker(&menuicon_terre_30);
  static const char* UNAME[NU] = { "km", "miles", "NM" };
  for (int i = 0; i < NU; i++) btnUnit[i] = mkBtn(st, (W_FULL - 38 - 4 * (NU - 1)) / NU, 38, UNAME[i], unit_cb, (void*)(intptr_t)i);
  // portee avions
  marker(&menuicon_avion_30);
  for (int i = 0; i < NR; i++) btnRange[i] = mkBtn(st, (W_FULL - 38 - 4 * (NR - 1)) / NR, 38, "", range_cb, (void*)(intptr_t)i);
  // portee ballons-sondes
  marker(&menuicon_ballon_30);
  for (int i = 0; i < NSR; i++) btnSRange[i] = mkBtn(st, (W_FULL - 38 - 4 * (NSR - 1)) / NSR, 38, "", srange_cb, (void*)(intptr_t)i);
  labelRanges();
  // alarmes sonores : boutons a icone (avion, ballon, ISS)
  marker(&menuicon_cloche_30);
  {
    const lv_img_dsc_t* IMG[3] = { &menuicon_avion_30, &menuicon_ballon_30, &menuicon_iss_30 };
    for (int i = 0; i < 3; i++){
      btnAl[i] = mkBtn(st, (W_FULL - 38 - 8) / 3, 38, "", alarm_cb, (void*)(intptr_t)i);
      lv_obj_add_flag(lv_obj_get_child(btnAl[i], 0), LV_OBJ_FLAG_HIDDEN);   // pas de texte
      imgAl[i] = icon(btnAl[i], IMG[i]);
      lv_obj_center(imgAl[i]);
    }
  }
  styleAlarms();

  ruiUpdateHf(); ruiUpdateVhf(); ruiUpdatePlanes(); ruiUpdateSondes(); ruiUpdateIss(); ruiUpdateSun(); ruiUpdateSdo(); ruiTick1s();
}

// ---- HF -------------------------------------------------------------------------------------
static bool isDay(){ return gSun.alt > -0.833; }

void ruiUpdateHf(){
  const Palette& p = pal();
  const HfData& h = gHf;

  // une ligne par bande (plan de bandes IARU region 1). N0NBH donne 4 groupes :
  // chaque bande prend la qualite de son groupe ; 2200 m, 630 m et 160 m (non
  // couvertes par N0NBH) reprennent celle de 80-40 m (marquees *).
  struct B { const char* name; const char* freq; uint8_t grp; };
  static const int NB = 12, NEST = 3;
  static const B BANDS[NB] = {
    {"2200m", "0.1357-0.1378", 0}, {"630m", "0.472-0.479", 0},
    {"160m", "1.810-2.000",   0}, {"80m", "3.500-3.800",   0}, {"60m", "5.351-5.366", 0},
    {"40m",  "7.000-7.200",   0}, {"30m", "10.100-10.150", 1}, {"20m", "14.000-14.350", 1},
    {"17m",  "18.068-18.168", 2}, {"15m", "21.000-21.450", 2}, {"12m", "24.890-24.990", 3},
    {"10m",  "28.000-29.700", 3}};
  bool day = isDay();
  auto qc = [&](int8_t q) -> unsigned long {
    return q == 2 ? p.ok : q == 1 ? p.warn : q == 0 ? p.bad : p.dim; };
  auto qs = [](int8_t q) -> const char* { return q == 2 ? "BON" : q == 1 ? "MOY" : q == 0 ? "MAU" : "--"; };
  String t;
  char b[160];
  // police 8 x 16 : 40 caracteres par ligne
  snprintf(b, sizeof(b), "#%06lx BANDE MHz          %s %s#\n", (unsigned long)kc(IK_SUN),
           day ? "[JOUR]" : " JOUR ", day ? "NUIT" : "[NUIT]");
  t += b;
  for (int i = 0; i < NB; i++){
    int8_t qd = h.bandDay[BANDS[i].grp], qn = h.bandNight[BANDS[i].grp];
    snprintf(b, sizeof(b), "#%06lx %-5s# %-13s #%06lx %-3s#   #%06lx %-3s#%s\n",
             (unsigned long)p.text, BANDS[i].name, BANDS[i].freq,
             qc(qd), qs(qd), qc(qn), qs(qn), i < NEST ? "*" : "");
    t += b;
  }
  snprintf(b, sizeof(b), "#%06lx * estimé d'après 80-40 m#", (unsigned long)p.dim);
  t += b;
  lv_label_set_text(lblBands, t.c_str());

  char v[10][28];
  static const char* K[10] = {"SFI", "Taches", "Indice A", "Indice K", "Rayons X",
                              "Protons", "Vent sol.", "Champ Bz", "Géomag.", "Bruit"};
  bool hl[10] = {false};
  if (!h.valid){ for (int i = 0; i < 10; i++) snprintf(v[i], 28, "--"); }
  else {
    snprintf(v[0], 28, "%d", h.sfi);               hl[0] = h.sfi >= 150;
    snprintf(v[1], 28, "%d", h.sunspots);
    snprintf(v[2], 28, "%d", h.aIndex);            hl[2] = h.aIndex >= 20;
    snprintf(v[3], 28, "%d", h.kIndex);            hl[3] = h.kIndex >= 5;
    snprintf(v[4], 28, "%s", h.xray);              hl[4] = h.xray[0] == 'M' || h.xray[0] == 'X';
    snprintf(v[5], 28, "%d", h.protons);
    snprintf(v[6], 28, "%.0f km/s", h.solarWind);  hl[6] = h.solarWind >= 600;
    if (h.magField > -999) snprintf(v[7], 28, "%.1f nT", h.magField); else snprintf(v[7], 28, "--");
    snprintf(v[8], 28, "%s", h.geomag);
    snprintf(v[9], 28, "%s", h.noise);
  }
  for (int i = 0; i < 10; i++) setKV(hfCell[i], K[i], v[i], hl[i]);
}

// ligne grise : +/- 30 min autour du lever et du coucher du Soleil
static void updateGreyline(){
  const Palette& p = pal();
  char m1[8], m2[8], s1[8], s2[8], b[200];
  fmtHour(gSun.riseLocal - 0.5, m1, sizeof(m1)); fmtHour(gSun.riseLocal + 0.5, m2, sizeof(m2));
  fmtHour(gSun.setLocal - 0.5, s1, sizeof(s1));  fmtHour(gSun.setLocal + 0.5, s2, sizeof(s2));
  bool now = fabs(gSun.alt) < 6.0;               // soleil proche de l'horizon
  if (now) snprintf(b, sizeof(b), "#%06lx Ligne grise# matin %s-%s  soir %s-%s\n"
                    "#%06lx >> en cours : DX en ligne grise favorable#",
                    (unsigned long)p.dim, m1, m2, s1, s2, (unsigned long)p.accent);
  else snprintf(b, sizeof(b), "#%06lx Ligne grise# matin %s-%s  soir %s-%s", (unsigned long)p.dim, m1, m2, s1, s2);
  lv_label_set_text(lblGrey, b);
}

// ---- VHF ------------------------------------------------------------------------------------
void ruiUpdateVhf(){
  const Palette& p = pal();
  const HfData& h = gHf;
  char v[6][28];
  static const char* K[6] = {"Aurore VHF", "Indice K", "Ovale aurore", "Es Europe", "Es 6 m", "Es 4 m"};
  bool hl[6] = {false};
  if (!h.valid){ for (int i = 0; i < 6; i++) snprintf(v[i], 28, "--"); }
  else {
    snprintf(v[0], 28, "%s", vhfText(h.vhfAurora)); hl[0] = strcmp(h.vhfAurora, "Band Closed") != 0;
    snprintf(v[1], 28, "%d", h.kIndex);             hl[1] = h.kIndex >= 5;
    snprintf(v[2], 28, "%.1f" DEG " N", h.auroraLat);
    snprintf(v[3], 28, "%s", vhfText(h.esEurope));  hl[3] = strcmp(h.esEurope, "Band Closed") != 0;
    snprintf(v[4], 28, "%s", vhfText(h.es6m));      hl[4] = strcmp(h.es6m, "Band Closed") != 0;
    snprintf(v[5], 28, "%s", vhfText(h.es4m));      hl[5] = strcmp(h.es4m, "Band Closed") != 0;
  }
  for (int i = 0; i < 6; i++) setKV(vhfCell[i], K[i], v[i], hl[i]);

  const TropoData& t = gTropo;
  char w[6][28];
  static const char* KT[6] = {"Sol-800 m", "Verdict", "800-1500 m", "N au sol", "Inversion", "T sol/800/1500"};
  bool hlt[6] = {false};
  if (!t.valid){ for (int i = 0; i < 6; i++) snprintf(w[i], 28, "--"); }
  else {
    snprintf(w[0], 28, "%.0f N/km", t.g1);          hlt[0] = tropoLevel(t.g1) >= 2;
    snprintf(w[1], 28, "%s", tropoText(t.g1));      hlt[1] = tropoLevel(t.g1) >= 2;
    snprintf(w[2], 28, "%.0f N/km", t.g2);          hlt[2] = tropoLevel(t.g2) >= 2;
    snprintf(w[3], 28, "%.0f", t.nSurf);
    bool inv = t.t925 > t.tSurf || t.t850 > t.t925;
    snprintf(w[4], 28, "%s", inv ? "oui" : "non");  hlt[4] = inv;
    snprintf(w[5], 28, "%.0f/%.0f/%.0f" DEG, t.tSurf, t.t925, t.t850);
  }
  for (int i = 0; i < 6; i++) setKV(tropoCell[i], KT[i], w[i], hlt[i]);

  for (int i = 0; i < 13; i++){                    // plus le gradient est negatif, plus la barre est haute
    if (i >= t.nTrend){ lv_obj_add_flag(trendBar[i], LV_OBJ_FLAG_HIDDEN); continue; }
    lv_obj_clear_flag(trendBar[i], LV_OBJ_FLAG_HIDDEN);
    float g = t.trend[i];
    int lvl = tropoLevel(g);
    uint32_t c = lvl == 3 ? p.ok : lvl == 2 ? p.warn : lvl == 1 ? p.dim : p.bad;
    lv_obj_set_height(trendBar[i], constrain((int)(-g / 6.0f), 3, 34));
    lv_obj_set_style_bg_color(trendBar[i], C(c), 0);
  }
  char b[120];
  if (t.valid) snprintf(b, sizeof(b), "#%06lx %02dh%*s+6h%*s+12h#\n#%06lx haut et vif = meilleure tropo (2 m / 70 cm)#",
                        (unsigned long)p.dim, t.hour0, 12, "", 10, "", (unsigned long)p.dim);
  else snprintf(b, sizeof(b), "#%06lx tendance 12 h : --#", (unsigned long)p.dim);
  lv_label_set_text(lblTrendHours, b);
}

// ---- AVIONS ---------------------------------------------------------------------------------
void ruiUpdatePlanes(){
  const Palette& p = pal();
  const AdsbData& a = gAdsb;
  char b[48];
  snprintf(b, sizeof(b), "%d %s", RANGES[sUnit][sRi], UN[sUnit]);
  lv_label_set_text(rdPlanes.range, b);
  int shown = 0;
  String list;
  for (int i = 0; i < RMAX; i++){
    bool ok = a.valid && i < a.n && a.p[i].dist <= sRange;
    if (!ok){ radarHide(rdPlanes, i); continue; }
    const Plane& q = a.p[i];
    int x, y;
    radarPos(q.dist, sRange, q.dir, x, y);
    uint32_t col = q.ground ? p.dim : q.altFt < 10000 ? p.text : kc(IK_PLANE);   // bas / haut
    radarDot(rdPlanes, i, x, y, col, (shown < 4 && q.flight[0]) ? q.flight : nullptr);
    lv_obj_add_flag(rdPlanes.mark[i], LV_OBJ_FLAG_HIDDEN);
    if (q.track >= 0){                          // trait = cap de l'avion
      float tr = q.track * DEG_TO_RAD;
      radarLine(rdPlanes, i, x, y, x + (int)(10 * sinf(tr)), y - (int)(10 * cosf(tr)), col);
    } else lv_obj_add_flag(rdPlanes.line[i], LV_OBJ_FLAG_HIDDEN);
    if (shown < 8){
      char alt[12];
      if (q.ground) snprintf(alt, sizeof(alt), "SOL");
      else if (q.altFt >= 10000) snprintf(alt, sizeof(alt), "FL%03d", q.altFt / 100);
      else snprintf(alt, sizeof(alt), "%dft", q.altFt);
      char l1[96];
      snprintf(l1, sizeof(l1), "#%06lx %s# %s\n#%06lx %s %.0f%s %.0f" DEG "#\n",
               (unsigned long)col, q.flight[0] ? q.flight : q.reg, q.type,
               (unsigned long)p.dim, alt, toU(q.dist), UN[sUnit], q.dir);
      list += l1;
    }
    shown++;
  }
  list.trim();
  if (!a.valid) snprintf(b, sizeof(b), "#%06lx recherche...#", (unsigned long)p.dim);
  else snprintf(b, sizeof(b), "#%06lx %d avion%s#", (unsigned long)kc(IK_PLANE), shown, shown > 1 ? "s" : "");
  lv_label_set_text(lblPlaneHead, b);
  lv_label_set_text(lblPlaneList, list.length() ? list.c_str() : (a.valid ? "aucun avion\nà portée" : ""));
}

// ---- SONDES ---------------------------------------------------------------------------------
void ruiUpdateSondes(){
  const Palette& p = pal();
  const SondeData& d = gSondes;
  char b[64];
  snprintf(b, sizeof(b), "%d %s", SRANGES[sUnit][sSri], UN[sUnit]);
  lv_label_set_text(rdSondes.range, b);
  int shown = 0;
  String list;
  for (int i = 0; i < RMAX; i++){
    bool ok = d.valid && i < d.n && d.s[i].dist <= sSRange;
    if (!ok){ radarHide(rdSondes, i); continue; }
    const Sonde& s = d.s[i];
    bool fresh = s.ageS < 900;                   // position de moins de 15 min
    uint32_t col = !fresh ? p.dim : s.vz < -1 ? p.alert : kc(IK_BALLOON);   // descente en couleur d'alerte
    int x, y;
    radarPos(s.dist, sSRange, s.dir, x, y);
    radarDot(rdSondes, i, x, y, col, shown < 3 ? s.serial : nullptr);
    if (s.hasLand || s.landEstimated){           // trait jusqu'au point d'atterrissage prevu
      int lx, ly;
      radarPos(s.landDist, sSRange, s.landDir, lx, ly);
      radarLine(rdSondes, i, x, y, lx, ly, p.dim);
      lv_obj_set_style_border_color(rdSondes.mark[i], C(col), 0);
      lv_obj_set_pos(rdSondes.mark[i], lx - 2, ly - 2);
      lv_obj_clear_flag(rdSondes.mark[i], LV_OBJ_FLAG_HIDDEN);
    } else {
      lv_obj_add_flag(rdSondes.line[i], LV_OBJ_FLAG_HIDDEN);
      lv_obj_add_flag(rdSondes.mark[i], LV_OBJ_FLAG_HIDDEN);
    }
    if (shown < 3){
      char l[200], land[48] = "";
      if (s.hasLand || s.landEstimated)
        snprintf(land, sizeof(land), "\n#%06lx %s %.0f%s %.0f" DEG "#", (unsigned long)col,
                 s.hasLand ? "Atr" : "Atr~", toU(s.landDist), UN[sUnit], s.landDir);
      char age[16];
      if (s.ageS < 120) snprintf(age, sizeof(age), "%lus", (unsigned long)s.ageS);
      else snprintf(age, sizeof(age), "%lumin", (unsigned long)(s.ageS / 60));
      snprintf(l, sizeof(l), "#%06lx %s#\n%.3f MHz\n%.0fm %s%.1fm/s\n#%06lx %.0f%s %.0f" DEG " %s#%s\n",
               (unsigned long)col, s.serial, s.freq, s.alt, s.vz < 0 ? "\xE2\x86\x93" : "\xE2\x86\x91", fabsf(s.vz),
               (unsigned long)p.dim, toU(s.dist), UN[sUnit], s.dir, age, land);
      list += l;
    }
    shown++;
  }
  list.trim();
  if (!d.valid) snprintf(b, sizeof(b), "#%06lx recherche...#", (unsigned long)p.dim);
  else snprintf(b, sizeof(b), "#%06lx %d sonde%s (3 h)#", (unsigned long)kc(IK_BALLOON), shown, shown > 1 ? "s" : "");
  lv_label_set_text(lblSondeHead, b);
  lv_label_set_text(lblSondeList, list.length() ? list.c_str()
                    : (d.valid ? "aucune sonde\nreçue à portée\n\nlâchers vers\n11h et 23h UTC" : ""));
}

// ---- ISS ------------------------------------------------------------------------------------
static const char* compass(float az){
  static const char* D[8] = { "N", "NE", "E", "SE", "S", "SO", "O", "NO" };
  return D[((int)((az + 22.5f) / 45.0f)) & 7];
}
static void fmtLocal(uint32_t t, char* out, size_t n, bool withDay){
  static const char* J[7] = { "dim", "lun", "mar", "mer", "jeu", "ven", "sam" };
  time_t tt = t; struct tm l; localtime_r(&tt, &l);
  if (withDay) snprintf(out, n, "%s %02d:%02d", J[l.tm_wday], l.tm_hour, l.tm_min);
  else snprintf(out, n, "%02d:%02d", l.tm_hour, l.tm_min);
}
static String agoUnix(uint32_t t){                       // "il y a 2 h 10"
  uint32_t now = time(nullptr);
  if (!t || now < t) return "--";
  uint32_t m = (now - t) / 60;
  char b[24];
  if (m < 60) snprintf(b, sizeof(b), "il y a %lu min", (unsigned long)m);
  else snprintf(b, sizeof(b), "il y a %lu h %02lu", (unsigned long)(m / 60), (unsigned long)(m % 60));
  return b;
}

// position, vue depuis chez toi : chaque seconde
static void issLive(){
  if (!lblIssPos) return;
  const Palette& p = pal();
  char b[220];
  IssNow n;
  uint32_t now = time(nullptr);
  if (!issNow(gCfg.lat, gCfg.lon, now, n)){
    snprintf(b, sizeof(b), "#%06lx ISS# #%06lx calcul de l'orbite...#", (unsigned long)kc(IK_ROCKET), (unsigned long)p.dim);
    lv_label_set_text(lblIssPos, b); lv_label_set_text(lblIssSky, ""); return;
  }
  // vitesse orbitale : v = sqrt(GM / r)
  float v = sqrtf(398600.4418f / (6371.0f + n.altKm)) * 3600.0f;          // km/h
  static const char* const SPD[3] = { "km/h", "mph", "nœuds" };
  snprintf(b, sizeof(b), "#%06lx ISS#  %.1f" DEG "%c %.1f" DEG "%c   alt %.0f %s   %.0f %s",
           (unsigned long)kc(IK_ROCKET), fabsf(n.lat), n.lat >= 0 ? 'N' : 'S', fabsf(n.lon), n.lon >= 0 ? 'E' : 'O',
           toU(n.altKm), UN[sUnit], toU(v), SPD[sUnit]);
  lv_label_set_text(lblIssPos, b);
  if (n.el > 0){
    float dop = -145800.0f * n.rangeRate / 299792.458f;                   // Hz -> affiche en kHz
    snprintf(b, sizeof(b), "#%06lx Depuis %s :# az %.0f" DEG " (%s)  élév %.0f" DEG "  %.0f %s\n"
             "#%06lx >> AU-DESSUS DE L'HORIZON : contact possible#\n#%06lx Doppler sur 145,800 : %+.1f kHz%s#",
             (unsigned long)p.dim, gCfg.city, n.az, compass(n.az), n.el, toU(n.distKm), UN[sUnit],
             (unsigned long)p.ok, (unsigned long)p.text, dop / 1000.0f, n.sunlit ? "  (éclairée)" : "");
  } else {
    snprintf(b, sizeof(b), "#%06lx Depuis %s :# az %.0f" DEG " (%s)  élév %.0f" DEG "  %.0f %s\n#%06lx sous l'horizon#",
             (unsigned long)p.dim, gCfg.city, n.az, compass(n.az), n.el, toU(n.distKm), UN[sUnit], (unsigned long)p.dim);
  }
  lv_label_set_text(lblIssSky, b);
}

// passages et radio : apres chaque lecture
void ruiUpdateIss(){
  if (!lblIssPass) return;
  const Palette& p = pal();
  const IssData& d = gIss;
  String t;
  char b[160];
  snprintf(b, sizeof(b), "#%06lx Prochains passages (élévation > 10" DEG ")#\n", (unsigned long)kc(IK_ROCKET));
  t += b;
  if (!d.tleOk) t += "  orbite en cours de téléchargement...";
  else if (!d.nPass) t += "  calcul en cours...";
  for (int i = 0; i < d.nPass; i++){
    const IssPass& q = d.pass[i];
    char a[16], z[8];
    fmtLocal(q.start, a, sizeof(a), true); fmtLocal(q.end, z, sizeof(z), false);
    unsigned long col = q.maxEl >= 40 ? p.ok : q.maxEl >= 20 ? p.text : p.dim;
    snprintf(b, sizeof(b), "  #%06lx %s-%s  max %2.0f" DEG "  %s>%s%s#\n", col, a, z, q.maxEl,
             compass(q.azStart), compass(q.azEnd), q.sunlit ? "  visible" : "");
    t += b;
  }
  t.trim();
  lv_label_set_text(lblIssPass, t.c_str());

  t = "";
  snprintf(b, sizeof(b), "#%06lx SSTV# 145,800 MHz FM (PD120 / PD180)\n", (unsigned long)kc(IK_ROCKET));
  t += b;
  if (!d.statusOk) t += "  rapports AMSAT : recherche...\n";
  else if (d.sstvHeard){
    snprintf(b, sizeof(b), "  #%06lx EMISSIONS EN COURS# : entendues %s\n  #%06lx (%d rapport%s en 48 h)#\n",
             (unsigned long)p.ok, agoUnix(d.sstvLast).c_str(), (unsigned long)p.dim, d.sstvHeard, d.sstvHeard > 1 ? "s" : "");
    t += b;
  } else {
    snprintf(b, sizeof(b), "  #%06lx aucune émission signalée en 48 h#\n", (unsigned long)p.dim);
    t += b;
  }
  snprintf(b, sizeof(b), "#%06lx Répéteur FM# montée 145,990 (67 Hz)  descente 437,800\n", (unsigned long)kc(IK_ANTENNA));
  t += b;
  if (d.statusOk){
    if (d.fmHeard) snprintf(b, sizeof(b), "  #%06lx actif# : entendu %s", (unsigned long)p.ok, agoUnix(d.fmLast).c_str());
    else snprintf(b, sizeof(b), "  #%06lx pas de rapport en 6 h#", (unsigned long)p.dim);
    t += b;
  }
  snprintf(b, sizeof(b), "\n#%06lx Sources : ARISS (orbite), status.amsat.org#", (unsigned long)p.dim);
  t += b;
  lv_label_set_text(lblIssRadio, t.c_str());
}

// ---- SOLEIL ---------------------------------------------------------------------------------
static uint32_t scaleColor(int v){ const Palette& p = pal(); return v < 0 ? p.dim : v == 0 ? p.ok : v <= 2 ? p.warn : p.bad; }

void ruiUpdateSun(){
  if (!lblSun) return;
  const Palette& p = pal();
  const SolarData& d = gSolar;
  int8_t sc[3] = { d.r, d.s, d.g };
  static const char* const SN[3] = { "pannes radio", "radiations", "orage g\xC3\xA9omag." };
  static const char* const LV[6] = { "aucune", "mineure", "mod\xC3\xA9r\xC3\xA9e", "forte", "s\xC3\xA9v\xC3\xA8re", "extr\xC3\xAAme" };
  static const char L[3] = { 'R', 'S', 'G' };
  for (int i = 0; i < 3; i++){
    uint32_t c = scaleColor(sc[i]);
    lv_obj_set_style_bg_color(scaleBox[i], C(c), 0);
    char b[80];
    if (sc[i] < 0) snprintf(b, sizeof(b), "#%06lx %c-# #%06lx %s#", (unsigned long)c, L[i], (unsigned long)p.dim, SN[i]);
    else snprintf(b, sizeof(b), "#%06lx %c%d# %s #%06lx %s#", (unsigned long)c, L[i], sc[i], SN[i], (unsigned long)p.dim, LV[min(5, (int)sc[i])]);
    lv_label_set_text(scaleVal[i], b);
  }
  String t;
  char b[160];
  unsigned long D = p.dim, T = p.text;
  if (!d.valid){ lv_label_set_text(lblSun, "lecture NOAA..."); return; }
  snprintf(b, sizeof(b), "#%06lx Aujourd'hui# R1-2 %d%%  R3+ %d%%\nS1+ %d%%  G%d prévu\n", D,
           max(0, d.rMinor), max(0, d.rMajor), max(0, d.sProb), max(0, (int)d.gToday));
  t += b;
  unsigned long kc2 = d.kp >= 5 ? p.bad : d.kp >= 4 ? p.warn : T;
  snprintf(b, sizeof(b), "#%06lx Kp# #%06lx %.1f#  #%06lx max 24 h# %.1f\n", D, kc2, d.kp, D, d.kpMax24);
  t += b;
  unsigned long xc = d.xNow[0] == 'X' ? p.bad : d.xNow[0] == 'M' ? p.warn : T;
  snprintf(b, sizeof(b), "#%06lx Rayons X# #%06lx %s#  #%06lx max# %s\n", D, xc, d.xNow, D, d.xMax);
  t += b;
  snprintf(b, sizeof(b), "#%06lx Éruptions# 24 h : %dC %dM %dX\n           7 j : %dC %dM %dX\n", D,
           d.flC24, d.flM24, d.flX24, d.flC7, d.flM7, d.flX7);
  t += b;
  unsigned long wc = d.wind >= 600 ? p.warn : T, bc = d.bz <= -10 ? p.bad : d.bz < 0 ? p.warn : T;
  snprintf(b, sizeof(b), "#%06lx Vent# #%06lx %d km/s#  #%06lx Bz# #%06lx %d nT#\n#%06lx F10.7# %d", D, wc, d.wind, D, bc, d.bz, D, d.f107);
  t += b;
  lv_label_set_text(lblSun, t.c_str());
}

// l'image va etre liberee : l'objet ne doit plus la lire
void ruiSdoHide(){
  if (!imgSdo) return;
  lv_obj_add_flag(imgSdo, LV_OBJ_FLAG_HIDDEN);
  lv_img_cache_invalidate_src(&sdoDsc);
}

void ruiUpdateSdo(){
  if (!imgSdo) return;
  const Palette& p = pal();
  char b[96];
  if (gSdoImg && gSdoView >= 0){
    static const uint32_t TINT[SDO_VIEWS] = { 0xFFB347, 0xE8C04A, 0xFF5A2A };   // taches, couronne, chromosphere
    sdoDsc.header.cf = LV_IMG_CF_ALPHA_8BIT;               // luminosite, teintee par le style
    sdoDsc.header.always_zero = 0;
    sdoDsc.header.w = SDO_PX; sdoDsc.header.h = SDO_PX;
    sdoDsc.data_size = SDO_PX * SDO_PX;
    sdoDsc.data = gSdoImg;
    lv_img_cache_invalidate_src(&sdoDsc);
    lv_img_set_src(imgSdo, &sdoDsc);
    lv_obj_set_style_img_recolor(imgSdo, lv_color_hex(TINT[gSdoView]), 0);
    lv_obj_set_style_img_recolor_opa(imgSdo, LV_OPA_COVER, 0);
    lv_obj_clear_flag(imgSdo, LV_OBJ_FLAG_HIDDEN);
    lv_obj_invalidate(imgSdo);
  }
  bool loading = gSdoView != sSdoWant;
  snprintf(b, sizeof(b), "#%06lx %s#\n#%06lx %s#", (unsigned long)kc(IK_SUN), SDO_NAME[sSdoWant],
           (unsigned long)p.dim, loading ? "chargement..." : "toucher : autre vue");
  lv_label_set_text(lblSdo, b);
}

// ---- chaque seconde -------------------------------------------------------------------------
void ruiTick1s(){
  const Palette& p = pal();
  char b[128];
  { int a = lv_tabview_get_tab_act(tv); if (a != T_STATE) sLastTab = a; }
  if (lblStClock){                                     // bandeau des parametres
    time_t t = time(nullptr);
    if (t > 1700000000){
      struct tm lt; localtime_r(&t, &lt);
      static const char* const J[7] = { "dim", "lun", "mar", "mer", "jeu", "ven", "sam" };
      static const char* const M[12] = { "jan", "fev", "mar", "avr", "mai", "juin", "juil", "aout", "sep", "oct", "nov", "dec" };
      lv_label_set_text_fmt(lblStClock, "%02d:%02d", lt.tm_hour, lt.tm_min);
      lv_label_set_text_fmt(lblStDate, "%s %d %s", J[lt.tm_wday], lt.tm_mday, M[lt.tm_mon]);
    }
    lv_obj_set_style_text_color(lblStWifi, C(WiFi.status() == WL_CONNECTED ? p.accent : p.dim), 0);
  }
  issLive();
  if (lblSunAge){
    snprintf(b, sizeof(b), "#%06lx NOAA SWPC maj %s, image NASA SDO %s#", (unsigned long)p.dim,
             ago(gSolar.lastUpdate).c_str(), ago(gSdoTime).c_str());
    lv_label_set_text(lblSunAge, b);
  }
  updateGreyline();
  snprintf(b, sizeof(b), "#%06lx maj %s  (N0NBH %s)#", (unsigned long)p.dim, ago(gHf.lastUpdate).c_str(), gHf.updated);
  lv_label_set_text(lblHfAge, b);
  snprintf(b, sizeof(b), "#%06lx maj HF %s, tropo %s#", (unsigned long)p.dim,
           ago(gHf.lastUpdate).c_str(), ago(gTropo.lastUpdate).c_str());
  lv_label_set_text(lblVhfAge, b);
}
