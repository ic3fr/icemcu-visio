// ============================================================================
//  lui.cpp  —  Interface LVGL du lanceur, en PAYSAGE (320 x 240)
//  Memes themes que l'afficheur. L'image de demarrage reste en paysage :
//  (displaySetPortrait() reste disponible si un capteur d'orientation est ajoute.)
//
//  Accueil : pages de 6 icones (3 par ligne, 2 lignes) a faire glisser ;
//  la derniere page contient les reglages. Une icone d'application installe le
//  firmware si besoin puis le lance ; l'engrenage ouvre les parametres
//  (WiFi, lieu, versions, liste complete des firmwares de la carte SD).
// ============================================================================
#include "lui.h"
#include "theme.h"
#include "display.h"
#include "appconfig.h"
#include "bootsel.h"
#include "sdfw.h"
#include "state.h"
#include "config.h"
#include "version.h"
#include "apps.h"
#include "btspk.h"
#include "themeui.h"
#include <lvgl.h>
#include <Preferences.h>
#include <time.h>
#include <WiFi.h>

extern "C" {
extern const lv_img_dsc_t appicon_astro, appicon_radio, appicon_avion,
                          appicon_sphere, appicon_horloge, appicon_spectre, appicon_visage, appicon_reseau, appicon_spectreplus, appicon_anspectre, appicon_ais, appicon_satellites, appicon_lanscan, appicon_facette, appicon_vsisa, appicon_param;
extern const lv_img_dsc_t appicon_astro_lum, appicon_radio_lum, appicon_avion_lum,
                          appicon_sphere_lum, appicon_horloge_lum, appicon_spectre_lum, appicon_visage_lum, appicon_reseau_lum, appicon_spectreplus_lum, appicon_anspectre_lum, appicon_ais_lum, appicon_satellites_lum, appicon_lanscan_lum, appicon_facette_lum, appicon_vsisa_lum, appicon_param_lum;
}

static const lv_coord_t SW = 320, SH = 240;     // ecran paysage
static const lv_coord_t W_FULL = SW - 12;       // 308 px = 38 caracteres unscii 8

static uint8_t sTheme = TH_GREEN;
static const Palette& pal(){ return PALS[sTheme]; }
static inline lv_color_t C(uint32_t h){ return lv_color_hex(h); }
static lv_font_t F8, F16;

static lv_obj_t *scrCount, *scrHome, *scrMenu, *scrInst;
// accueil (icones)
static lv_obj_t *homeImg[APP_N], *homeLbl[APP_N], *homeToast, *homeLblParam;
static bool sNames = false;                     // noms des applis sous les icones (reglage, NON par defaut)
// barre du haut de l'accueil (sans les noms) : heure, WiFi, Bluetooth
static lv_obj_t *homeBar = nullptr, *barTime, *barWifi, *barIp, *barBt, *homePager;
static lv_obj_t *btnNames, *lblNames;
static lv_timer_t* toastTimer = nullptr;
// compte a rebours
static lv_obj_t *lblCdName, *lblCdSecs;
static volatile bool sTouched = false;
// menu
static lv_obj_t *lblLoc, *lblBt;
static lv_obj_t *lblSd, *listBox, *lblMsg;
static const int MAX_FILES = 16;
static String sFileNames[MAX_FILES];
static lv_obj_t* sMsgBox = nullptr;
static String sPendingName;
// installation
static lv_obj_t *lblInstName, *instBar, *lblPct, *lblInstMsg;

// ---- helpers --------------------------------------------------------------------
static void styleScreen(lv_obj_t* s){
  const Palette& p = pal();
  lv_obj_set_style_bg_color(s, C(p.bg), 0);
  lv_obj_set_style_bg_opa(s, LV_OPA_COVER, 0);
  lv_obj_set_style_text_color(s, C(p.text), 0);
  lv_obj_set_style_text_font(s, &F8, 0);
}

static lv_obj_t* mkLbl(lv_obj_t* parent, const lv_font_t* font, uint32_t color, const char* txt,
                       lv_coord_t w = W_FULL){
  lv_obj_t* l = lv_label_create(parent);
  lv_obj_set_style_text_font(l, font, 0);
  lv_obj_set_style_text_color(l, C(color), 0);
  lv_label_set_recolor(l, true);
  lv_label_set_text(l, txt);
  if (w > 0) lv_obj_set_width(l, w);
  return l;
}

