// ============================================================================
//  holo.cpp
// ============================================================================
#include "holo.h"
#include "theme.h"
#include <TFT_eSPI.h>

extern "C" {
extern const float HOLO_SCALE;
extern const int HOLO_LEVELS, HOLO_NODE_N, HOLO_EDGE_N, HOLO_CONT_EYE, HOLO_CONT_MOUTH;
extern const int HOLO_SKIN_COUNT[], HOLO_SKIN_OFFSET[];
extern const int8_t HOLO_SKIN[], HOLO_SKIN_NRM[], HOLO_NODE[], HOLO_NODE_NRM[], HOLO_CONT[];
extern const uint16_t HOLO_EDGE[];
}

static const int S = 240, STRIP = 40;
static uint8_t* fb = nullptr;                    // lumiere accumulee (0..255)
static uint8_t* cfb = nullptr;                   // teinte du dernier point ecrit (mode RGB)
static uint16_t* strip = nullptr;
static uint16_t lut[256];                        // degrade du theme (mode theme)
static uint8_t gam[256];                         // courbe de contraste (mode RGB)
static uint8_t palR[256], palG[256], palB[256];  // teintes de l'image (arc-en-ciel x humeur)
static float sinTab[256];
static int16_t* nX = nullptr; static int16_t* nY = nullptr; static uint8_t* nVis = nullptr;
static int level = 1;

// reperes du scan (unites du modele, 1,7 de haut)
static const float MOUTH_Y = -0.29f, EYE_Y = 0.19f;

static uint16_t c565(float r, float g, float b){
  int R = constrain((int)r, 0, 255), G = constrain((int)g, 0, 255), B = constrain((int)b, 0, 255);
  return ((R & 0xF8) << 8) | ((G & 0xFC) << 3) | (B >> 3);
}
static inline float fsin(float x){ return sinTab[(int)(x * 40.743665f) & 255]; }   // x en radians

void holoSetTheme(uint8_t th){
  float st[5][4];
  if (th == TH_COLOR){
    const float C[5][4] = { {0, 0, 0, 0}, {0.25f, 2, 22, 60}, {0.55f, 15, 120, 190}, {0.8f, 80, 215, 255}, {1, 230, 255, 255} };
    memcpy(st, C, sizeof(st));
  } else {
    uint32_t t = PALS[th].text;
    float r = (t >> 16) & 255, g = (t >> 8) & 255, b = t & 255;
    const float K[5][2] = { {0, 0.0f}, {0.25f, 0.10f}, {0.55f, 0.45f}, {0.8f, 0.85f}, {1, 1} };
    for (int i = 0; i < 5; i++){
      float k = K[i][1], w = i == 4 ? 0.8f : 0;
      st[i][0] = K[i][0]; st[i][1] = r * k * (1 - w) + 255 * w; st[i][2] = g * k * (1 - w) + 255 * w; st[i][3] = b * k * (1 - w) + 255 * w;
    }
  }
  for (int v = 0; v < 256; v++){
    float x = powf(v / 255.0f, 1.5f); int k = 0;      // contraste : les faibles lueurs s'effacent
    while (k < 3 && x > st[k + 1][0]) k++;
    float u = (x - st[k][0]) / (st[k + 1][0] - st[k][0]);
    lut[v] = c565(st[k][1] + (st[k + 1][1] - st[k][1]) * u, st[k][2] + (st[k + 1][2] - st[k][2]) * u, st[k][3] + (st[k + 1][3] - st[k][3]) * u);
  }
}

bool holoBegin(uint8_t th){
  if (!fb) fb = (uint8_t*)malloc(S * S);
  if (!cfb) cfb = (uint8_t*)malloc(S * S);
  if (!strip) strip = (uint16_t*)malloc(S * STRIP * 2);
  if (!nX){ nX = (int16_t*)malloc(HOLO_NODE_N * 2); nY = (int16_t*)malloc(HOLO_NODE_N * 2); nVis = (uint8_t*)malloc(HOLO_NODE_N); }
  holoSetTheme(th);
  for (int v = 0; v < 256; v++) gam[v] = (uint8_t)(255 * powf(v / 255.0f, 1.5f));
  for (int i = 0; i < 256; i++) sinTab[i] = sinf(i * 2 * PI / 256);
  return fb && cfb && strip && nX && nY && nVis;
}

void holoSetLevel(int l){ level = constrain(l, 0, HOLO_LEVELS - 1); }
int holoPoints(){ return HOLO_SKIN_COUNT[level]; }

