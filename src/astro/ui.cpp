// ============================================================================
//  ui.cpp  —  Interface LVGL a 4 themes (vert phosphore, ambre, rouge, kaki)
//
//  7 onglets a icones, sans barre superieure : Reglages, Meteo, Soleil, Lune,
//  Planetes, Espace, Observations. Les donnees sont en 2 colonnes
//  "libelle valeur" ; les libelles sont teintes en ligne (recolor LVGL), donc
//  un changement de theme re-genere simplement tous les textes (uiRefreshAll).
// ============================================================================
#include "ui.h"
#include "astro.h"
#include "weather.h"
#include "display.h"
#include "config.h"
#include <lvgl.h>
#include <time.h>
#include <WiFi.h>
#include "theme.h"
#include "themeui.h"
#include "appconfig.h"
#include "bootsel.h"
#include "version.h"
#include "icons.h"
#include "observe.h"

#define DEG "\xC2\xB0"   // symbole degre (present dans les polices Montserrat)

// ---- themes (palettes partagees : common/theme.h) -------------------------------
static uint8_t sTheme = TH_GREEN;
static const Palette& pal(){ return PALS[sTheme]; }
static inline lv_color_t C(uint32_t hex){ return lv_color_hex(hex); }
static void loadTheme(){ sTheme = themeLoad(); }

// ---- labels a couleur fixe par role ----------------------------------------
enum Role : uint8_t { R_TEXT, R_DIM, R_ACCENT };
static const int MAX_LBL = 16;
static lv_obj_t* sLbl[MAX_LBL];
static Role      sRole[MAX_LBL];
static int       sLblN = 0;

// ---- elements ---------------------------------------------------------------
static const int TAB_N = 7;
// icone de chaque onglet, dans l'ordre des onglets
static const IconKind TAB_KIND[7] = { IK_GEAR, IK_EARTH, IK_SUN, IK_MOON, IK_SATURN, IK_ROCKET, IK_STAR };
static lv_obj_t *tv, *sTab[TAB_N];
// reglages
static lv_obj_t *lblClock, *lblDate, *lblWifiIcon, *lblWifi, *lblIp, *lblLoc, *lblTheme;
// boutons de l'onglet engrenage (recolores avec le theme) et sous-menus
static lv_obj_t *sBtns[8], *sBtnLbls[8];
static int sBtnN = 0;
static const int SUB_N = 3;
static lv_obj_t *subBtn[SUB_N] = {nullptr}, *subPane[SUB_N] = {nullptr};
static lv_obj_t *lblSys = nullptr;
static int sSub = 0;                              // 0 Affichage, 1 Reseau, 2 Systeme
static void showSub(int i);
// donnees
static lv_obj_t *lblTemp, *lblDesc, *wxCell[14];
static const int FC_N = 4;                                   // previsions heure par heure
static const lv_coord_t FC_W = 72;                           // 4 x 72 + 3 x 6 = 306 <= 308
static lv_obj_t *lblFcTitle, *fcHour[FC_N], *fcIcon[FC_N], *fcTemp[FC_N], *fcWind[FC_N];
static lv_obj_t *sunCell[21];
static lv_obj_t *lblCount, *lblCountDate, *lblPhase, *moonCell[10];
static lv_obj_t *plIcon[PLANET_COUNT], *plName[PLANET_COUNT], *plInfo[PLANET_COUNT], *lblPlanetMsg;
static lv_obj_t *spCell[14];
static const int OBS_N = 18;
static lv_obj_t *obsRow[OBS_N];

static const lv_coord_t W_FULL = 308, W_HALF = 151;   // 38 / 18 caracteres en unscii 8

// ---- polices pixel (sans lissage) ---------------------------------------------
// unscii 8 (8x8) pour les donnees, unscii 16 (16x16) pour les gros elements.
// Elles ne couvrent que l'ASCII : le degre et les symboles viennent de Montserrat
// via le mecanisme de police de secours de LVGL.
static lv_font_t F8, F16;
static void initFonts(){
  F8  = lv_font_unscii_8;   F8.fallback  = &lv_font_montserrat_12;
  F16 = lv_font_unscii_16;  F16.fallback = &lv_font_montserrat_16;
}

// ---- formatage ---------------------------------------------------------------
static void fmtHour(double h, char* out, size_t n){
  if (h < 0){ snprintf(out, n, "--:--"); return; }
  int hh = (int)h; int mm = (int)round((h - hh) * 60.0);
  if (mm == 60){ mm = 0; hh = (hh + 1) % 24; }
  snprintf(out, n, "%02d:%02d", hh, mm);
}
static void fmtDur(double h, char* out, size_t n){
  if (h < 0){ snprintf(out, n, "--"); return; }
  int hh = (int)h; int mm = (int)round((h - hh) * 60.0);
  if (mm == 60){ mm = 0; hh++; }
  snprintf(out, n, "%dh%02d", hh, mm);
}
static void fmtTT(time_t t, char* out, size_t n){
  if (t == 0){ snprintf(out, n, "--"); return; }
  struct tm l; localtime_r(&t, &l);
  strftime(out, n, "%d/%m %H:%M", &l);
}
static const char* cardinal(double az){
  static const char* D[8] = {"N","NE","E","SE","S","SO","O","NO"};
  return D[(int)((az + 22.5) / 45.0) & 7];
}

// "libelle valeur" : libelle teinte "dim", valeur en couleur du texte
// (ou "accent" si hl = valeur a surveiller)
static void setKV(lv_obj_t* l, const char* key, const char* val, bool hl = false){
  const Palette& p = pal();
  char b[112];
  if (hl) snprintf(b, sizeof(b), "#%06lx %s# #%06lx %s#",
                   (unsigned long)p.dim, key, (unsigned long)p.hot, val);
  else    snprintf(b, sizeof(b), "#%06lx %s# %s", (unsigned long)p.dim, key, val);
  lv_label_set_text(l, b);
}

