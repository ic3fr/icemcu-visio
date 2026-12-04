// ============================================================================
//  flags.cpp  —  Recherche du pays et dessin des drapeaux simplifies
// ============================================================================
#include "flags.h"
#include <stdlib.h>

const FlagRange* flagOf(const char* hex){
  if (!hex || !hex[0] || hex[0] == '~') return nullptr;    // "~" : adresse non OACI (TIS-B)
  uint32_t a = strtoul(hex, nullptr, 16);
  int lo = 0, hi = FLAG_RANGE_N - 1;                         // plages triees : dichotomie
  while (lo <= hi){
    int m = (lo + hi) / 2;
    if (a < FLAG_RANGES[m].start) hi = m - 1;
    else if (a > FLAG_RANGES[m].end) lo = m + 1;
    else return &FLAG_RANGES[m];
  }
  return nullptr;
}

static uint16_t c(TFT_eSPI& g, uint32_t h){ return g.color565((h >> 16) & 255, (h >> 8) & 255, h & 255); }

void flagDraw(TFT_eSPI& g, int x, int y, const FlagRange* f){
  if (!f || f->type == FL_NONE) return;
  const int w = FLAG_W - 2, h = FLAG_H - 2;                 // 10 x 6 dans un cadre de 1 px
  int x0 = x + 1, y0 = y + 1;
  uint16_t a = c(g, f->c1), b = c(g, f->c2), d = c(g, f->c3);
  g.drawRect(x, y, FLAG_W, FLAG_H, g.color565(40, 40, 40));
  switch (f->type){
    case FL_V3: g.fillRect(x0, y0, 3, h, a); g.fillRect(x0 + 3, y0, 4, h, b); g.fillRect(x0 + 7, y0, 3, h, d); break;
    case FL_H3: g.fillRect(x0, y0, w, 2, a); g.fillRect(x0, y0 + 2, w, 2, b); g.fillRect(x0, y0 + 4, w, 2, d); break;
    case FL_H2: g.fillRect(x0, y0, w, 3, a); g.fillRect(x0, y0 + 3, w, 3, b); break;
    case FL_V2: g.fillRect(x0, y0, 4, h, a); g.fillRect(x0 + 4, y0, 6, h, b); break;
    case FL_NORD:                                            // croix scandinave
      g.fillRect(x0, y0, w, h, a);
      g.fillRect(x0 + 2, y0, 3, h, b); g.fillRect(x0, y0 + 2, w, 2, b);
      if (f->c3){ g.drawFastVLine(x0 + 3, y0, h, d); g.drawFastHLine(x0, y0 + 2, w, d); }
      break;
    case FL_DOT: g.fillRect(x0, y0, w, h, a); g.fillRect(x0 + 4, y0 + 2, 2, 2, b);
                 g.drawPixel(x0 + 3, y0 + 2, b); g.drawPixel(x0 + 6, y0 + 3, b); break;
    case FL_UK:                                              // fond bleu, croix blanche et rouge, diagonales
      g.fillRect(x0, y0, w, h, a);
      g.drawLine(x0, y0, x0 + w - 1, y0 + h - 1, b); g.drawLine(x0, y0 + h - 1, x0 + w - 1, y0, b);
      g.fillRect(x0 + 3, y0, 4, h, b); g.fillRect(x0, y0 + 2, w, 2, b);
      g.fillRect(x0 + 4, y0, 2, h, d); g.drawFastHLine(x0, y0 + 2, w, d); g.drawFastHLine(x0, y0 + 3, w, d);
      break;
    case FL_US:                                              // rayures et canton bleu
      for (int r = 0; r < h; r++) g.drawFastHLine(x0, y0 + r, w, r % 2 ? b : a);
      g.fillRect(x0, y0, 4, 3, d);
      break;
    case FL_CH: g.fillRect(x0, y0, w, h, a); g.fillRect(x0 + 4, y0 + 1, 2, 4, b); g.fillRect(x0 + 3, y0 + 2, 4, 2, b); break;
    case FL_CA: g.fillRect(x0, y0, w, h, b); g.fillRect(x0, y0, 2, h, a); g.fillRect(x0 + 8, y0, 2, h, a);
                g.fillRect(x0 + 4, y0 + 2, 2, 2, a); break;
    case FL_ES: g.fillRect(x0, y0, w, h, b); g.fillRect(x0, y0, w, 1, a); g.fillRect(x0, y0 + 5, w, 1, a); break;
    case FL_PT: g.fillRect(x0, y0, 4, h, a); g.fillRect(x0 + 4, y0, 6, h, b); g.fillRect(x0 + 3, y0 + 2, 2, 2, c(g, 0xFFE900)); break;
    case FL_GR: for (int r = 0; r < h; r++) g.drawFastHLine(x0, y0 + r, w, r % 2 ? b : a);
                g.fillRect(x0, y0, 4, 3, a); g.drawFastVLine(x0 + 1, y0, 3, b); g.drawFastHLine(x0, y0 + 1, 4, b); break;
    case FL_CZ: g.fillRect(x0, y0, w, 3, a); g.fillRect(x0, y0 + 3, w, 3, b);
                g.fillTriangle(x0, y0, x0, y0 + h - 1, x0 + 4, y0 + 2, d); break;
    case FL_IL: g.fillRect(x0, y0, w, h, a); g.drawFastHLine(x0, y0, w, b); g.drawFastHLine(x0, y0 + h - 1, w, b);
                g.drawRect(x0 + 4, y0 + 2, 2, 2, b); break;
    case FL_BR: g.fillRect(x0, y0, w, h, a); g.fillTriangle(x0 + 1, y0 + 3, x0 + 5, y0, x0 + 9, y0 + 3, b);
                g.fillTriangle(x0 + 1, y0 + 3, x0 + 5, y0 + 5, x0 + 9, y0 + 3, b); g.fillRect(x0 + 4, y0 + 2, 2, 2, d); break;
    case FL_AU: g.fillRect(x0, y0, w, h, a); g.drawFastHLine(x0, y0 + 1, 4, d); g.drawFastVLine(x0 + 1, y0, 3, d);
                g.drawPixel(x0 + 7, y0 + 1, b); g.drawPixel(x0 + 8, y0 + 4, b); g.drawPixel(x0 + 2, y0 + 4, b); break;
    case FL_AE: g.fillRect(x0, y0, w, 2, a); g.fillRect(x0, y0 + 2, w, 2, b); g.fillRect(x0, y0 + 4, w, 2, d);
                g.fillRect(x0, y0, 3, h, c(g, 0xCE1126)); break;
    default: g.fillRect(x0, y0, w, h, a); g.fillRect(x0, y0 + 2, 3, 2, b); break;   // FL_PLAIN : fond + marque
  }
}