static uint8_t curHue = 0;
static inline void addPx(int x, int y, int v){
  if ((unsigned)x >= (unsigned)S || (unsigned)y >= (unsigned)S) return;
  int o = y * S + x;
  int s = fb[o] + v; fb[o] = s > 255 ? 255 : s;
  cfb[o] = curHue;
}
static inline uint8_t hueIdx(float x, float y){ return (uint8_t)(rgbHue(x, y) / 0.82f * 255); }

static void addLine(int x0, int y0, int x1, int y1, int v){     // Bresenham, lumiere ajoutee
  int dx = abs(x1 - x0), dy = -abs(y1 - y0), sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1, err = dx + dy;
  for (int n = 0; n < 200; n++){
    addPx(x0, y0, v);
    if (x0 == x1 && y0 == y1) break;
    int e2 = 2 * err;
    if (e2 >= dy){ err += dy; x0 += sx; }
    if (e2 <= dx){ err += dx; y0 += sy; }
  }
}

// deformation du visage : machoire, bouche, sourire, ondulation de la parole
static inline bool deform(float& x, float& y, float& z, const HoloAnim& a){
  float dm = y - MOUTH_Y;
  if (fabsf(dm) > 0.45f) return true;                          // loin de la bouche : rien a faire
  if (z > 0.25f && fabsf(x) < 0.26f){
    if (dm < 0 && dm > -0.16f){                                // machoire qui s'abaisse
      float w = 1 - fabsf(x) / 0.26f;
      y -= a.mouth * 0.07f * w * min(1.0f, -dm / 0.04f);
    }
    if (fabsf(dm) < 0.07f){                                    // coins de la bouche
      float c = x / 0.13f;
      y += a.smile * 0.03f * c * c * (1 - fabsf(dm) / 0.07f) - a.smile * 0.006f;
      if (fabsf(dm) < a.mouth * 0.04f && fabsf(x) < 0.12f) return false;   // la bouche ouverte reste sombre
    }
  }
  if (a.talk > 0.02f){                                         // ondulation autour de la bouche
    float r = fabsf(x) + fabsf(dm);
    z += a.talk * 0.012f * fsin(r * 22 - a.t * 14);
  }
  return true;
}

struct Rot { float cy, sy, cp, sp; };
static inline void project(const Rot& R, float x, float y, float z, int& X, int& Y){
  float x1 = x * R.cy + z * R.sy, z1 = -x * R.sy + z * R.cy;
  float y2 = y * R.cp - z1 * R.sp, z2 = y * R.sp + z1 * R.cp;
  float s = 3.2f / (3.2f - z2);
  X = (int)(120 + x1 * 120 * s); Y = (int)(118 - y2 * 120 * s);
}

