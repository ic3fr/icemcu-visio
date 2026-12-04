// ============================================================================
//  themeui.cpp  —  Menus communs des applications LVGL (ASTRO, RADIO)
//
//  - un toucher sur une zone sans bouton : menu de navigation plein ecran
//    (grosses icones Twemoji, une par onglet) ;
//  - double toucher : rien (couleurs et luminosite : dans le lanceur seulement) ;
//  - appui de 5 s : lanceur (gere par display.cpp).
// ============================================================================
#include "themeui.h"
#include "gesture.h"
#include "display.h"

// emojis Twemoji 56 px (common/emoji.c, scripts/make_emoji.py) : couleurs, et
// niveaux de lumiere a teinter pour les themes monochromes
extern "C" {
extern const lv_img_dsc_t emo_gear_xl, emo_earth_xl, emo_sun_xl, emo_moon_xl, emo_saturn_xl,
                          emo_rocket_xl, emo_star_xl, emo_antenna_xl, emo_plane_xl, emo_balloon_xl;
extern const lv_img_dsc_t emo_gear_xl_lum, emo_earth_xl_lum, emo_sun_xl_lum, emo_moon_xl_lum, emo_saturn_xl_lum,
                          emo_rocket_xl_lum, emo_star_xl_lum, emo_antenna_xl_lum, emo_plane_xl_lum, emo_balloon_xl_lum;
}

// ---- menu commun (double toucher) : couleurs et luminosite, ferme par OK ---------------
// S'affiche par-dessus l'application (calque superieur LVGL). Appui de 5 s : lanceur.
// onTheme : l'application applique le nouveau theme (deja enregistre).
static MenuThemeFn sMenuTheme = nullptr;
static const char* sMenuTitle = "";
static lv_obj_t* sMenu = nullptr;
static const uint8_t MENU_BRIGHT[5] = { 20, 40, 60, 80, 100 };

static void menuCloseAsync(void*){ if (sMenu){ lv_obj_del(sMenu); sMenu = nullptr; } }
static void menuReopenAsync(void*){ menuCloseAsync(nullptr); menuOpen(); }
static void menuOk_cb(lv_event_t*){ lv_async_call(menuCloseAsync, nullptr); }
static void menuTheme_cb(lv_event_t* e){
  uint8_t id = (uint8_t)(intptr_t)lv_event_get_user_data(e);
  if (id >= THEME_N || id == themeLoad()) return;
  themeSave(id);
  displaySetBacklight(PALS[id].backlight);
  if (sMenuTheme) sMenuTheme(id);
  lv_async_call(menuReopenAsync, nullptr);          // menu redessine dans les nouvelles couleurs
}
static void menuBright_cb(lv_event_t* e){
  uint8_t v = (uint8_t)(intptr_t)lv_event_get_user_data(e);
  brightSave(v);
  displaySetBrightness(v);
  lv_async_call(menuReopenAsync, nullptr);
}

static lv_obj_t* menuLabel(lv_obj_t* par, const char* t, int x, int y, uint32_t col, const lv_font_t* f){
  lv_obj_t* l = lv_label_create(par);
  lv_obj_set_style_text_color(l, lv_color_hex(col), 0);
  lv_obj_set_style_text_font(l, f, 0);
  lv_label_set_text(l, t);
  lv_obj_set_pos(l, x, y);
  return l;
}
static lv_obj_t* menuBtn(lv_obj_t* par, int x, int y, int w, int h, const char* t, bool sel,
                         lv_event_cb_t cb, void* ud, const Palette& p){
  lv_obj_t* b = lv_btn_create(par);
  lv_obj_set_pos(b, x, y);
  lv_obj_set_size(b, w, h);
  lv_obj_set_style_radius(b, 5, 0);
  lv_obj_set_style_shadow_width(b, 0, 0);
  lv_obj_set_style_bg_color(b, lv_color_hex(sel ? p.line : p.panel), 0);
  lv_obj_set_style_bg_color(b, lv_color_hex(p.dim), LV_STATE_PRESSED);
  lv_obj_set_style_border_width(b, sel ? 3 : 1, 0);
  lv_obj_set_style_border_color(b, lv_color_hex(sel ? p.accent : p.dim), 0);
  lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, ud);
  lv_obj_t* l = lv_label_create(b);
  lv_obj_set_style_text_color(l, lv_color_hex(sel ? p.accent : p.text), 0);
  lv_obj_set_style_text_font(l, &lv_font_unscii_8, 0);
  lv_label_set_text(l, t);
  lv_obj_center(l);
  return b;
}