// ---- creation ---------------------------------------------------------------
static lv_obj_t* mkLabel(lv_obj_t* parent, const char* txt, const lv_font_t* font, Role role){
  lv_obj_t* l = lv_label_create(parent);
  lv_label_set_text(l, txt);
  lv_obj_set_style_text_font(l, font, 0);
  if (sLblN < MAX_LBL){ sLbl[sLblN] = l; sRole[sLblN] = role; sLblN++; }
  return l;
}
static lv_obj_t* mkCell(lv_obj_t* parent, lv_coord_t w){
  lv_obj_t* l = lv_label_create(parent);
  lv_obj_set_style_text_font(l, &F8, 0);
  lv_label_set_recolor(l, true);
  lv_obj_set_width(l, w);
  lv_label_set_text(l, "");
  return l;
}
static lv_obj_t* mkTab(lv_obj_t* tabview){
  // onglet sans texte : la navigation passe par le menu plein ecran (themeui.cpp)
  lv_obj_t* t = lv_tabview_add_tab(tabview, " ");
  lv_obj_set_style_pad_all(t, 6, 0);
  lv_obj_set_flex_flow(t, LV_FLEX_FLOW_ROW_WRAP);
  lv_obj_set_style_pad_row(t, 4, 0);
  lv_obj_set_style_pad_column(t, 6, 0);
  return t;
}

// ---- REGLAGES : heure, WiFi, IP, lieu, date (rafraichi chaque seconde) ----------
static void updateSettings(){
  static const char* JOURS[7] = {"dimanche","lundi","mardi","mercredi","jeudi","vendredi","samedi"};
  static const char* MOIS[12] = {"janvier","fevrier","mars","avril","mai","juin","juillet",
                                 "aout","septembre","octobre","novembre","decembre"};
  const Palette& p = pal();
  const unsigned long D = p.dim, AL = p.alert;
  char b[96];

  time_t now = time(nullptr);
  if (now < 1700000000){
    lv_label_set_text(lblClock, "--:--:--");
    lv_label_set_text(lblDate, "synchronisation de l'heure...");
  } else {
    struct tm l; localtime_r(&now, &l);
    strftime(b, sizeof(b), "%H:%M:%S", &l);
    lv_label_set_text(lblClock, b);
    snprintf(b, sizeof(b), "%s %d %s %d", JOURS[l.tm_wday], l.tm_mday, MOIS[l.tm_mon], l.tm_year + 1900);
    lv_label_set_text(lblDate, b);
  }

  bool ok = WiFi.status() == WL_CONNECTED;
  lv_obj_set_style_text_color(lblWifiIcon, C(ok ? p.accent : p.alert), 0);
  if (ok) snprintf(b, sizeof(b), "#%06lx WiFi# connecte  %s  %d dBm", D, WiFi.SSID().c_str(), WiFi.RSSI());
  else    snprintf(b, sizeof(b), "#%06lx WiFi# #%06lx deconnecte#", D, AL);
  lv_label_set_text(lblWifi, b);
  snprintf(b, sizeof(b), "#%06lx IP# %s", D, ok ? WiFi.localIP().toString().c_str() : "--");
  lv_label_set_text(lblIp, b);
  snprintf(b, sizeof(b), "#%06lx Lieu# %s  %.3f%c %.3f%c", D, gCfg.city,
           fabs(gCfg.lat), gCfg.lat >= 0 ? 'N' : 'S',
           fabs(gCfg.lon), gCfg.lon >= 0 ? 'E' : 'O');
  lv_label_set_text(lblLoc, b);
  if (lblSys){
    static String fw = bootInstalledName();     // lu une seule fois (memoire NVS)
    snprintf(b, sizeof(b), "#%06lx Version# ASTRO v" APP_VERSION "\n#%06lx Fichier# %s\n#%06lx RAM libre# %u Ko",
             D, D, fw.length() ? fw.c_str() : "astro", D, ESP.getFreeHeap() / 1024);
    lv_label_set_text(lblSys, b);
  }
}

// ---- theme ------------------------------------------------------------------
static void applyTheme(){
  const Palette& p = pal();
  displaySetBacklight(p.backlight);

  lv_obj_t* scr = lv_scr_act();
  lv_obj_set_style_bg_color(scr, C(p.bg), 0);
  lv_obj_set_style_text_color(scr, C(p.text), 0);

  lv_obj_set_style_bg_color(tv, C(p.bg), 0);
  lv_obj_t* btns = lv_tabview_get_tab_btns(tv);
  lv_obj_set_style_bg_color(btns, C(p.panel), 0);
  lv_obj_set_style_border_color(btns, C(p.line), 0);
  lv_obj_set_style_text_color(btns, C(p.dim), LV_PART_ITEMS);
  lv_obj_set_style_text_color(btns, C(p.accent), LV_PART_ITEMS | LV_STATE_CHECKED);
  lv_obj_set_style_bg_opa(btns, LV_OPA_TRANSP, LV_PART_ITEMS | LV_STATE_CHECKED);
  lv_obj_set_style_border_color(btns, C(p.accent), LV_PART_ITEMS | LV_STATE_CHECKED);
  lv_obj_set_style_bg_color(btns, C(p.line), LV_PART_ITEMS | LV_STATE_PRESSED);
  for (int i = 0; i < TAB_N; i++){
    lv_obj_set_style_bg_color(sTab[i], C(p.bg), 0);
    lv_obj_set_style_text_color(sTab[i], C(p.text), 0);
    lv_obj_set_style_bg_color(sTab[i], C(p.dim), LV_PART_SCROLLBAR);
  }

  for (int i = 0; i < sLblN; i++){
    uint32_t c = sRole[i] == R_ACCENT ? p.accent : sRole[i] == R_DIM ? p.dim : p.text;
    lv_obj_set_style_text_color(sLbl[i], C(c), 0);
  }
  lv_obj_set_style_text_color(lblTemp,  C(themeKindColor(sTheme, IK_EARTH)), 0);
  lv_obj_set_style_text_color(lblCount, C(themeKindColor(sTheme, IK_MOON)), 0);

  // carres de theme : le theme actif est entoure

  for (int i = 0; i < sBtnN; i++){              // boutons de l'onglet engrenage
    lv_obj_set_style_bg_color(sBtns[i], C(p.panel), 0);
    lv_obj_set_style_bg_color(sBtns[i], C(p.line), LV_STATE_PRESSED);
    lv_obj_set_style_border_color(sBtns[i], C(p.dim), 0);
    lv_obj_set_style_text_color(sBtnLbls[i], C(p.accent), 0);
  }
  if (subPane[0]) showSub(sSub);                 // bouton du sous-menu actif en couleur vive

  uiRefreshAll();
}

