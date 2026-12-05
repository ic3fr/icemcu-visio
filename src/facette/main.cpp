// ============================================================================
//  FACETTE 3D  —  formes 3D en facettes triangulaires, en rotation, pour
//  NiceMCU-32S 2.8IPS (fichier : facette-x.y.bin, reglages NVS "facette")
//
//  Comme PIXEL 3D, mais au lieu de points ce sont des FACETTES (triangles) qui
//  remplissent la surface. Chaque facette prend une couleur :
//    - RGB  : selon la position (cube de couleurs) ;
//    - ARC  : arc-en-ciel selon la hauteur ;
//    - UNIE : une seule couleur (celle du theme), le relief vient de l'ombrage.
//  Eclairage a plat (une normale par facette) : la lumiere revele le volume.
//  Option "Aretes" : le contour des triangles, pour un rendu « low-poly ».
//  Douze formes (sphere, cube, tore, cone, cylindre, diamant, sablier, vague,
//  coeur, torsade, superforme, pics), topologie commune : passage d'une forme a
//  l'autre par morphing (chaque sommet glisse vers sa place). Seul le carre de
//  la forme (230 x 230) est redessine, par bandes.
//
//  Toucher : balayer gauche / droite = forme suivante / precedente ;
//            glisser = faire tourner (avec elan) ;
//            option "Auto" : forme suivante toute seule (10 s, 30 s, 1 min) ;
//            un toucher = panneau d'infos ; double toucher = reglages (OK ferme) ;
//            appui long (5 s) = revenir au lanceur.
// ============================================================================
#include <Arduino.h>
#include <TFT_eSPI.h>
#include <Wire.h>
#include <Preferences.h>
#include "board_config.h"
#include "theme.h"
#include "touch.h"
#include "bootsel.h"
#include "version.h"
#include "gesture.h"
#include "dmenu.h"
#include "chime.h"
#include <esp_bt.h>
#include <Fonts/glcdfont.c>

static TFT_eSPI tft;

// ---- zone de rendu --------------------------------------------------------------
static const int BOX = 230;
static const int BX = (320 - BOX) / 2 + 20;
static const int BY = (240 - BOX) / 2;
static const int STRIP = 46;                         // 5 bandes de 46 lignes
static uint16_t* strip;

// ---- maillage : grille NU (autour, bouclee) x NV (du bas au haut) ----------------
// niveaux : nombre de facettes = NU * (NV-1) * 2
static const int NLV = 4;
static const int GNU[NLV] = { 16, 24, 32, 44 };
static const int GNV[NLV] = { 10, 14, 18, 24 };
static const char* LV_NAME[NLV] = { "288", "620", "1k", "2k" };
static int level = 1;
static int NU = 24, NV = 14, NVERT = 0, NFAC = 0;

static const float Q = 8192.0f, IQ = 1.0f / 8192.0f;
static int16_t *px, *py, *pz;                        // position modele actuelle (Q)
static int8_t  *tx, *ty, *tz;                        // position visee (forme choisie, 127 = 1,0)
static float   *vX, *vY, *vZ;                         // sommets en repere camera (apres rotation)
static int16_t *sx, *sy;                              // projection ecran (dans le carre)
static float   *fbuf;                                 // brouillon (3 floats / sommet) pour normaliser
static uint16_t *fcol;                                // couleur de chaque facette
static float    *fz;                                  // profondeur de chaque facette
static uint16_t *order;                               // ordre de dessin (fond -> avant)