void holoRender(TFT_eSPI& tft, int x0, const HoloAnim& a){
  if (!fb) return;
  memset(fb, 0, S * S);
  if (a.rgb)                                                   // palette de l'image : arc-en-ciel x humeur
    for (int k = 0; k < 256; k++){
      float r, g, b; rainbow(k / 255.0f * 0.82f, r, g, b);
      r += (a.mood.r - r) * a.mood.amt; g += (a.mood.g - g) * a.mood.amt; b += (a.mood.b - b) * a.mood.amt;
      palR[k] = r * 255; palG[k] = g * 255; palB[k] = b * 255;
    }
  Rot R = { cosf(a.yaw), sinf(a.yaw), cosf(a.pitch), sinf(a.pitch) };
  const float Lx = -0.35f, Ly = 0.35f, Lz = 0.87f;               // lumiere (en haut a gauche, devant)
  float gain = 1 + 0.35f * a.talk;                              // la lueur augmente quand il parle
  const float inv = 1.0f / HOLO_SCALE, invn = 1.0f / 127;
  // plus la peau est dense, moins chaque point compte (meme lumiere d'ensemble)
  float kSkin = 255 * gain * min(1.0f, 11000.0f / HOLO_SKIN_COUNT[level]);
  // ---- peau : points fins eclaires, seulement la face tournee vers l'ecran ----
  const int8_t* P = HOLO_SKIN + 3 * HOLO_SKIN_OFFSET[level];
  const int8_t* Nn = HOLO_SKIN_NRM + 3 * HOLO_SKIN_OFFSET[level];
  for (int i = 0, n = HOLO_SKIN_COUNT[level]; i < n; i++){
    float nx = Nn[3 * i] * invn, ny = Nn[3 * i + 1] * invn, nz = Nn[3 * i + 2] * invn;
    float nx1 = nx * R.cy + nz * R.sy, nz1 = -nx * R.sy + nz * R.cy;
    float ny2 = ny * R.cp - nz1 * R.sp, nz2 = ny * R.sp + nz1 * R.cp;
    if (nz2 < -0.05f) continue;                                // face cachee
    float x = P[3 * i] * inv, y = P[3 * i + 1] * inv, z = P[3 * i + 2] * inv;
    curHue = hueIdx(x, y);
    if (!deform(x, y, z, a)) continue;
    int X, Y; project(R, x, y, z, X, Y);
    float lam = max(0.0f, nx1 * Lx + ny2 * Ly + nz2 * Lz);
    float rim = 1 - min(nz2, 1.0f); rim = rim * rim * rim;
    addPx(X, Y, (int)((0.55f * lam * lam * lam + 0.30f * rim + 0.04f) * kSkin));
  }
  // ---- noeuds et liens ----
  for (int i = 0; i < HOLO_NODE_N; i++){
    float x = HOLO_NODE[3 * i] * inv, y = HOLO_NODE[3 * i + 1] * inv, z = HOLO_NODE[3 * i + 2] * inv;
    float nx = HOLO_NODE_NRM[3 * i] * invn, ny = HOLO_NODE_NRM[3 * i + 1] * invn, nz = HOLO_NODE_NRM[3 * i + 2] * invn;
    float nz1 = -nx * R.sy + nz * R.cy, nz2 = ny * R.sp + nz1 * R.cp;
    nVis[i] = nz2 > 0.1f && deform(x, y, z, a);
    int X, Y; project(R, x, y, z, X, Y);
    nX[i] = X; nY[i] = Y;
  }
  int lv = (int)(13 * gain);
  for (int e = 0; e < HOLO_EDGE_N; e++){
    int p = HOLO_EDGE[2 * e], q = HOLO_EDGE[2 * e + 1];
    if (!(nVis[p] && nVis[q])) continue;
    curHue = hueIdx(HOLO_NODE[3 * p] * inv, HOLO_NODE[3 * p + 1] * inv);
    addLine(nX[p], nY[p], nX[q], nY[q], lv);
  }
  int nv = (int)(110 * gain);
  for (int i = 0; i < HOLO_NODE_N; i++) if (nVis[i]){
    curHue = hueIdx(HOLO_NODE[3 * i] * inv, HOLO_NODE[3 * i + 1] * inv);
    addPx(nX[i], nY[i], nv);
  }
  // ---- contours des yeux et de la bouche (option) ----
  if (a.contours){
    int cv = (int)(150 * gain);
    for (int part = 0; part < 3; part++){
      int start = part < 2 ? part * HOLO_CONT_EYE : 2 * HOLO_CONT_EYE;
      int n = part < 2 ? HOLO_CONT_EYE : HOLO_CONT_MOUTH;
      int px = -1, py = 0;
      for (int k = 0; k <= n; k++){
        int j = start + (k % n);
        float x = HOLO_CONT[3 * j] * inv, y = HOLO_CONT[3 * j + 1] * inv, z = HOLO_CONT[3 * j + 2] * inv;
        if (part < 2) y = EYE_Y + (y - EYE_Y) * a.eyeOpen;       // clignement / yeux grands ouverts
        else {                                                  // levres : sourire, ouverture
          float c = x / 0.13f;
          y += a.smile * 0.03f * c * c - a.smile * 0.006f;
          if (y < MOUTH_Y) y -= a.mouth * 0.05f * max(0.0f, 1 - fabsf(x) / 0.16f);
        }
        if (-x * R.sy + z * R.cy < 0.15f){ px = -1; continue; } // partie tournee vers l'arriere : cachee
        curHue = hueIdx(x, y);
        int X, Y; project(R, x, y, z, X, Y);
        if (px >= 0) addLine(px, py, X, Y, cv);
        px = X; py = Y;
      }
    }
  }
  // ---- envoi a l'ecran, par bandes ----
  for (int y0 = 0; y0 < S; y0 += STRIP){
    const uint8_t* src = fb + y0 * S;
    if (!a.rgb) for (int i = 0; i < S * STRIP; i++) strip[i] = lut[src[i]];
    else {                                                   // couleur = teinte x lumiere, le plus fort vire au blanc
      const uint8_t* hue = cfb + y0 * S;
      for (int i = 0; i < S * STRIP; i++){
        int I = gam[src[i]];
        if (!I){ strip[i] = 0; continue; }                   // fond noir
        int k = hue[i], w = I > 170 ? (I - 170) * 2 : 0;
        int r = (palR[k] * I >> 8) + w, g = (palG[k] * I >> 8) + w, b = (palB[k] * I >> 8) + w;
        if (r > 255) r = 255; if (g > 255) g = 255; if (b > 255) b = 255;
        strip[i] = ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3);
      }
    }
    tft.startWrite();
    tft.setAddrWindow(x0, y0, S, STRIP);
    tft.pushColors(strip, S * STRIP, true);
    tft.endWrite();
  }
}
