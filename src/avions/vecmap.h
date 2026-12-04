// ============================================================================
//  vecmap.h  —  Carte vectorielle embarquee (cotes, frontieres, fleuves,
//  autoroutes, villes) : aucun telechargement. Donnees : vecdata.c, genere
//  par scripts/make_vecmap.py (Natural Earth + GeoNames).
// ============================================================================
#pragma once
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { VK_COAST = 0, VK_BORDER, VK_RIVER, VK_ROAD };

typedef struct {
  uint8_t kind;          // VK_*
  uint8_t lod;           // 0 detaille, 1 simplifie (zooms larges)
  uint16_t n;            // nombre de points
  uint32_t start;        // premier point dans VEC_PTS (en points)
  int32_t lat0, lat1, lon0, lon1;   // boite englobante (x 1e5)
} VecLine;

typedef struct {
  int32_t lat, lon;      // x 1e5
  uint32_t pop;
  const char* name;      // sans accents
} VecTown;

extern const int32_t VEC_PTS[];
extern const VecLine VEC_LINES[];
extern const int VEC_LINE_N;
extern const VecTown VEC_TOWNS[];
extern const int VEC_TOWN_N;

#ifdef __cplusplus
}

#include <TFT_eSPI.h>
// Compose la vue vectorielle (320 x 240) dans /avions/view.raw, bande par bande
// dans le sprite fourni. x0, y0 : coin haut-gauche en pixels globaux (zoom z).
bool vecBuildView(TFT_eSprite& spr, long x0, long y0, double z, uint8_t theme,
                  void (*rowCb)(int y, int h, uint16_t* px));
#endif
