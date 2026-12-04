// ============================================================================
//  vecmap.cpp  —  Dessin de la carte vectorielle, par bandes, dans un sprite
// ============================================================================
#include "vecmap.h"
#include "sdview.h"
#include "theme.h"
#include <SD.h>

static const int W = 320, H = 240;
static long sX0, sY0;
static double sZ;
static uint8_t sTheme;
static double sLat0, sLat1, sLon0, sLon1;           // bornes de la vue (degres)

// villes retenues pour cette vue (placement sans chevauchement)
static const int MAX_LBL = 40;
static int16_t lx[MAX_LBL], ly[MAX_LBL];
static int16_t lIdx[MAX_LBL];
static int nLbl = 0;

static uint32_t mix(uint32_t a, uint32_t b, float k){
  int r = ((a >> 16) & 255) * k + ((b >> 16) & 255) * (1 - k);
  int g = ((a >> 8) & 255) * k + ((b >> 8) & 255) * (1 - k);
  int bl = (a & 255) * k + (b & 255) * (1 - k);
  return (r << 16) | (g << 8) | bl;
}
static uint16_t c565(uint32_t h){ return ((h >> 8) & 0xF800) | ((h >> 5) & 0x07E0) | ((h >> 3) & 0x001F); }

static uint16_t colKind[4], colBg, colTownBig, colTown, colDot;

static void setColors(){
  const Palette& P = PALS[sTheme];
  if (sTheme == TH_COLOR){
    colBg = c565(0x04070C);
    colKind[VK_COAST] = c565(0x3A8FD8); colKind[VK_BORDER] = c565(0x8E8E93);
    colKind[VK_RIVER] = c565(0x255C96); colKind[VK_ROAD] = c565(0x8A5E22);
    colTownBig = c565(0xEDEDED); colTown = c565(0x9A9AA0); colDot = c565(0xFFD60A);
  } else {
    colBg = c565(P.bg);
    colKind[VK_COAST] = c565(mix(P.text, P.bg, 0.65f)); colKind[VK_BORDER] = c565(mix(P.text, P.bg, 0.45f));
    colKind[VK_RIVER] = c565(mix(P.text, P.bg, 0.32f)); colKind[VK_ROAD] = c565(mix(P.text, P.bg, 0.24f));
    colTownBig = c565(mix(P.text, P.bg, 0.85f)); colTown = c565(mix(P.text, P.bg, 0.5f)); colDot = c565(mix(P.text, P.bg, 0.7f));
  }
}

static double pxToLon(double px, double z){ return px / (256.0 * pow(2.0, z)) * 360.0 - 180.0; }
static double pyToLat(double py, double z){
  double n = PI * (1.0 - 2.0 * py / (256.0 * pow(2.0, z)));
  return atan(sinh(n)) * 180.0 / PI;
}

static inline void proj(int32_t lat, int32_t lon, int& x, int& y){
  x = (int)(lonToPx(lon * 1e-5, sZ) - sX0);
  y = (int)(latToPy(lat * 1e-5, sZ) - sY0);
}

// villes affichees selon l'echelle (zoom : 10 km ~ 10,7 ; 20 km ~ 9,7 ; 30 km ~ 9,1 ;
// 50 km ~ 8,4 ; 100 km ~ 7,4). Les communes de 1 000 a 5 000 habitants ne sont dans
// la carte qu'autour de chez soi (scripts/add_small_towns.py).
static uint32_t townMinPop(double z){
  return z >= 9.5 ? 1000 : z >= 9.0 ? 3000 : z >= 8.2 ? 8000 : z >= 7.5 ? 20000 : 50000;
}

static void placeTowns(){
  nLbl = 0;
  static int16_t rx0[MAX_LBL], ry0[MAX_LBL], rx1[MAX_LBL], ry1[MAX_LBL];
  uint32_t minPop = townMinPop(sZ);
  for (int i = 0; i < VEC_TOWN_N && nLbl < MAX_LBL; i++){
    const VecTown& t = VEC_TOWNS[i];
    if (t.pop < minPop) break;                         // triees par population
    double la = t.lat * 1e-5, lo = t.lon * 1e-5;
    if (la < sLat0 || la > sLat1 || lo < sLon0 || lo > sLon1) continue;
    int x, y; proj(t.lat, t.lon, x, y);
    int w = strlen(t.name) * 6;
    int a0 = x - 3, b0 = y - 5, a1 = x + 5 + w, b1 = y + 5;
    if (a1 > W - 2){ a0 = x - 5 - w; a1 = x + 3; }     // etiquette a gauche si trop a droite
    bool clash = false;
    for (int k = 0; k < nLbl && !clash; k++)
      clash = a0 < rx1[k] && a1 > rx0[k] && b0 < ry1[k] && b1 > ry0[k];
    if (clash) continue;
    rx0[nLbl] = a0; ry0[nLbl] = b0; rx1[nLbl] = a1; ry1[nLbl] = b1;
    lx[nLbl] = x; ly[nLbl] = y; lIdx[nLbl] = i;
    nLbl++;
  }
}