// couleurs et luminosite se reglent dans le lanceur (communes a tous les firmwares) :
// les applis LVGL n'ont plus de menu de reglages au double toucher
void menuOpen(){}

// ---- menu de navigation plein ecran (un toucher) ------------------------------------------
// Un toucher sur une zone sans bouton ouvre une grille de grosses icones (comme
// l'accueil du lanceur) : toucher une icone ouvre la section, toucher ailleurs
// referme. La barre d'onglets n'est plus affichee : tout l'ecran pour les donnees.
static lv_obj_t* sMenuTv = nullptr;
static lv_obj_t* sNav = nullptr;
static const IconKind* sNavKind = nullptr;
static const lv_img_dsc_t* const* sNavImg = nullptr;   // icones couleur (style du lanceur), sinon pictogrammes
void menuSetImages(const lv_img_dsc_t* const* imgs){ sNavImg = imgs; }
static const char* const* sNavName = nullptr;
static int sNavN = 0, sNavFirst = 0;           // onglets sNavFirst .. sNavFirst + sNavN - 1
static uint32_t sNavClosedAt = 0, sNavOpenedAt = 0;
static int sNoTapTab = -1;                     // onglet ou un toucher n'ouvre pas la grille (reglages)
void menuSetNoTapTab(int tab){ sNoTapTab = tab; }