static void freeAll(){
  void* P[] = { px, py, pz, tx, ty, tz, vX, vY, vZ, sx, sy, fbuf, fcol, fz, order };
  for (auto p : P) free(p);
  px = py = pz = nullptr; tx = ty = tz = nullptr; vX = vY = vZ = fbuf = fz = nullptr;
  sx = sy = nullptr; fcol = order = nullptr;
}
static bool allocMesh(int nu, int nv){
  int V = nu * nv, F = nu * (nv - 1) * 2;
  freeAll();
  px = (int16_t*)malloc(2 * V); py = (int16_t*)malloc(2 * V); pz = (int16_t*)malloc(2 * V);
  tx = (int8_t*)malloc(V); ty = (int8_t*)malloc(V); tz = (int8_t*)malloc(V);
  vX = (float*)malloc(4 * V); vY = (float*)malloc(4 * V); vZ = (float*)malloc(4 * V);
  sx = (int16_t*)malloc(2 * V); sy = (int16_t*)malloc(2 * V);
  fbuf = (float*)malloc(4 * 3 * V);
  fcol = (uint16_t*)malloc(2 * F); fz = (float*)malloc(4 * F); order = (uint16_t*)malloc(2 * F);
  void* P[] = { px, py, pz, tx, ty, tz, vX, vY, vZ, sx, sy, fbuf, fcol, fz, order };
  for (auto p : P) if (!p){ freeAll(); return false; }
  NU = nu; NV = nv; NVERT = V; NFAC = F;
  return true;
}
static void setLevel(int lv){
  lv = constrain(lv, 0, NLV - 1);
  while (!allocMesh(GNU[lv], GNV[lv])){
    Serial.printf("[facette] memoire insuffisante niveau %d (%u Ko)\n", lv, ESP.getFreeHeap() / 1024);
    if (lv == 0){ delay(50); continue; }
    lv--;
  }
  level = lv;
  Serial.printf("[facette] niveau %d : %d sommets, %d facettes, %u Ko libres\n", lv, NVERT, NFAC, ESP.getFreeHeap() / 1024);
}

// ---- etat / reglages -------------------------------------------------------------
static int mode = 0;                                 // 0 RGB, 1 ARC, 2 UNIE
static const char* MODE_NAME[3] = { "RGB", "ARC", "UNIE" };
static bool edgesOn = false;                          // contour des facettes
static Palette P;
static bool panelOn = true, menuOn = false;
static const int NAUTO = 4;
static const char* const AUTO_NAME[NAUTO] = { "Auto", "10 s", "30 s", "1 min" };
static const uint32_t AUTO_MS[NAUTO] = { 0, 10000, 30000, 60000 };
static int autoIdx = 0;
static uint32_t tShape = 0;
static DMenu menu = { "FACETTE 3D v" APP_VERSION, 5, { "RGB", "Arc", "Unie", "Aretes", "Auto" },
                      { true, false, false, false, false },
                      "FACETTES", NLV, { "288", "620", "1k", "2k" }, 1, false };

enum { SH_SPHERE = 0, SH_CUBE, SH_TORUS, SH_CONE, SH_CYL, SH_DIAMOND, SH_HOURGLASS,
       SH_WAVE, SH_HEART, SH_TWIST, SH_SUPER, SH_SPIKE, SH_N };
static const char* SHAPE_NAME[SH_N] = { "SPHERE", "CUBE", "TORE", "CONE", "CYLINDRE", "DIAMANT",
                                        "SABLIER", "VAGUE", "COEUR", "TORSADE", "SUPERFORME", "PICS" };
static int shape = 0;

// ---- couleurs ----------------------------------------------------------------------
static inline uint16_t rgb565(float r, float g, float b){
  int R = constrain((int)(r * 255), 0, 255), G = constrain((int)(g * 255), 0, 255), B = constrain((int)(b * 255), 0, 255);
  return (uint16_t)(((R & 0xF8) << 8) | ((G & 0xFC) << 3) | (B >> 3));
}
static void hue(float h, float& r, float& g, float& b){
  float k = h * 6.0f;
  r = constrain(fabsf(k - 3.0f) - 1.0f, 0.0f, 1.0f);
  g = constrain(2.0f - fabsf(k - 2.0f), 0.0f, 1.0f);
  b = constrain(2.0f - fabsf(k - 4.0f), 0.0f, 1.0f);
}