bool uiIsNight(){ return sTheme == TH_RED; }

// theme choisi dans le menu commun (deja enregistre)
static void astroMenuTheme(uint8_t id){ sTheme = id; applyTheme(); }

// ---- sous-menus de l'onglet engrenage ---------------------------------------------------
static lv_obj_t* mkSBtn(lv_obj_t* parent, lv_coord_t w, lv_coord_t h, const char* txt,
                        lv_event_cb_t cb, void* ud){
  lv_obj_t* b = lv_btn_create(parent);
  lv_obj_set_size(b, w, h);
  lv_obj_set_style_radius(b, 4, 0);
  lv_obj_set_style_shadow_width(b, 0, 0);
  lv_obj_set_style_border_width(b, 1, 0);
  lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, ud);
  lv_obj_t* l = lv_label_create(b);
  lv_obj_set_style_text_font(l, &F8, 0);
  lv_label_set_text(l, txt);
  lv_obj_center(l);
  if (sBtnN < 8){ sBtns[sBtnN] = b; sBtnLbls[sBtnN] = l; sBtnN++; }
  return b;
}
static lv_obj_t* mkPane(lv_obj_t* parent){
  lv_obj_t* o = lv_obj_create(parent);
  lv_obj_remove_style_all(o);
  lv_obj_set_size(o, W_FULL, LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(o, LV_FLEX_FLOW_ROW_WRAP);
  lv_obj_set_flex_align(o, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START);
  lv_obj_set_style_pad_row(o, 4, 0);
  lv_obj_set_style_pad_column(o, 6, 0);
  lv_obj_set_style_pad_top(o, 4, 0);
  return o;
}
static void showSub(int i){
  const Palette& p = pal();
  sSub = i;
  // sous-menu actif encadre : violet / bleu / rouge (theme Couleurs), accent sinon
  const uint32_t SEL[SUB_N] = { themeKindColor(sTheme, IK_ROCKET), themeKindColor(sTheme, IK_EARTH), p.hot };
  for (int k = 0; k < SUB_N; k++){
    bool sel = k == i;
    if (sel) lv_obj_clear_flag(subPane[k], LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(subPane[k], LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_style_bg_color(subBtn[k], C(sel ? p.line : p.panel), 0);
    lv_obj_set_style_border_color(subBtn[k], C(sel ? SEL[k] : p.dim), 0);
    lv_obj_set_style_border_width(subBtn[k], sel ? 2 : 1, 0);
  }
}
static void sub_cb(lv_event_t* e){ showSub((int)(intptr_t)lv_event_get_user_data(e)); }

// dessine l'icone de chaque bouton d'onglet, a la couleur du theme

void uiBuild(const char* locName){
  (void)locName;
  initFonts();
  loadTheme();
  lv_obj_t* scr = lv_scr_act();
  lv_obj_set_style_text_font(scr, &F8, 0);

  // ---- onglets plein ecran (icones tout en haut) ----
  tv = lv_tabview_create(scr, LV_DIR_TOP, TAB_BAR_H);
  lv_obj_set_size(tv, 320, 240);
  lv_obj_set_pos(tv, 0, 0);
  lv_obj_t* btns = lv_tabview_get_tab_btns(tv);
  lv_obj_set_style_border_width(btns, 1, 0);
  lv_obj_set_style_border_side(btns, LV_BORDER_SIDE_BOTTOM, 0);
  lv_obj_set_style_border_width(btns, 2, LV_PART_ITEMS | LV_STATE_CHECKED);
  lv_obj_set_style_border_side(btns, LV_BORDER_SIDE_BOTTOM, LV_PART_ITEMS | LV_STATE_CHECKED);
  // menu a icones sans l'onglet 0 (reglages : double toucher, ou glisser vers la droite)
  static const char* const NAV_NAME[6] = { "METEO", "SOLEIL", "LUNE", "PLANETES", "ESPACE", "OBSERVER" };
  menuAttach("ASTRO v" APP_VERSION, astroMenuTheme, tv, TAB_KIND + 1, NAV_NAME, TAB_N - 1, 1);   // 1 toucher : sections ; 2 : reglages
  // icones couleur kaki (comme le lanceur) : meteo, soleil, lune, planetes, espace, observer
  LV_IMG_DECLARE(menuicon_globe); LV_IMG_DECLARE(menuicon_soleil); LV_IMG_DECLARE(menuicon_lune);
  LV_IMG_DECLARE(menuicon_planetes); LV_IMG_DECLARE(menuicon_iss); LV_IMG_DECLARE(menuicon_astro);
  static const lv_img_dsc_t* const NAV_IMG[6] = { &menuicon_globe, &menuicon_soleil, &menuicon_lune,
                                                  &menuicon_planetes, &menuicon_iss, &menuicon_astro };
  menuSetImages(NAV_IMG);

  // REGLAGES : heure et date, puis deux sous-menus
  sTab[0] = mkTab(tv);
  lv_obj_set_flex_align(sTab[0], LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START);
  lblClock = mkLabel(sTab[0], "--:--:--", &F16, R_ACCENT);
  lv_obj_set_width(lblClock, W_FULL);
  lblDate = mkLabel(sTab[0], "", &F8, R_TEXT);
  lv_obj_set_width(lblDate, W_FULL);
  lv_obj_set_style_pad_bottom(lblDate, 4, 0);
  static const char* SUBN[SUB_N] = { "Affichage", "Reseau", "Systeme" };
  for (int k = 0; k < SUB_N; k++) subBtn[k] = mkSBtn(sTab[0], 98, 26, SUBN[k], sub_cb, (void*)(intptr_t)k);
  for (int k = 0; k < SUB_N; k++) subPane[k] = mkPane(sTab[0]);

  // -- sous-menu 1 : couleurs, redemarrage --
  lv_obj_t* pa = subPane[0];
  lblTheme = mkLabel(pa, "Couleurs et luminosite : reglees dans\nle lanceur (communes a tous les firmwares).", &F8, R_DIM);
  lv_obj_set_width(lblTheme, W_FULL);

  // -- sous-menu 2 : lieu, WiFi, sources --
  lv_obj_t* pb = subPane[1];
  lblLoc = mkCell(pb, W_FULL);
  lblWifiIcon = lv_label_create(pb);
  lv_obj_set_style_text_font(lblWifiIcon, &lv_font_montserrat_12, 0);
  lv_label_set_text(lblWifiIcon, LV_SYMBOL_WIFI);
  lblWifi = mkCell(pb, W_FULL - 20);
  lblIp   = mkCell(pb, W_FULL);
  lv_obj_t* src = mkLabel(pb, "Sources : Open-Meteo (meteo, nuages),\nNOAA SWPC (espace), calculs astro\nlocaux (Soleil, Lune, planetes).",
                          &F8, R_DIM);
  lv_obj_set_width(src, W_FULL);
  lv_obj_set_style_pad_top(src, 6, 0);
  // -- sous-menu 3 : systeme (a l'ecart, pour eviter un appui par erreur) --
  lv_obj_t* pc = subPane[2];
  lblSys = mkCell(pc, W_FULL);
  mkSBtn(pc, W_FULL, 32, "Redemarrer ASTRO", [](lv_event_t*){
    if (bootHasLauncher()) bootLaunchApp();      // repart directement dans l'afficheur
    ESP.restart();
  }, NULL);
  if (bootHasLauncher())                         // retour au lanceur
    mkSBtn(pc, W_FULL, 32, "Changer de firmware", [](lv_event_t*){ bootOpenLauncherMenu(); }, NULL);
  lv_obj_t* note = mkLabel(pc, "Redemarrer relance l'afficheur.\nChanger de firmware ouvre le lanceur.", &F8, R_DIM);
  lv_obj_set_width(note, W_FULL);
  showSub(sSub);

  // METEO
  sTab[1] = mkTab(tv);
  lblTemp = mkLabel(sTab[1], "--", &F16, R_ACCENT);
  lv_obj_set_width(lblTemp, 96);
  lblDesc = mkLabel(sTab[1], "--", &F8, R_TEXT);
  lv_obj_set_width(lblDesc, W_FULL - 96 - 6);
  for (int i = 0; i < 14; i++) wxCell[i] = mkCell(sTab[1], W_HALF);
  lblFcTitle = mkLabel(sTab[1], "Prochaines heures", &F8, R_DIM);
  lv_obj_set_width(lblFcTitle, W_FULL);
  lv_obj_set_style_pad_top(lblFcTitle, 6, 0);
  for (int i = 0; i < FC_N; i++){
    lv_obj_t* col = lv_obj_create(sTab[1]);                  // colonne transparente
    lv_obj_remove_style_all(col);
    lv_obj_set_size(col, FC_W, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(col, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(col, 3, 0);
    lv_obj_clear_flag(col, LV_OBJ_FLAG_SCROLLABLE);
    fcHour[i] = mkCell(col, LV_SIZE_CONTENT);
    fcIcon[i] = lv_img_create(col);
    lv_img_set_src(fcIcon[i], &icon_wx_cloud);
    lv_obj_set_style_img_recolor_opa(fcIcon[i], LV_OPA_COVER, 0);
    fcTemp[i] = mkCell(col, LV_SIZE_CONTENT);
    fcWind[i] = mkCell(col, LV_SIZE_CONTENT);
  }

  // SOLEIL
  sTab[2] = mkTab(tv);
  for (int i = 0; i < 21; i++) sunCell[i] = mkCell(sTab[2], W_HALF);

  // LUNE
  sTab[3] = mkTab(tv);
  lblCount = mkLabel(sTab[3], "", &F16, R_ACCENT);
  lv_obj_set_width(lblCount, W_FULL);
  lblCountDate = mkLabel(sTab[3], "", &F8, R_DIM);
  lv_obj_set_width(lblCountDate, W_FULL);
  lblPhase = mkCell(sTab[3], W_FULL);
  for (int i = 0; i < 10; i++) moonCell[i] = mkCell(sTab[3], W_HALF);

  // PLANETES
  sTab[4] = mkTab(tv);
  lv_obj_set_flex_align(sTab[4], LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START);
  for (int i = 0; i < PLANET_COUNT; i++){
    plIcon[i] = lv_img_create(sTab[4]);                        // oeil ou telescope
    lv_img_set_src(plIcon[i], &icon_eye);
    lv_obj_set_style_img_recolor_opa(plIcon[i], LV_OPA_COVER, 0);
    plName[i] = mkCell(sTab[4], W_FULL - 16 - 6);              // nom (gros)
    lv_obj_set_style_text_font(plName[i], &F16, 0);
    plInfo[i] = mkCell(sTab[4], W_FULL);                       // cap, hauteur, compte a rebours
    lv_obj_set_style_pad_bottom(plInfo[i], 4, 0);
  }
  lblPlanetMsg = mkCell(sTab[4], W_FULL);

  // ESPACE (meteo spatiale NOAA)
  sTab[5] = mkTab(tv);
  for (int i = 0; i < 14; i++) spCell[i] = mkCell(sTab[5], W_HALF);

  // OBSERVATIONS DU SOIR
  sTab[6] = mkTab(tv);
  for (int i = 0; i < OBS_N; i++) obsRow[i] = mkCell(sTab[6], W_FULL);

  applyTheme();
  lv_tabview_set_act(tv, 1, LV_ANIM_OFF);        // au lancement : la meteo
}

void uiSetWifi(bool ok){
  (void)ok;
  updateSettings();
}

// icone du ciel pour un code WMO
static const lv_img_dsc_t* wxIcon(int code, bool day){
  switch (code){
    case 0: case 1:   return day ? &icon_sun : &icon_moon;
    case 2:           return day ? &icon_wx_sun_cloud : &icon_wx_moon_cloud;
    case 3:           return &icon_wx_cloud;
    case 45: case 48: return &icon_wx_fog;
    case 71: case 73: case 75: case 77: case 85: case 86: return &icon_wx_snow;
    case 95: case 96: case 99: return &icon_wx_storm;
    default:          return code >= 51 ? &icon_wx_rain : &icon_wx_cloud;
  }
}

// couleur d'une icone meteo (theme Couleurs) ; couleur du texte sinon
static uint32_t wxColor(int code, bool day){
  if (sTheme != TH_COLOR) return pal().text;
  if (code <= 1)  return day ? 0xFFD60A : 0xD1D1D6;            // soleil / lune
  if (code == 2)  return day ? 0xFFD60A : 0xD1D1D6;
  if (code == 3)  return 0xAEAEB2;                             // nuages
  if (code == 45 || code == 48) return 0x8E8E93;               // brouillard
  if (code >= 95) return 0xBF5AF2;                             // orage
  if ((code >= 71 && code <= 77) || code == 85 || code == 86) return 0xE5F6FF;   // neige
  return 0x0A84FF;                                             // pluie, bruine
}
// couleur d'une temperature : froid bleu -> doux vert -> chaud orange -> rouge
static uint32_t tempColor(float t){
  if (sTheme != TH_COLOR) return pal().accent;
  return t < 5 ? 0x64D2FF : t < 20 ? 0x30D158 : t < 30 ? 0xFF9F0A : 0xFF453A;
}

// 5 prochaines heures : heure, ciel, temperature, vent
static void updateForecast(){
  const Palette& p = pal();
  const WeatherData& w = gWeather;
  int idx = weatherHourIndexNow();
  char b[24];
  for (int k = 0; k < FC_N; k++){
    int i = idx < 0 ? -1 : idx + 1 + k;
    bool ok = i >= 0 && i < w.cloudN;
    if (!ok){
      lv_label_set_text(fcHour[k], "--");
      lv_obj_add_flag(fcIcon[k], LV_OBJ_FLAG_HIDDEN);
      lv_label_set_text(fcTemp[k], "");
      lv_label_set_text(fcWind[k], "");
      continue;
    }
    snprintf(b, sizeof(b), "#%06lx %02dh#", (unsigned long)p.dim, i % 24);
    lv_label_set_text(fcHour[k], b);
    lv_img_set_src(fcIcon[k], wxIcon(w.codeH[i], w.dayH[i]));
    lv_obj_set_style_img_recolor(fcIcon[k], C(wxColor(w.codeH[i], w.dayH[i])), 0);
    lv_obj_clear_flag(fcIcon[k], LV_OBJ_FLAG_HIDDEN);
    snprintf(b, sizeof(b), "#%06lx %.0f" DEG "#", (unsigned long)tempColor(w.tempH[i]), w.tempH[i]);
    lv_label_set_text(fcTemp[k], b);
    snprintf(b, sizeof(b), "%ukm/h", (unsigned)w.windH[i]);
    lv_label_set_text(fcWind[k], b);
  }
}

// ---- METEO ----------------------------------------------------------------------
void uiUpdateWeather(){
  static const char* K[14] = {"Ressenti","Pt rosee","Min/Max","Humidite","Vent","Rafales",
                              "Direction","Pression","Nuages","Visib.","Pluie",
                              "Cumul jour","Proba pluie","Mise a jour"};
  char v[14][24];
  const WeatherData& w = gWeather;
  if (!w.valid){
    lv_label_set_text(lblTemp, "--");
    lv_label_set_text(lblDesc, "Meteo indisponible");
    for (int i = 0; i < 14; i++) snprintf(v[i], 24, "--");
  } else {
    char b[24];
    snprintf(b, sizeof(b), "%.1f" DEG "C", w.tempC);
    lv_label_set_text(lblTemp, b);
    lv_label_set_text(lblDesc, w.descFR);
    snprintf(v[0],  24, "%.1f" DEG, w.feelsC);
    snprintf(v[1],  24, "%.1f" DEG, w.dewC);
    snprintf(v[2],  24, "%.0f / %.0f" DEG, w.tMin, w.tMax);
    snprintf(v[3],  24, "%d%%", w.humidity);
    snprintf(v[4],  24, "%.0f km/h", w.windKmh);
    snprintf(v[5],  24, "%.0f km/h", w.gustKmh);
    snprintf(v[6],  24, "%s %d" DEG, cardinal(w.windDir), w.windDir);
    snprintf(v[7],  24, "%.0f hPa", w.pressure);
    snprintf(v[8],  24, "%d%%", w.cloud);
    snprintf(v[9],  24, "%.1f km", w.visKm);
    snprintf(v[10], 24, "%.1f mm", w.precip);
    snprintf(v[11], 24, "%.1f mm", w.precipSum);
    snprintf(v[12], 24, "%d%%", w.precipProb);
    snprintf(v[13], 24, "%lu min", (unsigned long)((millis() - w.lastUpdate) / 60000UL));
  }
  bool hl[14] = {false};
  if (w.valid){ hl[5] = w.gustKmh >= 60; hl[12] = w.precipProb >= 60; }
  for (int i = 0; i < 14; i++) setKV(wxCell[i], K[i], v[i], hl[i]);
  updateForecast();
}

// ---- SOLEIL -----------------------------------------------------------------------
void uiUpdateSun(){
  static const char* K[21] = {"Lever","Coucher","Midi sol.","Duree jour","Hauteur","Azimut",
                              "Haut. max","Declin.","Aube civ.","Crep. civ.","Aube naut.",
                              "Crep. naut.","Aube astro","Crep. astro","UV","UV max",
                              "Global","Direct","Diffus","Soleil jour","Energie"};
  char v[21][24];
  const SunData& s = gSun;
  const WeatherData& w = gWeather;
  fmtHour(s.riseLocal, v[0], 24);
  fmtHour(s.setLocal,  v[1], 24);
  fmtHour(s.noonLocal, v[2], 24);
  fmtDur(s.dayLenH,    v[3], 24);
  snprintf(v[4], 24, "%+.1f" DEG, s.alt);
  snprintf(v[5], 24, "%.0f" DEG " %s", s.az, cardinal(s.az));
  snprintf(v[6], 24, "%.1f" DEG, s.maxAlt);
  snprintf(v[7], 24, "%+.1f" DEG, s.dec);
  fmtHour(s.civDawn, v[8],  24);  fmtHour(s.civDusk, v[9],  24);
  fmtHour(s.nauDawn, v[10], 24);  fmtHour(s.nauDusk, v[11], 24);
  fmtHour(s.astDawn, v[12], 24);  fmtHour(s.astDusk, v[13], 24);
  if (w.valid){
    snprintf(v[14], 24, "%.1f", w.uv);
    snprintf(v[15], 24, "%.1f", w.uvMax);
    snprintf(v[16], 24, "%.0f W/m2", w.swRad);
    snprintf(v[17], 24, "%.0f W/m2", w.dirRad);
    snprintf(v[18], 24, "%.0f W/m2", w.difRad);
    fmtDur(w.sunshineH, v[19], 24);
    snprintf(v[20], 24, "%.1f MJ/m2", w.radSumMJ);
  } else {
    for (int i = 14; i < 21; i++) snprintf(v[i], 24, "--");
  }
  bool hl[21] = {false};
  hl[14] = w.valid && w.uv >= 3;            // UV modere ou plus
  hl[15] = w.valid && w.uvMax >= 3;
  for (int i = 0; i < 21; i++) setKV(sunCell[i], K[i], v[i], hl[i]);
}

// ---- LUNE ---------------------------------------------------------------------------
void uiUpdateMoon(){
  static const char* K[10] = {"Illumin.","Age","Dist.","Hauteur","Azimut",
                              "Lever","Coucher","Nouv. lune","1er quart.","Dern. quart."};
  char v[10][24];
  const MoonData& m = gMoon;
  setKV(lblPhase, "Phase", m.phaseFR ? m.phaseFR : "--", true);
  snprintf(v[0], 24, "%.0f%%", m.illumination * 100.0);
  snprintf(v[1], 24, "%.1f j", m.ageDays);
  long km = (long)m.distanceKm;
  if (km > 0) snprintf(v[2], 24, "%ld %03ld km", km / 1000, km % 1000);
  else        snprintf(v[2], 24, "--");
  snprintf(v[3], 24, "%+.1f" DEG, m.alt);
  snprintf(v[4], 24, "%.0f" DEG " %s", m.az, cardinal(m.az));
  fmtHour(m.riseLocal, v[5], 24);
  fmtHour(m.setLocal,  v[6], 24);
  fmtTT(m.nextNew,    v[7], 24);
  fmtTT(m.nextFirstQ, v[8], 24);
  fmtTT(m.nextLastQ,  v[9], 24);
  bool hl[10] = {false};
  for (int i = 0; i < 10; i++) setKV(moonCell[i], K[i], v[i], hl[i]);

  char d[24], b[48];
  fmtTT(m.nextFull, d, sizeof(d));
  snprintf(b, sizeof(b), "avant la pleine lune du %s", d);
  lv_label_set_text(lblCountDate, b);
}

void uiTick1s(){
  uint16_t act = lv_tabview_get_tab_act(tv);
  if (act == 0) updateSettings();            // horloge, WiFi... : seulement si l'onglet est affiche
  if (gMoon.nextFull == 0){ lv_label_set_text(lblCount, "calcul..."); return; }
  long diff = (long)(gMoon.nextFull - time(nullptr));
  char b[48];
  if (diff <= 0) snprintf(b, sizeof(b), "PLEINE LUNE !");
  else snprintf(b, sizeof(b), "J-%ld %02ld:%02ld:%02ld",
                diff / 86400, (diff % 86400) / 3600, (diff % 3600) / 60, diff % 60);
  lv_label_set_text(lblCount, b);
  if (act == 4) uiUpdatePlanets();  // comptes a rebours des planetes (onglet affiche seulement)
}

// ---- PLANETES -----------------------------------------------------------------------
// Uranus et Neptune ne se voient pas a l'oeil nu
static bool nakedEye(int i){ return i != P_URANUS && i != P_NEPTUNE; }

static void fmtCount(long s, char* out, size_t n){
  if (s < 0) s = 0;
  long h = s / 3600, m = (s % 3600) / 60, sec = s % 60;
  if (h > 0) snprintf(out, n, "%ldh%02ldm%02lds", h, m, sec);
  else       snprintf(out, n, "%ldm%02lds", m, sec);
}

// Seulement les planetes visibles A CET INSTANT (ciel sombre, > 3 deg),
// triees de la plus haute a la plus basse. Icone oeil (oeil nu) ou telescope
// (Uranus, Neptune). Appele chaque seconde.
void uiUpdatePlanets(){
  const Palette& p = pal();
  const unsigned long D = p.dim, A = p.accent, T = p.text;

  int order[PLANET_COUNT], nv = 0;
  for (int i = 0; i < PLANET_COUNT; i++)
    if (gPlanets[i].name && gPlanets[i].visibleNight) order[nv++] = i;
  for (int a = 1; a < nv; a++)                      // tri par hauteur decroissante
    for (int k = a; k > 0 && gPlanets[order[k]].alt > gPlanets[order[k-1]].alt; k--){
      int t = order[k]; order[k] = order[k-1]; order[k-1] = t;
    }

  time_t now = time(nullptr);
  char b[128], cd[20];
  for (int k = 0; k < nv; k++){
    int pi = order[k];
    const SkyBody& s = gPlanets[pi];
    bool eye = nakedEye(pi);
    lv_img_set_src(plIcon[k], eye ? &icon_eye : &icon_telescope);
    static const uint32_t PC[PLANET_COUNT] = { 0xB0B0B0, 0xF5E6A8, 0xFF5A3C, 0xE3B27A, 0xF2D16B, 0x7FDBE8, 0x4A7DFF };
    unsigned long pcol = sTheme == TH_COLOR ? PC[pi] : (eye ? A : T);
    lv_obj_set_style_img_recolor(plIcon[k], C(pcol), 0);
    snprintf(b, sizeof(b), "#%06lx %s#", pcol, s.name);
    lv_label_set_text(plName[k], b);

    // la visibilite s'arrete au coucher de la planete... ou a l'aube si elle arrive avant
    time_t endT = s.nextSetT;
    const char* what = "coucher";
    if (gSun.nextDawnT != 0 && (endT == 0 || gSun.nextDawnT < endT)){
      endT = gSun.nextDawnT; what = "aube";
    }
    if (endT != 0) fmtCount((long)(endT - now), cd, sizeof(cd));
    else snprintf(cd, sizeof(cd), "--");
    snprintf(b, sizeof(b), "#%06lx cap# %.0f" DEG " %s  #%06lx haut# %.0f" DEG "  #%06lx %s# %s",
             D, s.az, cardinal(s.az), D, s.alt, D, what, cd);
    lv_label_set_text(plInfo[k], b);

    lv_obj_clear_flag(plIcon[k], LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(plName[k], LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(plInfo[k], LV_OBJ_FLAG_HIDDEN);
  }
  for (int k = nv; k < PLANET_COUNT; k++){
    lv_obj_add_flag(plIcon[k], LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(plName[k], LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(plInfo[k], LV_OBJ_FLAG_HIDDEN);
  }

  if (nv > 0){ lv_obj_add_flag(lblPlanetMsg, LV_OBJ_FLAG_HIDDEN); return; }

  // aucune : on dit pourquoi, et lesquelles viendront cette nuit
  int len = snprintf(b, sizeof(b), "#%06lx %s#", D,
                     gSun.alt > -6.0 ? "Il fait jour : aucune planete visible."
                                     : "Aucune planete visible pour le moment.");
  bool first = true;
  if (gNight.valid){
    for (int i = 0; i < PLANET_COUNT && len < (int)sizeof(b) - 30; i++){
      const PlanetNight& pn = gNight.planet[i];
      if (!pn.observable || !gPlanets[i].name) continue;
      char h1[8]; fmtHour(pn.fromL, h1, sizeof(h1));
      len += snprintf(b + len, sizeof(b) - len, "%s%s des %s",
                      first ? "\nCette nuit : " : ", ", gPlanets[i].name, h1);
      first = false;
    }
  }
  lv_label_set_text(lblPlanetMsg, b);
  lv_obj_clear_flag(lblPlanetMsg, LV_OBJ_FLAG_HIDDEN);
}

// ---- ESPACE -------------------------------------------------------------------------
void uiUpdateSpace(){
  static const char* K[14] = {"Eruption","Radiat.","Geomagn.","Kp","Vent sol.","Bz",
                              "Bt","Flux 10.7","Proba R1+","Proba R3+","Proba S1+",
                              "G prevu","Aurore","Mise a jour"};
  char v[14][28];
  bool hl[14] = {false};
  const SpaceData& s = gSpace;
  if (!s.valid){
    for (int i = 0; i < 14; i++) snprintf(v[i], 28, "--");
  } else {
    if (s.R >= 0) snprintf(v[0], 28, "R%d %s", s.R, noaaScaleFR(s.R)); else snprintf(v[0], 28, "--");
    if (s.S >= 0) snprintf(v[1], 28, "S%d %s", s.S, noaaScaleFR(s.S)); else snprintf(v[1], 28, "--");
    if (s.G >= 0) snprintf(v[2], 28, "G%d %s", s.G, noaaScaleFR(s.G)); else snprintf(v[2], 28, "--");
    hl[0] = s.R >= 1; hl[1] = s.S >= 1; hl[2] = s.G >= 1;
    if (s.kp >= 0) snprintf(v[3], 28, "%.1f (%s UTC)", s.kp, s.kpTime); else snprintf(v[3], 28, "--");
    hl[3] = s.kp >= 5;
    if (s.windSpeed >= 0) snprintf(v[4], 28, "%d km/s", s.windSpeed); else snprintf(v[4], 28, "--");
    hl[4] = s.windSpeed >= 600;
    if (s.bz > -999) snprintf(v[5], 28, "%+d nT", s.bz); else snprintf(v[5], 28, "--");
    hl[5] = s.bz > -999 && s.bz <= -10;
    if (s.bt > -999) snprintf(v[6], 28, "%d nT", s.bt); else snprintf(v[6], 28, "--");
    if (s.flux >= 0) snprintf(v[7], 28, "%d sfu", s.flux); else snprintf(v[7], 28, "--");
    if (s.probR1 >= 0) snprintf(v[8],  28, "%d%%", s.probR1); else snprintf(v[8],  28, "--");
    if (s.probR3 >= 0) snprintf(v[9],  28, "%d%%", s.probR3); else snprintf(v[9],  28, "--");
    if (s.probS1 >= 0) snprintf(v[10], 28, "%d%%", s.probS1); else snprintf(v[10], 28, "--");
    if (s.gNext  >= 0) snprintf(v[11], 28, "G%d", s.gNext);   else snprintf(v[11], 28, "--");
    hl[11] = s.gNext >= 1;
    // aurores a ~47.5 N (lat. geomagnetique ~50) : il faut un Kp tres eleve
    const char* aur = s.kp >= 8 ? "possibles" : s.kp >= 7 ? "horizon N" :
                      s.kp >= 6 ? "peu prob." : "improbables";
    snprintf(v[12], 28, "%s", aur);  hl[12] = s.kp >= 7;
    snprintf(v[13], 28, "%lu min", (unsigned long)((millis() - s.lastUpdate) / 60000UL));
  }
  for (int i = 0; i < 14; i++) setKV(spCell[i], K[i], v[i], hl[i]);
}

// ---- OBSERVATIONS DU SOIR -------------------------------------------------------------
void uiUpdateObs(){
  const Palette& p = pal();
  const unsigned long D = p.dim, A = p.accent, T = p.text, H = p.hot, OK = p.ok;
  char b[140], a1[8], a2[8], du[12];
  int r = 0;
  auto row = [&](const char* txt){
    if (r >= OBS_N) return;
    lv_label_set_text(obsRow[r], txt);
    lv_obj_clear_flag(obsRow[r], LV_OBJ_FLAG_HIDDEN);
    r++;
  };

  const NightData& n = gNight;
  if (!n.valid){
    snprintf(b, sizeof(b), "#%06lx Calcul de la nuit en cours...#", D);
    row(b);
  } else {
    // nuit noire
    fmtHour(n.darkStartL, a1, sizeof(a1)); fmtHour(n.darkEndL, a2, sizeof(a2));
    fmtDur(n.darkHours, du, sizeof(du));
    snprintf(b, sizeof(b), "#%06lx %s# %s - %s  (%s)", D,
             n.astroNight ? "Nuit noire" : "Nuit nautique", a1, a2, du);
    row(b);

    // gene lunaire
    double il = gMoon.illumination * 100.0;
    const char* gene = il < 25 ? "discrete" : il < 60 ? "moyenne" : "genante";
    snprintf(b, sizeof(b), "#%06lx Lune# %.0f%%  #%06lx gene %s#", D, il, il >= 60 ? H : T, gene);
    row(b);
    if (n.moonFreeHours > 0.1){
      fmtHour(n.moonFreeStartL, a1, sizeof(a1)); fmtHour(n.moonFreeEndL, a2, sizeof(a2));
      fmtDur(n.moonFreeHours, du, sizeof(du));
      snprintf(b, sizeof(b), "#%06lx Sans Lune# %s - %s  (%s)", D, a1, a2, du);
    } else {
      snprintf(b, sizeof(b), "#%06lx Sans Lune# aucune fenetre cette nuit", D);
    }
    row(b);

    // nuages pendant la nuit noire
    int cl = weatherCloudAvg(n.darkStartRel, n.darkEndRel);
    if (cl < 0) snprintf(b, sizeof(b), "#%06lx Nuages cette nuit# --", D);
    else {
      const char* v = cl < 25 ? "excellente" : cl < 50 ? "correcte" : cl < 75 ? "mediocre" : "ciel bouche";
      snprintf(b, sizeof(b), "#%06lx Nuages cette nuit# %d%%  #%06lx %s#", D, cl, cl < 50 ? OK : D, v);
    }
    row(b);

  }

  // etoiles filantes
  snprintf(b, sizeof(b), "#%06lx Etoiles filantes#", A);
  row(b);
  time_t now = time(nullptr);
  if (now > 1700000000){
    ShowerInfo act[4];
    int na = observeActive(now, act, 4);
    for (int k = 0; k < na; k++){
      char pk[24];
      if (act[k].daysToPeak > 0)       snprintf(pk, sizeof(pk), "pic J-%ld", act[k].daysToPeak);
      else if (act[k].daysToPeak == 0) snprintf(pk, sizeof(pk), "PIC CE SOIR");
      else                             snprintf(pk, sizeof(pk), "pic passe");
      double mi = observeMoonIllumAt(act[k].peak, gMoon.nextNew);
      bool hot = act[k].daysToPeak >= 0 && act[k].daysToPeak <= 2;
      if (mi >= 0)
        snprintf(b, sizeof(b), "#%06lx %s# ZHR %u %s #%06lx Lune %.0f%%#",
                 hot ? H : T, act[k].s->name, act[k].s->zhr, pk, D, mi * 100.0);
      else
        snprintf(b, sizeof(b), "#%06lx %s# ZHR %u %s", hot ? H : T, act[k].s->name, act[k].s->zhr, pk);
      row(b);
    }
    if (na == 0){ snprintf(b, sizeof(b), "#%06lx aucun essaim actif#", D); row(b); }
    ShowerInfo nx;
    if (observeNext(now, nx)){
      char pd[12]; struct tm pt; localtime_r(&nx.peak, &pt);
      strftime(pd, sizeof(pd), "%d/%m", &pt);
      snprintf(b, sizeof(b), "#%06lx Proch.# %s J-%ld pic %s ZHR %u",
               D, nx.s->name, nx.daysToStart, pd, nx.s->zhr);
      row(b);
    }
  }
  for (int i = r; i < OBS_N; i++) lv_obj_add_flag(obsRow[i], LV_OBJ_FLAG_HIDDEN);
}

void uiRefreshAll(){
  updateSettings();
  uiUpdateWeather();
  uiUpdateSun();
  uiUpdateMoon();
  uiUpdatePlanets();
  uiUpdateSpace();
  uiUpdateObs();
  uiTick1s();
}