static void styleBtn(lv_obj_t* b, bool strong){
  const Palette& p = pal();
  lv_obj_set_style_radius(b, 6, 0);
  lv_obj_set_style_shadow_width(b, 0, 0);
  lv_obj_set_style_border_width(b, strong ? 2 : 1, 0);
  lv_obj_set_style_border_color(b, C(strong ? p.accent : p.dim), 0);
  lv_obj_set_style_bg_color(b, C(strong ? p.line : p.panel), 0);
  lv_obj_set_style_bg_color(b, C(p.dim), LV_STATE_PRESSED);
}

static lv_obj_t* mkBtn(lv_obj_t* parent, lv_coord_t w, lv_coord_t h, lv_event_cb_t cb, void* ud,
                       lv_obj_t** lblOut, const char* txt, bool strong = false){
  lv_obj_t* b = lv_btn_create(parent);
  lv_obj_set_size(b, w, h);
  styleBtn(b, strong);
  if (cb) lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, ud);
  lv_obj_t* l = lv_label_create(b);
  lv_obj_set_style_text_font(l, strong ? &F16 : &F8, 0);
  lv_obj_set_style_text_color(l, C(pal().accent), 0);
  lv_label_set_text(l, txt);
  lv_obj_center(l);
  if (lblOut) *lblOut = l;
  return b;
}