// ---- formes : sommet (x,y,z) pour u in [0,1) (autour) et v in [0,1] (bas->haut) ---
static float superF(float a, float m, float n1, float n2, float n3){
  float t = m * a / 4.0f;
  float p = powf(fabsf(cosf(t)), n2) + powf(fabsf(sinf(t)), n3);
  return powf(p, -1.0f / n1);
}
static void shapePoint(int sh, float u, float v, float& x, float& y, float& z){
  float au = u * 2.0f * PI;
  switch (sh){
    default:
    case SH_SPHERE: { float t = v * PI; x = sinf(t) * cosf(au); y = cosf(t); z = sinf(t) * sinf(au); } break;
    case SH_CUBE: {
      float t = v * PI, dx = sinf(t) * cosf(au), dy = cosf(t), dz = sinf(t) * sinf(au);
      float m = max(fabsf(dx), max(fabsf(dy), fabsf(dz))) + 1e-6f;
      x = dx / m; y = dy / m; z = dz / m;
    } break;
    case SH_TORUS: { float R = 0.66f, r = 0.30f, av = v * 2.0f * PI;
      x = (R + r * cosf(av)) * cosf(au); z = (R + r * cosf(av)) * sinf(au); y = r * sinf(av); } break;
    case SH_CONE: { float rad = (1.0f - v) * 0.8f; x = rad * cosf(au); z = rad * sinf(au); y = v * 1.6f - 0.8f; } break;
    case SH_CYL: { float rad = 0.6f; x = rad * cosf(au); z = rad * sinf(au); y = v * 1.5f - 0.75f; } break;
    case SH_DIAMOND: {
      float t = v * PI, dx = sinf(t) * cosf(au), dy = cosf(t), dz = sinf(t) * sinf(au);
      float m = fabsf(dx) + fabsf(dy) + fabsf(dz) + 1e-6f;
      x = dx / m; y = dy / m; z = dz / m;
    } break;
    case SH_HOURGLASS: { float rad = 0.12f + 0.62f * fabsf(2.0f * v - 1.0f);
      x = rad * cosf(au); z = rad * sinf(au); y = v * 1.7f - 0.85f; } break;
    case SH_WAVE: { float rad = v * 0.98f, h = 0.32f * cosf(rad * 9.0f) * expf(-rad * 1.7f);
      x = rad * cosf(au); z = rad * sinf(au); y = h; } break;
    case SH_HEART: {
      float st = sinf(au);
      float hx = 16.0f * st * st * st;
      float hy = 13.0f * cosf(au) - 5.0f * cosf(2 * au) - 2.0f * cosf(3 * au) - cosf(4 * au);
      float s = sinf(v * PI);
      x = hx / 17.0f * s; y = hy / 17.0f; z = cosf(v * PI) * 0.9f;
    } break;
    case SH_TWIST: { float R = 0.62f, r = 0.30f, av = v * 2.0f * PI, w = au + 3.0f * av;
      x = (R + r * cosf(w)) * cosf(av); z = (R + r * cosf(w)) * sinf(av); y = r * sinf(w); } break;
    case SH_SUPER: {
      float th = au - PI, ph = v * PI - PI / 2;
      float r1 = superF(th, 7, 0.2f, 1.7f, 1.7f), r2 = superF(ph, 7, 0.2f, 1.7f, 1.7f);
      r1 = min(r1, 3.0f); r2 = min(r2, 3.0f);
      x = r1 * cosf(th) * r2 * cosf(ph); y = r2 * sinf(ph); z = r1 * sinf(th) * r2 * cosf(ph);
    } break;
    case SH_SPIKE: { float t = v * PI;
      float rad = 0.72f + 0.26f * cosf(6.0f * au) * sinf(5.0f * t);
      x = rad * sinf(t) * cosf(au); y = rad * cosf(t); z = rad * sinf(t) * sinf(au); } break;
  }
}
static inline int8_t toT(float v){ return (int8_t)constrain((int)lroundf(v * 127.0f), -127, 127); }
// calcule la forme dans fbuf, la centre et la met a l'echelle du cube, puis -> tx,ty,tz
static void makeShape(int sh){
  float mn[3] = { 1e9f, 1e9f, 1e9f }, mx[3] = { -1e9f, -1e9f, -1e9f };
  for (int j = 0; j < NV; j++)
    for (int i = 0; i < NU; i++){
      float x, y, z;
      shapePoint(sh, i / (float)NU, j / (float)(NV - 1), x, y, z);
      int k = (j * NU + i) * 3; fbuf[k] = x; fbuf[k + 1] = y; fbuf[k + 2] = z;
      mn[0] = min(mn[0], x); mx[0] = max(mx[0], x); mn[1] = min(mn[1], y); mx[1] = max(mx[1], y);
      mn[2] = min(mn[2], z); mx[2] = max(mx[2], z);
    }
  float c[3] = { (mn[0] + mx[0]) / 2, (mn[1] + mx[1]) / 2, (mn[2] + mx[2]) / 2 };
  float rmax = 1e-6f;                                 // rayon max : la forme tient dans le carre quel que soit l'angle
  for (int n = 0; n < NVERT; n++){
    float dx = fbuf[n * 3] - c[0], dy = fbuf[n * 3 + 1] - c[1], dz = fbuf[n * 3 + 2] - c[2];
    rmax = max(rmax, sqrtf(dx * dx + dy * dy + dz * dz));
  }
  float sc = 0.80f / rmax;
  for (int n = 0; n < NVERT; n++){
    tx[n] = toT((fbuf[n * 3] - c[0]) * sc);
    ty[n] = toT((fbuf[n * 3 + 1] - c[1]) * sc);
    tz[n] = toT((fbuf[n * 3 + 2] - c[2]) * sc);
  }
}
static void initVerts(){
  makeShape(shape);
  for (int i = 0; i < NVERT; i++){ px[i] = tx[i] << 6; py[i] = ty[i] << 6; pz[i] = tz[i] << 6; }
}