static void drawBand(TFT_eSprite& s, int oy, int bh){
  s.fillSprite(colBg);
  int lod = sZ < 7.6 ? 1 : 0;                         // trace simplifie de loin
  int32_t la0 = sLat0 * 1e5, la1 = sLat1 * 1e5, lo0 = sLon0 * 1e5, lo1 = sLon1 * 1e5;
  // ordre : autoroutes, fleuves, frontieres, cotes (les plus importants dessus)
  static const uint8_t ORDER[4] = { VK_ROAD, VK_RIVER, VK_BORDER, VK_COAST };
  for (uint8_t kind : ORDER){
    if (kind == VK_ROAD && sZ < 7) continue;            // trop charge de loin
    uint16_t c = colKind[kind];
    for (int i = 0; i < VEC_LINE_N; i++){
      const VecLine& L = VEC_LINES[i];
      if (L.kind != kind || L.lod != lod) continue;
      if (L.lat1 < la0 || L.lat0 > la1 || L.lon1 < lo0 || L.lon0 > lo1) continue;
      const int32_t* p = VEC_PTS + L.start * 2;
      int px, py; proj(p[0], p[1], px, py);
      for (int k = 1; k < L.n; k++){
        int qx, qy; proj(p[2 * k], p[2 * k + 1], qx, qy);
        if (!((py < oy && qy < oy) || (py >= oy + bh && qy >= oy + bh)))
          s.drawLine(px, py - oy, qx, qy - oy, c);
        px = qx; py = qy;
      }
    }
  }
  s.setTextFont(1);
  s.setTextDatum(ML_DATUM);
  for (int k = 0; k < nLbl; k++){
    if (ly[k] < oy - 8 || ly[k] > oy + bh + 8) continue;
    const VecTown& t = VEC_TOWNS[lIdx[k]];
    bool big = t.pop >= townMinPop(sZ) * 4;
    int x = lx[k], y = ly[k] - oy;
    s.fillRect(x - 1, y - 1, big ? 3 : 2, big ? 3 : 2, colDot);
    s.setTextColor(big ? colTownBig : colTown);
    int w = strlen(t.name) * 6;
    if (x + 5 + w > W - 2){ s.setTextDatum(MR_DATUM); s.drawString(t.name, x - 4, y); s.setTextDatum(ML_DATUM); }
    else s.drawString(t.name, x + 4, y);
  }
}

bool vecBuildView(TFT_eSprite& spr, long x0, long y0, double z, uint8_t theme,
                  void (*rowCb)(int y, int h, uint16_t* px)){
  sX0 = x0; sY0 = y0; sZ = z; sTheme = theme;
  setColors();
  sLon0 = pxToLon(x0 - 20, z); sLon1 = pxToLon(x0 + W + 20, z);
  sLat1 = pyToLat(y0 - 20, z); sLat0 = pyToLat(y0 + H + 20, z);
  placeTowns();
  sdviewClose();
  File out = sdviewSdOk() ? SD.open("/avions/view.raw", FILE_WRITE) : File();
  bool ok = (bool)out;
  int bh = spr.height();
  uint16_t* buf = (uint16_t*)spr.getPointer();
  for (int oy = 0; oy < H; oy += bh){
    drawBand(spr, oy, bh);
    for (int i = 0; i < W * bh; i++) buf[i] = (buf[i] >> 8) | (buf[i] << 8);   // sprite -> ordre natif
    if (out) out.write((uint8_t*)buf, W * bh * 2);
    if (rowCb) rowCb(oy, bh, buf);
  }
  if (out) out.close();
  Serial.printf("[avions] carte vectorielle zoom %.2f : %d villes\n", z, nLbl);
  return ok;
}