static lv_obj_t* mkColumn(lv_obj_t* scr){
  lv_obj_t* c = lv_obj_create(scr);
  lv_obj_remove_style_all(c);
  lv_obj_set_size(c, SW, SH);
  lv_obj_set_style_pad_all(c, 6, 0);
  lv_obj_set_style_pad_row(c, 6, 0);
  lv_obj_set_flex_flow(c, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_bg_color(c, C(pal().dim), LV_PART_SCROLLBAR);
  return c;
}

static lv_obj_t* mkRule(lv_obj_t* parent){       // filet de separation
  lv_obj_t* r = lv_obj_create(parent);
  lv_obj_remove_style_all(r);
  lv_obj_set_size(r, W_FULL, 1);
  lv_obj_set_style_bg_color(r, C(pal().line), 0);
  lv_obj_set_style_bg_opa(r, LV_OPA_COVER, 0);
  return r;
}

// ---- evenements --------------------------------------------------------------------
static void cdTouch_cb(lv_event_t*){ sTouched = true; }
static lv_obj_t* brBtn[5];
static void names_cb(lv_event_t*){              // noms des applis : afficher / masquer
  sNames = !sNames;
  Preferences pr; pr.begin("ui", false); pr.putBool("names", sNames); pr.end();
  lv_label_set_text(lblNames, sNames ? "Noms des applis : OUI" : "Noms des applis : NON");
  luiRefreshHome();
}
static void bright_cb(lv_event_t* e){          // luminosite : effet immediat et enregistree
  int v = (int)(intptr_t)lv_event_get_user_data(e);
  Serial.printf("[lanceur] luminosite %d %%\n", v);
  displaySetBrightness(v);
  brightSave(v);
  for (int i = 0; i < 5; i++){
    bool sel = brBtn[i] == lv_event_get_target(e);
    styleBtn(brBtn[i], sel);
  }
}
static void theme_cb(lv_event_t* e){          // couleurs : communes a tous les firmwares
  uint8_t id = (uint8_t)(intptr_t)lv_event_get_user_data(e);
  Serial.printf("[lanceur] couleur %d\n", id);
  if (id >= THEME_N || id == sTheme) return;
  themeSave(id);
  Preferences pr; pr.begin("boot", false); pr.putBool("params", true); pr.end();   // revenir ici
  bootOpenLauncherMenu();                      // redemarre le lanceur avec les nouvelles couleurs
}
static void refresh_cb(lv_event_t*){ actPost(ACT_REFRESH); }
static void app_cb(lv_event_t* e){
  int i = (int)(intptr_t)lv_event_get_user_data(e);
  if (i >= 0 && i < APP_N) actPost(ACT_APP, APPS[i].key);
}
static void params_cb(lv_event_t*){ luiShowMenu(); }
static void back_cb(lv_event_t*){ luiShowHome(); }
static void toastHide_cb(lv_timer_t*){ lv_obj_add_flag(homeToast, LV_OBJ_FLAG_HIDDEN); toastTimer = nullptr; }

static void confirm_cb(lv_event_t* e){
  lv_obj_t* mb = lv_event_get_current_target(e);
  const char* txt = lv_msgbox_get_active_btn_text(mb);
  if (txt && strcmp(txt, "Installer") == 0) actPost(ACT_INSTALL_ONLY, sPendingName);
  lv_msgbox_close(mb);
  sMsgBox = nullptr;
}

static void file_cb(lv_event_t* e){
  int i = (int)(intptr_t)lv_event_get_user_data(e);
  if (i < 0 || i >= MAX_FILES || sMsgBox) return;
  sPendingName = sFileNames[i];
  static const char* btns[] = {"Installer", "Annuler", ""};
  String txt = "Installer\n" + sPendingName + " ?\n\n(environ 20 s, sans le lancer)";
  sMsgBox = lv_msgbox_create(NULL, "Firmware", txt.c_str(), btns, false);
  const Palette& p = pal();
  lv_obj_set_style_bg_color(sMsgBox, C(p.panel), 0);
  lv_obj_set_style_border_color(sMsgBox, C(p.accent), 0);
  lv_obj_set_style_border_width(sMsgBox, 2, 0);
  lv_obj_set_style_text_color(sMsgBox, C(p.text), 0);
  lv_obj_set_style_text_font(sMsgBox, &F8, 0);
  lv_obj_t* bm = lv_msgbox_get_btns(sMsgBox);
  lv_obj_set_style_bg_color(bm, C(p.line), LV_PART_ITEMS);
  lv_obj_set_style_text_color(bm, C(p.accent), LV_PART_ITEMS);
  lv_obj_set_style_text_font(bm, &F8, LV_PART_ITEMS);
  lv_obj_set_width(sMsgBox, 216);
  lv_obj_center(sMsgBox);
  lv_obj_add_event_cb(sMsgBox, confirm_cb, LV_EVENT_VALUE_CHANGED, NULL);
}

// ---- construction --------------------------------------------------------------------
void luiInit(){
  F8  = lv_font_unscii_8;   F8.fallback  = &lv_font_montserrat_12;
  F16 = lv_font_unscii_16;  F16.fallback = &lv_font_montserrat_16;
  sTheme = themeLoad();
  displaySetBacklight(pal().backlight);
  const Palette& p = pal();

  // ---- compte a rebours (sans image de demarrage) ----
  scrCount = lv_obj_create(NULL);
  styleScreen(scrCount);
  lv_obj_add_event_cb(scrCount, cdTouch_cb, LV_EVENT_PRESSED, NULL);
  lv_obj_t* cc = mkColumn(scrCount);
  lv_obj_set_flex_align(cc, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_row(cc, 14, 0);
  lv_obj_clear_flag(cc, LV_OBJ_FLAG_CLICKABLE);
  mkLbl(cc, &F8, p.dim, "LANCEUR", 0);
  lblCdName = mkLbl(cc, &F16, p.accent, "", 0);
  lblCdSecs = mkLbl(cc, &F8, p.text, "", 0);
  mkLbl(cc, &F8, p.dim, "touchez pour le menu", 0);

  // ---- accueil : pages de 6 icones (3 x 2) qu'on fait glisser ; reglages en derniere page ----
  scrHome = lv_obj_create(NULL);
  styleScreen(scrHome);
  lv_obj_clear_flag(scrHome, LV_OBJ_FLAG_SCROLLABLE);
  static const lv_img_dsc_t* const ICON[APP_N + 1] = { &appicon_astro, &appicon_radio, &appicon_avion,
      &appicon_sphere, &appicon_horloge, &appicon_spectre, &appicon_visage, &appicon_reseau, &appicon_spectreplus, &appicon_anspectre, &appicon_ais, &appicon_satellites, &appicon_lanscan, &appicon_facette, &appicon_vsisa, &appicon_param };
  static const lv_img_dsc_t* const ICON_LUM[APP_N + 1] = { &appicon_astro_lum, &appicon_radio_lum,
      &appicon_avion_lum, &appicon_sphere_lum, &appicon_horloge_lum, &appicon_spectre_lum, &appicon_visage_lum, &appicon_reseau_lum, &appicon_spectreplus_lum, &appicon_anspectre_lum, &appicon_ais_lum, &appicon_satellites_lum, &appicon_lanscan_lum, &appicon_facette_lum, &appicon_vsisa_lum, &appicon_param_lum };
  const int NITEM = APP_N + 1, NPAGE = (NITEM + 5) / 6;
  lv_obj_t* pager = homePager = lv_obj_create(scrHome);  // conteneur qui defile par pages entieres
  lv_obj_remove_style_all(pager);
  lv_obj_set_size(pager, SW, SH - 10);
  lv_obj_set_flex_flow(pager, LV_FLEX_FLOW_ROW);
  lv_obj_set_scroll_dir(pager, LV_DIR_HOR);
  lv_obj_set_scroll_snap_x(pager, LV_SCROLL_SNAP_START);
  lv_obj_add_flag(pager, LV_OBJ_FLAG_SCROLL_ONE);
  lv_obj_set_scrollbar_mode(pager, LV_SCROLLBAR_MODE_OFF);
  lv_obj_t* page[4];
  for (int k = 0; k < NPAGE; k++){
    page[k] = lv_obj_create(pager);
    lv_obj_remove_style_all(page[k]);
    lv_obj_set_size(page[k], SW, SH - 10);
    lv_obj_clear_flag(page[k], LV_OBJ_FLAG_SCROLLABLE);
  }
  // points de page (en bas)
  static lv_obj_t* dot[4];
  for (int k = 0; k < NPAGE; k++){
    dot[k] = lv_obj_create(scrHome);
    lv_obj_remove_style_all(dot[k]);
    lv_obj_set_size(dot[k], 6, 6);
    lv_obj_set_style_radius(dot[k], 3, 0);
    lv_obj_set_style_bg_opa(dot[k], LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(dot[k], C(k ? p.dim : p.accent), 0);
    lv_obj_set_pos(dot[k], SW / 2 - NPAGE * 7 + k * 14 + 4, SH - 8);
  }
  lv_obj_add_event_cb(pager, [](lv_event_t* e){
    lv_obj_t* pg = lv_event_get_target(e);
    int cur = (lv_obj_get_scroll_x(pg) + 160) / 320;
    for (int k = 0; k < 4 && dot[k]; k++) lv_obj_set_style_bg_color(dot[k], C(k == cur ? pal().accent : pal().dim), 0);
  }, LV_EVENT_SCROLL_END, NULL);
  // themes monochromes (vert, ambre, rouge, bleu) : icones "phosphore" teintees
  // de la couleur du theme ; kaki et Couleurs : icones d'origine
  bool mono = sTheme != TH_KHAKI && sTheme != TH_COLOR;
  for (int i = 0; i < NITEM; i++){
    lv_obj_t* pgp = page[i / 6];
    int c = i % 6;
    int cx = (c % 3) * 106 + 1, cy = 4 + (c / 3) * 112;   // cellules 106 x 112
    if (mono){
      lv_obj_t* sq = lv_obj_create(pgp);                  // fond noir de l'icone
      lv_obj_remove_style_all(sq);
      lv_obj_set_size(sq, 78, 78);
      lv_obj_set_pos(sq, cx + 14, cy + 1);
      lv_obj_set_style_radius(sq, 12, 0);
      lv_obj_set_style_bg_color(sq, lv_color_black(), 0);
      lv_obj_set_style_bg_opa(sq, LV_OPA_COVER, 0);
    }
    lv_obj_t* im = lv_img_create(pgp);
    lv_img_set_src(im, mono ? ICON_LUM[i] : ICON[i]);
    if (mono){
      lv_obj_set_style_img_recolor(im, C(p.text), 0);
      lv_obj_set_style_img_recolor_opa(im, LV_OPA_COVER, 0);
    }
    lv_obj_set_pos(im, cx + 13, cy);
    lv_obj_add_flag(im, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(im, LV_OBJ_FLAG_EVENT_BUBBLE);        // le glissement remonte au defilement
    lv_obj_set_style_img_opa(im, LV_OPA_60, LV_STATE_PRESSED);
    lv_obj_set_style_transform_zoom(im, 236, LV_STATE_PRESSED);
    if (i < APP_N) lv_obj_add_event_cb(im, app_cb, LV_EVENT_CLICKED, (void*)(intptr_t)i);
    else           lv_obj_add_event_cb(im, params_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t* lb = mkLbl(pgp, &F8, p.text, i < APP_N ? APPS[i].title : "REGLAGES", 106);
    lv_obj_set_style_text_align(lb, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_pos(lb, cx, cy + 86);
    if (i < APP_N){ homeImg[i] = im; homeLbl[i] = lb; } else homeLblParam = lb;
  }
  homeToast = mkLbl(scrHome, &F8, p.text, "", 220);
  lv_obj_set_style_bg_color(homeToast, C(p.panel), 0);
  lv_obj_set_style_bg_opa(homeToast, LV_OPA_COVER, 0);
  lv_obj_set_style_border_color(homeToast, C(p.accent), 0);
  lv_obj_set_style_border_width(homeToast, 2, 0);
  lv_obj_set_style_radius(homeToast, 6, 0);
  lv_obj_set_style_pad_all(homeToast, 10, 0);
  lv_obj_set_style_text_align(homeToast, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_align(homeToast, LV_ALIGN_CENTER, 0, 0);
  lv_obj_add_flag(homeToast, LV_OBJ_FLAG_HIDDEN);

  // barre du haut (affichee quand les noms des applis sont masques)
  homeBar = lv_obj_create(scrHome);
  lv_obj_remove_style_all(homeBar);
  lv_obj_set_size(homeBar, SW, 18);
  lv_obj_set_style_bg_color(homeBar, C(p.panel), 0);
  lv_obj_set_style_bg_opa(homeBar, LV_OPA_COVER, 0);
  lv_obj_set_style_border_side(homeBar, LV_BORDER_SIDE_BOTTOM, 0);
  lv_obj_set_style_border_width(homeBar, 1, 0);
  lv_obj_set_style_border_color(homeBar, C(p.line), 0);
  lv_obj_clear_flag(homeBar, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
  barTime = lv_label_create(homeBar);
  lv_obj_set_style_text_font(barTime, &F8, 0);
  lv_obj_set_style_text_color(barTime, C(p.text), 0);
  lv_obj_align(barTime, LV_ALIGN_LEFT_MID, 6, 0);
  barBt = lv_label_create(homeBar);
  lv_obj_set_style_text_font(barBt, &lv_font_montserrat_12, 0);
  lv_label_set_text(barBt, LV_SYMBOL_BLUETOOTH);
  lv_obj_align(barBt, LV_ALIGN_RIGHT_MID, -6, 0);
  barWifi = lv_label_create(homeBar);
  lv_obj_set_style_text_font(barWifi, &lv_font_montserrat_12, 0);
  lv_label_set_text(barWifi, LV_SYMBOL_WIFI);
  lv_obj_align(barWifi, LV_ALIGN_RIGHT_MID, -26, 0);
  barIp = lv_label_create(homeBar);
  lv_obj_set_style_text_font(barIp, &F8, 0);
  lv_obj_set_style_text_color(barIp, C(p.dim), 0);
  lv_label_set_text(barIp, "");
  lv_obj_align(barIp, LV_ALIGN_RIGHT_MID, -46, 0);
  { const char* tz = gCfg.tz[0] ? gCfg.tz : "CET-1CEST,M3.5.0,M10.5.0/3"; setenv("TZ", tz, 1); tzset(); }

  // ---- parametres ----
  scrMenu = lv_obj_create(NULL);
  styleScreen(scrMenu);
  lv_obj_t* mc = mkColumn(scrMenu);

  lv_obj_t* top = lv_obj_create(mc);
  lv_obj_remove_style_all(top);
  lv_obj_set_size(top, W_FULL, LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(top, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(top, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(top, 10, 0);
  mkBtn(top, 70, 30, back_cb, NULL, nullptr, "< Icones");
  lv_obj_t* head = mkLbl(top, &F16, p.accent, "PARAMETRES", 0);
  (void)head;
  mkLbl(mc, &F8, p.dim, "LANCEUR v" APP_VERSION);

  // couleurs (communes a tous les firmwares) : 6 grandes cases
  mkLbl(mc, &F8, p.dim, "COULEURS (tous les firmwares)");
  lv_obj_t* sw = lv_obj_create(mc);
  lv_obj_remove_style_all(sw);
  lv_obj_set_size(sw, W_FULL, 46);
  lv_obj_clear_flag(sw, LV_OBJ_FLAG_SCROLLABLE);
  for (int i = 0; i < THEME_N; i++){
    lv_obj_t* q = lv_obj_create(sw);
    lv_obj_set_pos(q, 3 + i * 51, 3);
    lv_obj_set_size(q, 45, 40);                                // 6 x 45 + 5 x 6 = 300
    lv_obj_set_style_radius(q, 4, 0);
    themeDecorateSwatch(q, i);
    lv_obj_set_style_shadow_width(q, 0, 0);
    lv_obj_set_style_border_width(q, i == sTheme ? 3 : 0, 0);
    lv_obj_set_style_border_color(q, C(p.accent), 0);
    lv_obj_set_style_outline_width(q, i == sTheme ? 2 : 0, 0);
    lv_obj_set_style_outline_color(q, C(p.bg), 0);
    lv_obj_clear_flag(q, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(q, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(q, theme_cb, LV_EVENT_CLICKED, (void*)(intptr_t)i);
  }

  // luminosite generale : 5 gros boutons
  mkLbl(mc, &F8, p.dim, "LUMINOSITE (tous les firmwares)");
  lv_obj_t* br = lv_obj_create(mc);
  lv_obj_remove_style_all(br);
  lv_obj_set_size(br, W_FULL, 38);
  lv_obj_clear_flag(br, LV_OBJ_FLAG_SCROLLABLE);
  uint8_t cur = brightLoad();
  static const uint8_t BV[5] = { 20, 40, 60, 80, 100 };
  for (int i = 0; i < 5; i++){
    char t[8]; snprintf(t, sizeof(t), "%d%%", BV[i]);
    bool sel = abs((int)cur - BV[i]) <= 10;
    brBtn[i] = mkBtn(br, 56, 34, bright_cb, (void*)(intptr_t)BV[i], nullptr, t);
    styleBtn(brBtn[i], sel);
    lv_obj_set_pos(brBtn[i], 2 + i * 62, 2);
  }
  // noms des applis sous les icones de l'accueil
  { Preferences pr; pr.begin("ui", false);
    if (!pr.isKey("names2")){ pr.putBool("names", false); pr.putBool("names2", true); }   // une fois : noms a NON
    sNames = pr.getBool("names", false); pr.end(); }
  btnNames = mkBtn(mc, W_FULL, 32, names_cb, NULL, &lblNames, sNames ? "Noms des applis : OUI" : "Noms des applis : NON");
  // calibrage du tactile (toucher decale) : 4 croix + verification, pour toutes les applis
  mkBtn(mc, W_FULL, 36, [](lv_event_t*){ displayCalibrate(); }, NULL, nullptr, "Calibrer l'ecran tactile");
  mkRule(mc);
  lblLoc  = mkLbl(mc, &F8, p.text, "");
  lblBt   = mkLbl(mc, &F8, p.text, "");
  mkLbl(mc, &F8, p.dim, "Installation : page ICE INSTALLER sur\nl'ordinateur (Chrome), cable USB.\nWiFi et enceinte : appli WIFI BT.");

  mkRule(mc);
  lblSd = mkLbl(mc, &F8, p.dim, "FIRMWARES");
  listBox = lv_obj_create(mc);
  lv_obj_remove_style_all(listBox);
  lv_obj_set_size(listBox, W_FULL, LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(listBox, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_row(listBox, 5, 0);

  mkRule(mc);
  lv_obj_t* row = lv_obj_create(mc);
  lv_obj_remove_style_all(row);
  lv_obj_set_size(row, W_FULL, LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
  lv_obj_set_style_pad_column(row, 8, 0);
  mkBtn(row, 110, 30, refresh_cb, NULL, nullptr, "Actualiser");
  lblMsg = mkLbl(mc, &F8, p.dim, "");

  // ---- installation ----
  scrInst = lv_obj_create(NULL);
  styleScreen(scrInst);
  lv_obj_t* ic = mkColumn(scrInst);
  lv_obj_set_flex_align(ic, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_row(ic, 14, 0);
  mkLbl(ic, &F8, p.dim, "INSTALLATION", 0);
  lblInstName = mkLbl(ic, &F16, p.accent, "", 0);
  instBar = lv_bar_create(ic);
  lv_obj_set_size(instBar, 200, 16);
  lv_bar_set_range(instBar, 0, 100);
  lv_obj_set_style_bg_color(instBar, C(p.panel), 0);
  lv_obj_set_style_border_color(instBar, C(p.dim), 0);
  lv_obj_set_style_border_width(instBar, 1, 0);
  lv_obj_set_style_bg_color(instBar, C(p.text), LV_PART_INDICATOR);
  lblPct = mkLbl(ic, &F16, p.text, "0 %", 0);
  lblInstMsg = mkLbl(ic, &F8, p.dim, "ne pas debrancher", 0);
}

// ---- compte a rebours ------------------------------------------------------------
void luiShowCountdown(const String& appName){
  sTouched = false;
  lv_label_set_text(lblCdName, appName.length() ? appName.c_str() : "application");
  lv_scr_load(scrCount);
}

void luiCountdown(int seconds){
  char b[40];
  snprintf(b, sizeof(b), "demarrage dans %d s", seconds);
  lv_label_set_text(lblCdSecs, b);
}

bool luiCountdownTouched(){ return sTouched; }

// barre du haut : heure (Internet, NTP), WiFi connecte et adresse IP, son Bluetooth
// active (appli WIFI BT)
void luiRefreshBar(){
  if (!homeBar || sNames) return;
  const Palette& p = pal();
  time_t t = time(nullptr);
  char b[32];
  if (t > 1700000000){
    static const char* J[7] = { "dim", "lun", "mar", "mer", "jeu", "ven", "sam" };
    static const char* M[12] = { "janv", "fevr", "mars", "avr", "mai", "juin", "juil", "aout", "sept", "oct", "nov", "dec" };
    struct tm l; localtime_r(&t, &l);
    snprintf(b, sizeof(b), "%02d:%02d   %s %d %s", l.tm_hour, l.tm_min, J[l.tm_wday], l.tm_mday, M[l.tm_mon]);
  } else snprintf(b, sizeof(b), "--:--");
  lv_label_set_text(barTime, b);
  bool on = WiFi.status() == WL_CONNECTED;
  lv_obj_set_style_text_color(barWifi, C(on ? p.accent : p.dim), 0);
  lv_label_set_text(barIp, on ? WiFi.localIP().toString().c_str() : (cfgHasWifi() ? "connexion..." : "pas de WiFi"));
  lv_obj_set_style_text_color(barIp, C(on ? p.text : p.dim), 0);
  lv_obj_align(barIp, LV_ALIGN_RIGHT_MID, -46, 0);
  lv_obj_set_style_text_color(barBt, C(btEnabledLoad() ? p.accent : p.dim), 0);
}

// ---- accueil (icones) ------------------------------------------------------------
void luiRefreshHome(){
  const Palette& p = pal();
  String inst = bootInstalledName();
  for (int i = 0; i < APP_N; i++){
    String f = sdOk() ? sdFindApp(APPS[i].base) : String();
    String v = appVersionOf(f);
    char b[48];
    if (!f.length()) snprintf(b, sizeof(b), "%s  --", APPS[i].title);
    else if (v.length()) snprintf(b, sizeof(b), "%s %s", APPS[i].title, v.c_str());
    else snprintf(b, sizeof(b), "%s", APPS[i].title);
    lv_label_set_text(homeLbl[i], b);
    bool installed = f.length() && f == inst;
    lv_obj_set_style_text_color(homeLbl[i], C(!f.length() ? p.dim : installed ? p.accent : p.text), 0);
    lv_obj_set_style_img_opa(homeImg[i], f.length() ? LV_OPA_COVER : LV_OPA_30, 0);
    if (sNames) lv_obj_clear_flag(homeLbl[i], LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(homeLbl[i], LV_OBJ_FLAG_HIDDEN);
  }
  if (homeLblParam){ if (sNames) lv_obj_clear_flag(homeLblParam, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(homeLblParam, LV_OBJ_FLAG_HIDDEN); }
  if (homeBar){                                  // sans les noms : barre du haut, icones decalees dessous
    if (sNames) lv_obj_add_flag(homeBar, LV_OBJ_FLAG_HIDDEN); else lv_obj_clear_flag(homeBar, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_y(homePager, sNames ? 0 : 18);
    luiRefreshBar();
  }
}

bool luiTakeParamsRequest(){                    // apres un changement de couleur
  Preferences pr; pr.begin("boot", false);
  bool v = pr.getBool("params", false);
  if (v) pr.putBool("params", false);
  pr.end();
  return v;
}

void luiShowHome(){
  luiRefreshHome();
  lv_scr_load(scrHome);
}

void luiToast(const String& msg, bool error){
  lv_obj_set_style_border_color(homeToast, C(error ? pal().alert : pal().accent), 0);
  lv_label_set_text(homeToast, msg.c_str());
  lv_obj_clear_flag(homeToast, LV_OBJ_FLAG_HIDDEN);
  lv_obj_move_foreground(homeToast);
  if (toastTimer) lv_timer_del(toastTimer);
  toastTimer = lv_timer_create(toastHide_cb, error ? 3500 : 2500, NULL);
  lv_timer_set_repeat_count(toastTimer, 1);
}

// ---- parametres --------------------------------------------------------------------
void luiShowMenu(){
  lv_scr_load(scrMenu);
  luiRefreshStatus();
  luiRefreshFiles();
}


void luiRefreshStatus(){
  const Palette& p = pal();
  const unsigned long D = p.dim, A = p.accent, AL = p.alert;
  char b[120];

  if (gCfg.geoPending) snprintf(b, sizeof(b), "#%06lx Lieu# %s (a localiser)", D, gCfg.city);
  else snprintf(b, sizeof(b), "#%06lx Lieu# %s\n     %.3f%c %.3f%c", D, gCfg.city,
                fabs(gCfg.lat), gCfg.lat >= 0 ? 'N' : 'S', fabs(gCfg.lon), gCfg.lon >= 0 ? 'E' : 'O');
  lv_label_set_text(lblLoc, b);
  String bt = btSpeakerLoad();                  // enceinte Bluetooth (reglee par l'appli WIFI BT)
  snprintf(b, sizeof(b), "#%06lx Enceinte# %s", D, bt.length() ? bt.c_str() : "auto (premiere trouvee)");
  lv_label_set_text(lblBt, b);

}

// une carte par firmware : nom, taille, dossier ; bordure vive si installe
static void addFileCard(int i, const FwFile& f, bool installed){
  const Palette& p = pal();
  lv_obj_t* b = lv_btn_create(listBox);
  lv_obj_set_size(b, W_FULL, LV_SIZE_CONTENT);
  styleBtn(b, installed);
  lv_obj_set_style_pad_all(b, 6, 0);
  lv_obj_set_flex_flow(b, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_row(b, 3, 0);
  lv_obj_add_event_cb(b, file_cb, LV_EVENT_CLICKED, (void*)(intptr_t)i);
  String base = f.name.substring(0, f.name.length() - 4);       // sans ".bin"
  lv_obj_t* n = mkLbl(b, &F16, p.accent, base.c_str(), W_FULL - 14);
  lv_label_set_long_mode(n, LV_LABEL_LONG_DOT);
  char t[64];
  snprintf(t, sizeof(t), "%.2f Mo  %s%s", f.size / 1048576.0,
           f.dir == "/" ? "racine SD" : "SD /firmware",
           installed ? "\n#" : "");
  if (installed){
    char u[96];
    snprintf(u, sizeof(u), "%s%06lx * installe#", t, (unsigned long)p.accent);
    mkLbl(b, &F8, p.dim, u, W_FULL - 14);
  } else {
    mkLbl(b, &F8, p.dim, t, W_FULL - 14);
  }
}

void luiRefreshFiles(){
  const Palette& p = pal();
  lv_obj_clean(listBox);
  char b[96];
  if (!sdOk()){
    snprintf(b, sizeof(b), "#%06lx FIRMWARES#\n#%06lx carte SD absente#\n(FAT32, 32 Go max)",
             (unsigned long)p.dim, (unsigned long)p.alert);
    lv_label_set_text(lblSd, b);
    luiRefreshHome();
    return;
  }
  static FwFile files[MAX_FILES];
  int n = sdList(files, MAX_FILES);
  snprintf(b, sizeof(b), "#%06lx FIRMWARES (%d)#  %u Mo libres",
           (unsigned long)p.dim, n, (unsigned)(sdFreeBytes() / (1024ULL * 1024ULL)));
  lv_label_set_text(lblSd, b);
  String inst = bootInstalledName();
  for (int i = 0; i < n; i++){
    sFileNames[i] = files[i].name;
    addFileCard(i, files[i], files[i].name == inst);
  }
  if (n == 0) mkLbl(listBox, &F8, p.dim, "aucun .bin sur la carte SD\n(dossier /firmware ou racine)");
  luiRefreshHome();
}

void luiMessage(const String& msg, bool error){
  lv_obj_set_style_text_color(lblMsg, C(error ? pal().alert : pal().dim), 0);
  lv_label_set_text(lblMsg, msg.c_str());
}

// ---- installation ------------------------------------------------------------------
void luiShowInstall(const String& name){
  lv_label_set_text(lblInstName, name.c_str());
  lv_bar_set_value(instBar, 0, LV_ANIM_OFF);
  lv_label_set_text(lblPct, "0 %");
  lv_label_set_text(lblInstMsg, "ne pas debrancher");
  lv_scr_load(scrInst);
  displayTick();
}

void luiInstallProgress(uint32_t done, uint32_t total){
  static int last = -1;
  int pct = total ? (int)((uint64_t)done * 100 / total) : 0;
  if (pct == last) return;
  last = pct;
  char b[12];
  snprintf(b, sizeof(b), "%d %%", pct);
  lv_bar_set_value(instBar, pct, LV_ANIM_OFF);
  lv_label_set_text(lblPct, b);
  displayTick();
}

void luiInstallResult(bool ok, const String& msg){
  lv_obj_set_style_text_color(lblInstMsg, C(ok ? pal().accent : pal().alert), 0);
  lv_label_set_text(lblInstMsg, msg.c_str());
  displayTick();
}