static int explodeF = 0;
static const int EXPLODE_FRAMES = 14;
static void setShape(int sh){
  shape = (sh + SH_N) % SH_N;
  makeShape(shape);                                   // pas d'explosion : les sommets glissent (morphing)
  Serial.printf("[facette] %s\n", SHAPE_NAME[shape]);
}
static inline int16_t clampQ(int v){ return (int16_t)constrain(v, -30000, 30000); }
static void explode(){
  int k = EXPLODE_FRAMES - explodeF;
  for (int i = 0; i < NVERT; i++){
    uint32_t h = (uint32_t)i * 2654435761u;
    int jx = (int)((h >> 8) & 255) - 128, jy = (int)((h >> 16) & 255) - 128, jz = (int)(h >> 24) - 128;
    int sp = 3 + k;
    px[i] = clampQ(px[i] + (px[i] * sp >> 5) + jx * sp);
    py[i] = clampQ(py[i] + (py[i] * sp >> 5) + jy * sp);
    pz[i] = clampQ(pz[i] + (pz[i] * sp >> 5) + jz * sp);
  }
  explodeF--;
}
static void morph(){
  if (explodeF > 0){ explode(); return; }
  for (int i = 0; i < NVERT; i++){
    int d;
    d = (tx[i] << 6) - px[i]; px[i] += d / 8 + (d > 0) - (d < 0);
    d = (ty[i] << 6) - py[i]; py[i] += d / 8 + (d > 0) - (d < 0);
    d = (tz[i] << 6) - pz[i]; pz[i] += d / 8 + (d > 0) - (d < 0);
  }
}

// ---- rotation / projection ---------------------------------------------------------------
static float angX = 0.35f, angY = 0.0f;
static float velX = 0.010f, velY = 0.022f;
static const float BASE_VX = 0.010f, BASE_VY = 0.022f;

