// ============================================================================
//  dmenu.h  —  Menu de reglages commun (double toucher, ferme par OK) pour les
//  firmwares qui dessinent directement avec TFT_eSPI (sans LVGL) : HORLOGE,
//  FORMES, AVIONS, VISAGE, SPECTRE... Les couleurs et la luminosite se reglent
//  seulement dans le lanceur (communes a tous les firmwares) ; ce menu contient :
//    - en option, une rangee de choix propre a l'appli (ex. portee : 10..200 km) ;
//    - jusqu'a 8 options oui/non (au-dela de 5 : sur deux rangees) ;
//    - en option, une case "H" (aide) dans l'en-tete.
//
//  dmenuTap() met a jour choix et options et renvoie ce qui a change ;
//  l'application applique puis rappelle dmenuDraw(). (DM_THEME / DM_BRIGHT ne
//  sont plus renvoyes.)
// ============================================================================
#pragma once
#include <TFT_eSPI.h>
#include "theme.h"

struct DMenu {
  const char* title;
  int nOpt;                       // 0..8 options (boutons oui/non ; plus de 5 : deux rangees)
  const char* optName[8];
  bool optOn[8];
  const char* choiceTitle;        // rangee de choix (nullptr : aucune)
  int nChoice;                    // 0..8
  const char* choiceName[8];
  int choice;                     // choix actuel
  bool help;                      // case "H" dans l'en-tete
};

enum { DM_NONE = 0, DM_CLOSE, DM_THEME, DM_BRIGHT, DM_CHOICE, DM_HELP, DM_OPT0 };   // DM_OPT0 + i : option i

// disposition : rangee de choix (si presente) puis options, boutons hauts (doigt)
struct DMLayout { int chY, opY, opH, hintY, rows, perRow; };
static inline DMLayout dmLayout(const DMenu& m){
  bool two = m.nOpt > 5;
  int per = two ? (m.nOpt + 1) / 2 : m.nOpt;
  if (m.nChoice > 0) return two ? DMLayout{ 58, 124, 34, 228, 2, per } : DMLayout{ 58, 130, 44, 228, 1, per };
  return two ? DMLayout{ 0, 58, 44, 228, 2, per } : DMLayout{ 0, 58, 50, 228, 1, per };
}
static const int DM_ROW_GAP = 6;

static inline uint16_t dm565(TFT_eSPI& T, uint32_t h){ return T.color565((h >> 16) & 255, (h >> 8) & 255, h & 255); }

static inline void dmButton(TFT_eSPI& T, int x, int y, int w, int h, const String& t, bool sel, const Palette& P){
  uint16_t cPanel = dm565(T, P.panel), cLine = dm565(T, P.line), cAcc = dm565(T, P.accent),
           cDim = dm565(T, P.dim), cText = dm565(T, P.text);
  T.fillRoundRect(x, y, w, h, 5, sel ? cLine : cPanel);
  T.drawRoundRect(x, y, w, h, 5, sel ? cAcc : cDim);
  if (sel) T.drawRoundRect(x + 1, y + 1, w - 2, h - 2, 4, cAcc);
  T.setTextDatum(MC_DATUM);
  T.setTextColor(sel ? cAcc : cText, sel ? cLine : cPanel);
  T.drawString(t, x + w / 2, y + h / 2 + 1, 2);
  T.setTextDatum(TL_DATUM);
}

static inline void dmenuDraw(TFT_eSPI& T, const DMenu& m){
  uint8_t th = themeLoad();
  const Palette& P = PALS[th];
  DMLayout L = dmLayout(m);
  uint16_t bg = dm565(T, P.bg), cPanel = dm565(T, P.panel), cDim = dm565(T, P.dim),
           cAcc = dm565(T, P.accent), cLine = dm565(T, P.line);
  T.fillScreen(bg);
  T.fillRect(0, 0, 320, 30, cPanel);
  T.drawFastHLine(0, 30, 320, cLine);
  T.setTextDatum(ML_DATUM);
  T.setTextColor(cAcc, cPanel);
  T.drawString(m.title, 8, 15, 2);
  if (m.help) dmButton(T, 206, 4, 34, 23, "H", false, P);
  dmButton(T, 252, 4, 62, 23, "OK", true, P);

  T.setTextDatum(TL_DATUM);
  if (m.nChoice > 0){
    T.setTextColor(cDim, bg);
    T.drawString(m.choiceTitle, 10, L.chY - 14, 1);
    int cw = (304 - (m.nChoice - 1) * 6) / m.nChoice;
    for (int i = 0; i < m.nChoice; i++) dmButton(T, 8 + i * (cw + 6), L.chY, cw, 44, m.choiceName[i], i == m.choice, P);
  }
  if (m.nOpt){
    T.setTextColor(cDim, bg);
    T.drawString("OPTIONS", 10, L.opY - 14, 1);
  }
  int ow = m.nOpt ? (304 - (L.perRow - 1) * 6) / L.perRow : 0;
  for (int i = 0; i < m.nOpt; i++){
    int r = i / L.perRow, c = i % L.perRow;
    dmButton(T, 8 + c * (ow + 6), L.opY + r * (L.opH + DM_ROW_GAP), ow, L.opH, m.optName[i], m.optOn[i], P);
  }

  T.setTextColor(cDim, bg);
  T.drawString("Couleurs, luminosite : dans le lanceur", 10, L.hintY - 14, 1);
  T.drawString("OK : fermer     appui 5 s : lanceur", 10, L.hintY, 1);
}

// toucher dans le menu ; les zones sont larges (le doigt n'est pas precis)
static inline int dmenuTap(DMenu& m, int x, int y){
  DMLayout L = dmLayout(m);
  if (y < 34 && x >= 246) return DM_CLOSE;
  if (y < 34 && m.help && x >= 200) return DM_HELP;
  if (m.nChoice > 0 && y >= L.chY - 10 && y < L.chY + 52){           // rangee de choix
    int cw = (304 - (m.nChoice - 1) * 6) / m.nChoice;
    int i = constrain((x - 8) / (cw + 6), 0, m.nChoice - 1);
    if (i == m.choice) return DM_NONE;
    m.choice = i;
    return DM_CHOICE;
  }
  int opBottom = L.opY + L.rows * L.opH + (L.rows - 1) * DM_ROW_GAP;
  if (m.nOpt && y >= L.opY - 8 && y < opBottom + 8){                 // options oui / non
    int ow = (304 - (L.perRow - 1) * 6) / L.perRow;
    int r = L.rows == 1 ? 0 : constrain((y - L.opY + DM_ROW_GAP / 2) / (L.opH + DM_ROW_GAP), 0, L.rows - 1);
    int i = r * L.perRow + constrain((x - 8) / (ow + 6), 0, L.perRow - 1);
    if (i >= m.nOpt) return DM_NONE;
    m.optOn[i] = !m.optOn[i];
    return DM_OPT0 + i;
  }
  return DM_NONE;
}
