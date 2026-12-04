// ============================================================================
//  themeui.h  —  Aides LVGL communes : carres de theme, couleurs par element,
//  menu de navigation (un toucher) et reglages (double toucher) : themeui.cpp
// ============================================================================
#pragma once
#include <lvgl.h>
#include "theme.h"

// Remplit un carre de selection : couleur unie, ou bandes multicolores pour le
// theme "Couleurs". Le carre doit deja avoir sa taille.
static inline void themeDecorateSwatch(lv_obj_t* sw, uint8_t id){
  lv_obj_set_style_bg_color(sw, lv_color_hex(SWATCH[id]), 0);
  lv_obj_set_style_bg_opa(sw, LV_OPA_COVER, 0);
  lv_obj_set_style_pad_all(sw, 0, 0);
  if (id != TH_COLOR) return;
  static const uint32_t STRIPES[5] = { 0xFF453A, 0xFFD60A, 0x30D158, 0x39A0FF, 0xBF5AF2 };
  lv_obj_set_style_clip_corner(sw, true, 0);
  lv_obj_update_layout(sw);
  lv_coord_t w = lv_obj_get_width(sw), h = lv_obj_get_height(sw);
  for (int i = 0; i < 5; i++){
    lv_obj_t* s = lv_obj_create(sw);
    lv_obj_remove_style_all(s);
    lv_obj_clear_flag(s, LV_OBJ_FLAG_CLICKABLE);       // le toucher va au carre
    lv_obj_set_size(s, w / 5 + 1, h);
    lv_obj_set_pos(s, i * w / 5, 0);
    lv_obj_set_style_bg_color(s, lv_color_hex(STRIPES[i]), 0);
    lv_obj_set_style_bg_opa(s, LV_OPA_COVER, 0);
  }
}

// ---- couleurs par icone (theme "Couleurs") ----------------------------------------------
enum IconKind : uint8_t { IK_GEAR, IK_EARTH, IK_SUN, IK_MOON, IK_SATURN, IK_ROCKET, IK_STAR,
                          IK_ANTENNA, IK_PLANE, IK_BALLOON };

static inline uint32_t themeMix(uint32_t a, uint32_t b, float t){
  int r = ((a >> 16) & 255) + (int)((((b >> 16) & 255) - (int)((a >> 16) & 255)) * t);
  int g = ((a >> 8) & 255)  + (int)((((b >> 8) & 255)  - (int)((a >> 8) & 255))  * t);
  int c = (a & 255)         + (int)(((b & 255)         - (int)(a & 255))         * t);
  return ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)c;
}

// couleur propre a un element (titres d'onglet...) ; accent dans les themes monochromes
static inline uint32_t themeKindColor(uint8_t th, IconKind k){
  static const uint32_t KC[10] = { 0xAEAEB2, 0x0A84FF, 0xFFD60A, 0xD1D1D6, 0xFF9F0A,
                                   0xBF5AF2, 0x64D2FF, 0x30D158, 0x64D2FF, 0xFF375F };
  return th == TH_COLOR ? KC[k] : PALS[th].accent;
}

// couleur d'une icone d'onglet : vive si active, assombrie sinon
static inline uint32_t themeIconColor(uint8_t th, IconKind k, bool active){
  const Palette& p = PALS[th];
  if (th != TH_COLOR) return active ? p.accent : p.dim;
  uint32_t c = themeKindColor(th, k);
  return active ? c : themeMix(c, p.bg, 0.5f);
}

static const int TAB_BAR_H = 38;                     // hauteur de la barre d'onglets (masquee)

// ---- menus communs (themeui.cpp) ----------------------------------------------------------
//  un toucher (zone sans bouton) : grille plein ecran des sections (grosses icones) ;
//  double toucher : reglages (couleurs, luminosite), fermes par OK ; 5 s : lanceur.
typedef void (*MenuThemeFn)(uint8_t id);   // l'appli applique le theme (deja enregistre)
void menuOpen();                           // ouvre les reglages
// a appeler une fois l'interface construite. tv : tabview de l'appli (sa barre est
// masquee) ; kinds / names : icone et nom de chaque onglet, pour le menu plein ecran
// (names = nullptr : icones seules, sans noms)
// first : premier onglet propose (ex. 1 : l'onglet 0 "reglages" n'apparait pas)
void menuAttach(const char* title, MenuThemeFn onTheme, lv_obj_t* tv = nullptr,
                const IconKind* kinds = nullptr, const char* const* names = nullptr, int n = 0,
                int first = 0);
// icones couleur du menu de sections (une par section proposee, nullptr = pictogramme) ;
// a appeler apres menuAttach. Le tableau doit rester valide (static).
void menuSetImages(const lv_img_dsc_t* const* imgs);
// onglet ou un toucher n'ouvre pas la grille d'icones (ex. reglages : l'appli y met une croix)
void menuSetNoTapTab(int tab);