static void project(){
  float cx = cosf(angX), sxn = sinf(angX), cy = cosf(angY), syn = sinf(angY);
  const float R = 96.0f, D = 3.2f, half = BOX / 2.0f;
  for (int i = 0; i < NVERT; i++){
    float X = px[i] * IQ, Y = py[i] * IQ, Z = pz[i] * IQ;
    float x1 = X * cy + Z * syn, z1 = -X * syn + Z * cy;
    float y2 = Y * cx - z1 * sxn, z2 = Y * sxn + z1 * cx;
    vX[i] = x1; vY[i] = y2; vZ[i] = z2;
    float s = D / max(D - z2, 0.6f);
    sx[i] = (int16_t)(half + x1 * R * s);
    sy[i] = (int16_t)(half - y2 * R * s);
  }
  // une facette = 2 triangles par cellule (i,j)-(i+1,j)-(i+1,j+1)-(i,j+1)
  static const float Lx = 0.40f, Ly = 0.52f, Lz = 0.76f;    // lumiere (vers l'avant, un peu en haut)
  uint32_t ct = P.text;
  float ur = ((ct >> 16) & 255) / 255.0f, ug = ((ct >> 8) & 255) / 255.0f, ub = (ct & 255) / 255.0f;
  int f = 0;
  for (int j = 0; j < NV - 1; j++){
    for (int i = 0; i < NU; i++){
      int i1 = (i + 1) % NU;
      int a = j * NU + i, b = j * NU + i1, c = (j + 1) * NU + i1, d = (j + 1) * NU + i;
      int tri[2][3] = { { a, b, c }, { a, c, d } };
      for (int t = 0; t < 2; t++){
        int A = tri[t][0], B = tri[t][1], C = tri[t][2];
        // normale (repere camera) pour l'ombrage a plat
        float ax = vX[B] - vX[A], ay = vY[B] - vY[A], az = vZ[B] - vZ[A];
        float bx = vX[C] - vX[A], by = vY[C] - vY[A], bz = vZ[C] - vZ[A];
        float nx = ay * bz - az * by, ny = az * bx - ax * bz, nz = ax * by - ay * bx;
        float nl = sqrtf(nx * nx + ny * ny + nz * nz) + 1e-6f;
        float dot = (nx * Lx + ny * Ly + nz * Lz) / nl;
        bool back = nz < 0;                                 // face arriere (interieur d'une forme ouverte)
        if (back) dot = -dot;
        float sh = 0.22f + 0.78f * (dot > 0 ? dot : 0.0f);
        if (back) sh *= 0.7f;
        float r, g, bl;
        if (mode == 0){                                     // RGB selon le centre (modele)
          float mxp = (px[A] + px[B] + px[C]) * IQ / 3.0f;
          float myp = (py[A] + py[B] + py[C]) * IQ / 3.0f;
          float mzp = (pz[A] + pz[B] + pz[C]) * IQ / 3.0f;
          r = (mxp + 1) * 0.5f; g = (myp + 1) * 0.5f; bl = (mzp + 1) * 0.5f;
        } else if (mode == 1){                              // arc-en-ciel selon la hauteur
          float myp = (py[A] + py[B] + py[C]) * IQ / 3.0f;
          hue(constrain((myp + 1) * 0.5f, 0.0f, 0.999f), r, g, bl);
        } else { r = ur; g = ug; bl = ub; }                 // couleur unie (theme)
        fcol[f] = rgb565(r * sh, g * sh, bl * sh);
        fz[f] = (vZ[A] + vZ[B] + vZ[C]) * 0.3333f;
        f++;
      }
    }
  }
  // tri par profondeur (fond -> avant) : tri par paquets sur z (-1..1)
  static uint16_t cnt[64];
  memset(cnt, 0, sizeof(cnt));
  for (int i = 0; i < NFAC; i++){
    int k = (int)constrain((fz[i] + 1.1f) * 29.0f, 0.0f, 63.0f);
    cnt[k]++;
  }
  uint16_t start[64], acc = 0;
  for (int k = 0; k < 64; k++){ start[k] = acc; acc += cnt[k]; }
  for (int i = 0; i < NFAC; i++){
    int k = (int)constrain((fz[i] + 1.1f) * 29.0f, 0.0f, 63.0f);
    order[start[k]++] = i;
  }
}