static void navCloseAsync(void*){
  if (sNav){ lv_obj_del(sNav); sNav = nullptr; sNavClosedAt = millis(); }
}
static void navPick_cb(lv_event_t* e){
  // le menu vient de s'ouvrir : ce toucher est peut-etre le 2e d'un double toucher
  // (reglages), on ne le prend pas pour un choix
  if (millis() - sNavOpenedAt < 600) return;
  int i = (int)(intptr_t)lv_event_get_user_data(e);
  if (i >= 0 && sMenuTv) lv_tabview_set_act(sMenuTv, i + sNavFirst, LV_ANIM_OFF);
  lv_async_call(navCloseAsync, nullptr);
}
static void navOpen(){
  if (sNav || sMenu || !sMenuTv) return;
  sNavOpenedAt = millis();
  uint8_t th = themeLoad();
  const Palette& p = PALS[th];
  static const lv_img_dsc_t* const XL[] = { &emo_gear_xl, &emo_earth_xl, &emo_sun_xl, &emo_moon_xl, &emo_saturn_xl,
      &emo_rocket_xl, &emo_star_xl, &emo_antenna_xl, &emo_plane_xl, &emo_balloon_xl };
  static const lv_img_dsc_t* const XLL[] = { &emo_gear_xl_lum, &emo_earth_xl_lum, &emo_sun_xl_lum, &emo_moon_xl_lum,
      &emo_saturn_xl_lum, &emo_rocket_xl_lum, &emo_star_xl_lum, &emo_antenna_xl_lum, &emo_plane_xl_lum, &emo_balloon_xl_lum };
  sNav = lv_obj_create(lv_layer_top());
  lv_obj_remove_style_all(sNav);
  lv_obj_set_size(sNav, 320, 240);
  lv_obj_set_style_bg_color(sNav, lv_color_hex(p.bg), 0);
  lv_obj_set_style_bg_opa(sNav, LV_OPA_COVER, 0);
  lv_obj_add_flag(sNav, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_clear_flag(sNav, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_event_cb(sNav, navPick_cb, LV_EVENT_CLICKED, (void*)(intptr_t)-1);   // fond : fermer
  int cur = (int)lv_tabview_get_tab_act(sMenuTv) - sNavFirst;
  int cols = sNavN <= 6 ? 3 : 4, rows = (sNavN + cols - 1) / cols;
  int cw = 320 / cols, ch = 112;
  int y0 = (240 - rows * ch) / 2;
  bool col = th == TH_COLOR;
  for (int i = 0; i < sNavN; i++){
    int r = i / cols, c = i % cols;
    int inRow = (r == rows - 1) ? sNavN - r * cols : cols;           // derniere ligne centree
    int x0 = (320 - inRow * cw) / 2;
    lv_obj_t* cell = lv_obj_create(sNav);
    lv_obj_remove_style_all(cell);
    lv_obj_set_pos(cell, x0 + c * cw + 4, y0 + r * ch + 4);
    lv_obj_set_size(cell, cw - 8, ch - 8);
    lv_obj_set_style_radius(cell, 10, 0);
    lv_obj_set_style_bg_color(cell, lv_color_hex(p.panel), 0);
    lv_obj_set_style_bg_opa(cell, i == cur ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
    lv_obj_set_style_bg_color(cell, lv_color_hex(p.line), LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(cell, LV_OPA_COVER, LV_STATE_PRESSED);
    lv_obj_set_style_border_width(cell, i == cur ? 2 : 0, 0);
    lv_obj_set_style_border_color(cell, lv_color_hex(p.accent), 0);
    lv_obj_add_flag(cell, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(cell, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(cell, navPick_cb, LV_EVENT_CLICKED, (void*)(intptr_t)i);
    lv_obj_t* im = lv_img_create(cell);
    bool pic = sNavImg && sNavImg[i];
    lv_img_set_src(im, pic ? sNavImg[i] : col ? XL[sNavKind[i]] : XLL[sNavKind[i]]);
    if (!col && !pic){
      lv_obj_set_style_img_recolor(im, lv_color_hex(i == cur ? p.accent : p.text), 0);
      lv_obj_set_style_img_recolor_opa(im, LV_OPA_COVER, 0);
    }
    lv_obj_clear_flag(im, LV_OBJ_FLAG_CLICKABLE);
    if (!sNavName){ lv_obj_center(im); continue; }        // sans noms : icone seule, centree
    lv_obj_align(im, LV_ALIGN_TOP_MID, 0, 8);
    lv_obj_t* l = lv_label_create(cell);
    lv_obj_set_style_text_font(l, &lv_font_unscii_8, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(i == cur ? p.accent : p.text), 0);
    lv_label_set_text(l, sNavName[i]);
    lv_obj_align(l, LV_ALIGN_BOTTOM_MID, 0, -8);
  }
  lv_obj_t* h = lv_label_create(sNav);
  lv_obj_set_style_text_font(h, &lv_font_unscii_8, 0);
  lv_obj_set_style_text_color(h, lv_color_hex(p.dim), 0);
  lv_label_set_text(h, "toucher une icone : section");
  lv_obj_align(h, LV_ALIGN_BOTTOM_MID, 0, -2);
}

// l'objet touche reagit-il lui-meme au toucher (bouton, curseur, case...) ?
static bool menuIsControl(lv_obj_t* o){
  for (; o; o = lv_obj_get_parent(o)){
    if (o == sMenuTv) return false;
    if (lv_obj_check_type(o, &lv_btn_class) || lv_obj_check_type(o, &lv_btnmatrix_class) ||
        lv_obj_check_type(o, &lv_slider_class)) return true;
    if (o->spec_attr && o->spec_attr->event_dsc_cnt > 0 && lv_obj_has_flag(o, LV_OBJ_FLAG_CLICKABLE)
        && sMenuTv && o != lv_tabview_get_content(sMenuTv)
        && lv_obj_get_parent(o) != lv_tabview_get_content(sMenuTv)) return true;
  }
  return false;
}
static void menuTap(int x, int y){
  if (sMenu || sNav) return;                         // un menu est deja ouvert
  if (millis() - sNavClosedAt < 500) return;         // le toucher qui vient de fermer le menu
  if (sMenuTv && (int)lv_tabview_get_tab_act(sMenuTv) == sNoTapTab) return;   // reglages : on y touche des boutons
  lv_point_t pt = { (lv_coord_t)x, (lv_coord_t)y };
  lv_obj_t* o = lv_indev_search_obj(lv_scr_act(), &pt);
  bool ctl = menuIsControl(o);
  if (!ctl) navOpen();
}
static void menuDouble(){                            // deux touchers : reglages (le menu d'icones se ferme)
  if (sNav) navCloseAsync(nullptr);
  menuOpen();
}

// a appeler une fois l'interface construite. tv : tabview de l'appli ; kinds / names :
// icone et nom de chaque onglet (menu plein ecran)
void menuAttach(const char* title, MenuThemeFn onTheme, lv_obj_t* tv,
                const IconKind* kinds, const char* const* names, int n, int first){
  sNavFirst = first;
  sMenuTitle = title;
  sMenuTheme = onTheme;
  sMenuTv = tv;
  sNavKind = kinds; sNavName = names; sNavN = n;
  if (tv) lv_obj_add_flag(lv_tabview_get_tab_btns(tv), LV_OBJ_FLAG_HIDDEN);   // tout l'ecran aux donnees
  displayEnableGestures(menuDouble, (tv && n) ? menuTap : nullptr);
}

