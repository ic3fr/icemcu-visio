// ============================================================================
//  theme.h  —  Themes partages (lanceur + firmwares)
//  Le theme choisi est memorise en NVS (namespace "astro", cle "theme").
//
//  Couleurs d'etat ok / warn / bad : bon, moyen, mauvais. Dans les themes
//  monochromes elles restent dans la teinte du theme ; le theme "Couleurs"
//  utilise du vrai vert / jaune / rouge.
// ============================================================================
#pragma once
#include <Arduino.h>
#include "config.h"

struct Palette {
  uint32_t bg, panel, text, dim, accent, line, alert;
  uint8_t  backlight;          // % de retroeclairage
  uint32_t ok, warn, bad;      // etats : bon / moyen / mauvais
  uint32_t hot;                // valeurs importantes (rouge dans le theme Couleurs)
};

enum ThemeId : uint8_t { TH_GREEN = 0, TH_AMBER, TH_RED, TH_KHAKI, TH_BLUE, TH_COLOR, THEME_N };

static const Palette PALS[THEME_N] = {
  //  bg        panel     text      dim       accent    line      alert     retro.               ok        warn      bad       hot
  { 0x000000, 0x021A08, 0x33FF66, 0x1E9A40, 0xB4FFC8, 0x0E6A2A, 0xFF3B30, BACKLIGHT_DAY_PCT,   0xB4FFC8, 0x33FF66, 0xFF3B30, 0xB4FFC8 }, // vert phosphore
  { 0x000000, 0x1C0F00, 0xFFA424, 0xA2600C, 0xFFD38F, 0x6B4006, 0xFF3B30, BACKLIGHT_DAY_PCT,   0xFFD38F, 0xFFA424, 0xFF3B30, 0xFFD38F }, // ambre
  { 0x000000, 0x1A0403, 0xFF3B30, 0x8E2019, 0xFF8A80, 0x5E120D, 0xFFFFFF, BACKLIGHT_NIGHT_PCT, 0xFF8A80, 0xFF3B30, 0x8E2019, 0xFF8A80 }, // rouge (nuit)
  { 0xC3B091, 0xAE9C78, 0x1C190F, 0x5E5236, 0x000000, 0x8A7A55, 0x9A0000, BACKLIGHT_DAY_PCT,   0x000000, 0x1C190F, 0x9A0000, 0x000000 }, // kaki, texte noir
  { 0x000000, 0x020A1C, 0x4DA6FF, 0x1F5C9E, 0xBFE0FF, 0x0E2F5C, 0xFF3B30, BACKLIGHT_DAY_PCT,   0xBFE0FF, 0x4DA6FF, 0xFF3B30, 0xBFE0FF }, // bleu phosphore
  { 0x0F1115, 0x1C2128, 0xE8EAED, 0x8B949E, 0x39A0FF, 0x30363D, 0xFF453A, BACKLIGHT_DAY_PCT,   0x30D158, 0xFFD60A, 0xFF453A, 0xFF453A }, // couleurs (telephone)
};
// couleur des carres de selection (le theme "Couleurs" est dessine en bandes)
static const uint32_t SWATCH[THEME_N] = { 0x33FF66, 0xFFA424, 0xFF3B30, 0xC3B091, 0x4DA6FF, 0x39A0FF };

uint8_t themeLoad();             // theme memorise (TH_GREEN par defaut)
void    themeSave(uint8_t id);
// Luminosite generale (10..100 %, reglee dans les parametres du lanceur) :
// multiplie le retroeclairage de chaque theme, dans tous les firmwares.
uint8_t brightLoad();
void    brightSave(uint8_t pct);