// ---- rasterisation d'une facette dans la bande [y0, y0+STRIP) --------------------
static inline void spanRow(int y, int xL, int xR, uint16_t c, int y0){
  if (y < y0 || y >= y0 + STRIP || y < 0 || y >= BOX) return;
  if (xL < 0) xL = 0; if (xR >= BOX) xR = BOX - 1;
  if (xL > xR) return;
  uint16_t* row = strip + (y - y0) * BOX + xL;
  for (int x = xL; x <= xR; x++) *row++ = c;
}
static void fillTri(int x0, int yy0, int x1, int yy1, int x2, int yy2, uint16_t c, int y0){
  // tri des sommets par y
  if (yy1 < yy0){ int a; a = yy0; yy0 = yy1; yy1 = a; a = x0; x0 = x1; x1 = a; }
  if (yy2 < yy0){ int a; a = yy0; yy0 = yy2; yy2 = a; a = x0; x0 = x2; x2 = a; }
  if (yy2 < yy1){ int a; a = yy1; yy1 = yy2; yy2 = a; a = x1; x1 = x2; x2 = a; }
  if (yy2 == yy0) return;
  int yTop = max(yy0, y0), yBot = min(yy2, y0 + STRIP - 1);
  for (int y = yTop; y <= yBot; y++){
    // bord long (0->2)
    int xa = x0 + (x2 - x0) * (y - yy0) / (yy2 - yy0);
    int xb;
    if (y < yy1 && yy1 != yy0) xb = x0 + (x1 - x0) * (y - yy0) / (yy1 - yy0);
    else if (yy2 != yy1)       xb = x1 + (x2 - x1) * (y - yy1) / (yy2 - yy1);
    else                        xb = x1;
    if (xa <= xb) spanRow(y, xa, xb, c, y0); else spanRow(y, xb, xa, c, y0);
  }
}
static void stripLine(int ax, int ay, int bx, int by, uint16_t c, int y0){
  int dx = abs(bx - ax), sxp = ax < bx ? 1 : -1;
  int dy = -abs(by - ay), syp = ay < by ? 1 : -1, err = dx + dy;
  for (;;){
    if (ay >= y0 && ay < y0 + STRIP && ax >= 0 && ax < BOX && ay >= 0 && ay < BOX)
      strip[(ay - y0) * BOX + ax] = c;
    if (ax == bx && ay == by) break;
    int e2 = 2 * err;
    if (e2 >= dy){ err += dy; ax += sxp; }
    if (e2 <= dx){ err += dx; ay += syp; }
  }
}

static void render(){
  uint16_t edge = rgb565(0.06f, 0.06f, 0.08f);
  for (int y0 = 0; y0 < BOX; y0 += STRIP){
    for (int i = 0; i < BOX * STRIP; i++) strip[i] = 0x0000;
    for (int n = 0; n < NFAC; n++){
      int f = order[n];
      int a, b, c2;
      // retrouver les 3 sommets de la facette f
      int cell = f >> 1, t = f & 1, j = cell / NU, i = cell % NU, i1 = (i + 1) % NU;
      int A = j * NU + i, B = j * NU + i1, C = (j + 1) * NU + i1, D = (j + 1) * NU + i;
      if (t == 0){ a = A; b = B; c2 = C; } else { a = A; b = C; c2 = D; }
      int ya = sy[a], yb = sy[b], yc = sy[c2];
      int ymin = min(ya, min(yb, yc)), ymax = max(ya, max(yb, yc));
      if (ymax < y0 || ymin >= y0 + STRIP) continue;
      int xmin = min(sx[a], min(sx[b], sx[c2])), xmax = max(sx[a], max(sx[b], sx[c2]));
      if (xmax - xmin > BOX || ymax - ymin > BOX) continue;   // triangle demesure (securite)
      fillTri(sx[a], ya, sx[b], yb, sx[c2], yc, fcol[f], y0);
      if (edgesOn){
        stripLine(sx[a], ya, sx[b], yb, edge, y0);
        stripLine(sx[b], yb, sx[c2], yc, edge, y0);
        stripLine(sx[c2], yc, sx[a], ya, edge, y0);
      }
    }
    tft.startWrite();
    tft.setAddrWindow(BX, BY + y0, BOX, STRIP);
    tft.pushColors(strip, BOX * STRIP, true);
    tft.endWrite();
  }
}

static void drawInfo(float fps){
  if (!panelOn) return;
  uint16_t cT = tft.color565((P.text >> 16) & 255, (P.text >> 8) & 255, P.text & 255);
  uint16_t cD = tft.color565((P.dim >> 16) & 255, (P.dim >> 8) & 255, P.dim & 255);
  char b[16];
  tft.setTextDatum(TL_DATUM);
  tft.setTextColor(cD, TFT_BLACK); tft.drawString("FACETTE 3D", 2, 6, 1);
  tft.setTextColor(cT, TFT_BLACK);
  snprintf(b, sizeof(b), "%-10s", SHAPE_NAME[shape]); tft.drawString(b, 2, 14, 1);
  snprintf(b, sizeof(b), "%d  ", NFAC); tft.drawString(b, 2, 24, 2);
  tft.setTextColor(cD, TFT_BLACK); tft.drawString("facettes", 2, 42, 1);
  tft.setTextColor(cT, TFT_BLACK);
  snprintf(b, sizeof(b), "%.0f  ", fps); tft.drawString(b, 2, 62, 2);
  tft.setTextColor(cD, TFT_BLACK); tft.drawString("img/s", 2, 80, 1);
  tft.setTextColor(cT, TFT_BLACK);
  snprintf(b, sizeof(b), "%-6s", MODE_NAME[mode]); tft.drawString(b, 2, 100, 1);
  tft.setTextColor(cD, TFT_BLACK);
  tft.drawString("balayer:", 2, 170, 1);    tft.drawString("forme", 2, 180, 1);
  tft.drawString("2 touchers:", 2, 194, 1); tft.drawString("reglages", 2, 204, 1);
  tft.drawString("appui 5 s:", 2, 218, 1);  tft.drawString("lanceur", 2, 228, 1);
}

void setup(){
  Serial.begin(921600);
  bootReturnToLauncherNext();
  bootClaimName("facette");
  chimePlay();
  setCpuFrequencyMhz(240);
  directInit(tft);
  esp_bt_controller_mem_release(ESP_BT_MODE_BTDM);
  P = PALS[themeLoad()];
  strip = (uint16_t*)malloc(BOX * STRIP * sizeof(uint16_t));
  panelOn = panelLoad();
  { Preferences pr; pr.begin("facette", true);
    level = constrain((int)pr.getUChar("lv", 1), 0, NLV - 1);
    mode = constrain((int)pr.getUChar("mode", 0), 0, 2);
    edgesOn = pr.getBool("edges", false);
    autoIdx = constrain((int)pr.getUChar("auto", 0), 0, NAUTO - 1); pr.end(); }
  setLevel(level);
  menu.choice = level;
  initVerts();
  drawInfo(0);
  Serial.printf("[facette] pret, %d facettes, %u Ko libres\n", NFAC, ESP.getFreeHeap() / 1024);
}

void loop(){
  static uint32_t tFps = 0, frames = 0;
  static bool down = false;
  static int lx = 0, ly = 0, x0 = 0, y0 = 0;
  static uint32_t t0 = 0;
  static Gesture g;

  int x = 0, y = 0;
  bool now = touchReadLandscape(x, y);
  g.delayTap = !menuOn;
  GestEvt ev = g.feed(now, x, y);
  if (now && !down){ down = true; lx = x0 = x; ly = y0 = y; t0 = millis(); }
  else if (now && down){
    int dx = x - lx, dy = y - ly;
    if (abs(dx) + abs(dy) > 2){ velY = dx * 0.012f; velX = dy * 0.012f; }
    lx = x; ly = y;
  } else if (!now && down){
    down = false;
    int dx = lx - x0, dy = ly - y0;
    if (!menuOn && millis() - t0 < 600 && abs(dx) > 70 && abs(dx) > 2 * abs(dy)){
      setShape(shape + (dx < 0 ? 1 : -1)); tShape = millis();
      velX = BASE_VX; velY = BASE_VY; drawInfo(0);
    }
  }
  if (ev == GE_LONG) bootOpenLauncherMenu();
  if (menuOn){
    if (ev == GE_TAP || ev == GE_DOUBLE){
      int r = dmenuTap(menu, g.tapX, g.tapY);
      if (r == DM_CLOSE){ menuOn = false; tft.fillScreen(TFT_BLACK); drawInfo(0); return; }
      if (r == DM_THEME || r == DM_BRIGHT){ P = PALS[themeLoad()]; directBacklight(); }
      if (r >= DM_OPT0 && r < DM_OPT0 + 3){              // coloration : un seul choix
        mode = r - DM_OPT0;
        for (int i = 0; i < 3; i++) menu.optOn[i] = i == mode;
        Preferences pr; pr.begin("facette", false); pr.putUChar("mode", mode); pr.end();
      }
      if (r == DM_OPT0 + 3){                              // aretes
        edgesOn = menu.optOn[3];
        Preferences pr; pr.begin("facette", false); pr.putBool("edges", edgesOn); pr.end();
      }
      if (r == DM_OPT0 + 4){                              // auto : duree suivante
        autoIdx = (autoIdx + 1) % NAUTO;
        menu.optName[4] = AUTO_NAME[autoIdx]; menu.optOn[4] = autoIdx > 0; tShape = millis();
        Preferences pr; pr.begin("facette", false); pr.putUChar("auto", autoIdx); pr.end();
      }
      if (r == DM_CHOICE){                                // nombre de facettes
        setLevel(menu.choice);
        Preferences pr; pr.begin("facette", false); pr.putUChar("lv", level); pr.end();
        initVerts();
      }
      if (r != DM_NONE) dmenuDraw(tft, menu);
    }
    delay(15);
    return;
  }
  if (ev == GE_TAP){
    panelOn = !panelOn; panelSave(panelOn);
    if (panelOn) drawInfo(0); else tft.fillRect(0, 0, BX, 240, TFT_BLACK);
  }
  if (ev == GE_DOUBLE){
    menuOn = true;
    for (int i = 0; i < 3; i++) menu.optOn[i] = i == mode;
    menu.optOn[3] = edgesOn;
    menu.optName[4] = AUTO_NAME[autoIdx]; menu.optOn[4] = autoIdx > 0;
    menu.choice = level;
    dmenuDraw(tft, menu);
    return;
  }
  if (!down){ velX += (BASE_VX - velX) * 0.03f; velY += (BASE_VY - velY) * 0.03f; }
  angX += velX; angY += velY;
  if (AUTO_MS[autoIdx] && millis() - tShape >= AUTO_MS[autoIdx]){ tShape = millis(); setShape(shape + 1); drawInfo(0); }

  morph();
  project();
  render();

  frames++;
  uint32_t t = millis();
  if (t - tFps >= 500){
    float fps = frames * 1000.0f / (t - tFps);
    drawInfo(fps);
    tFps = t; frames = 0;
  }
}
