// ============================================================================
//  splashfx.cpp  (commun : lanceur et applications)
//
//  L'image (320x240) est decoupee en 40 x 30 blocs de 8x8 px, chacun reduit a
//  sa couleur moyenne. Au toucher, une onde de choc part du doigt : les blocs
//  s'envolent (les plus proches d'abord et plus vite), retombent, retrecissent.
//  Chaque image est rendue par bandes de 40 lignes puis poussee a l'ecran.
// ============================================================================
#include "splashfx.h"
#include "display.h"

static const int BS = 8;                    // taille d'un bloc
static const int BW = 320 / BS, BH = 240 / BS, NB = BW * BH;   // 40 x 30 = 1200
static const int STRIP = 40;                // hauteur d'une bande de rendu

static const uint32_t LONG_PRESS_MS = 1500; // appui long -> menu du lanceur
static const float    SHOCK_PX_S    = 650;  // vitesse de l'onde de choc
static const float    LIFE_S        = 0.95f;// duree de vol d'un bloc
static const float    GRAVITY       = 900;  // px/s2

struct Blk { float x, y, vx, vy, delay; uint16_t c; };
static Blk* blk = nullptr;
static uint16_t* strip = nullptr;

static inline uint16_t avg565(uint32_t r, uint32_t g, uint32_t b, int n){
  r /= n; g /= n; b /= n;
  return (uint16_t)((r << 11) | (g << 5) | b);
}

static bool allocBuffers(){
  if (!blk)   blk   = (Blk*)malloc(sizeof(Blk) * NB);
  if (!strip) strip = (uint16_t*)malloc(320 * STRIP * sizeof(uint16_t));
  return blk && strip;
}

bool splashShow(SplashRowsFn read){
  if (!allocBuffers()) return false;
  for (int y = 0; y < 240; y += STRIP){
    if (!read(y, strip, STRIP)) return false;
    displayPushRgb565(0, y, 320, STRIP, strip);
  }
  return true;
}

bool splashPrepare(SplashRowsFn read){
  if (!allocBuffers()) return false;
  uint16_t* rows = strip;                    // 8 lignes suffisent : on reutilise la bande
  for (int by = 0; by < BH; by++){
    if (!read(by * BS, rows, BS)) return false;
    for (int bx = 0; bx < BW; bx++){
      uint32_t r = 0, g = 0, b = 0;
      for (int yy = 0; yy < BS; yy++)
        for (int xx = 0; xx < BS; xx++){
          uint16_t p = rows[yy * 320 + bx * BS + xx];
          r += p >> 11; g += (p >> 5) & 63; b += p & 31;
        }
      Blk& k = blk[by * BW + bx];
      k.x = bx * BS; k.y = by * BS;
      k.c = avg565(r, g, b, BS * BS);
    }
  }
  return true;
}

void splashRelease(){
  free(blk);   blk = nullptr;
  free(strip); strip = nullptr;
}

SplashResult splashWaitTouch(int& x, int& y){
  // ignore un doigt deja pose au demarrage
  int tx, ty;
  while (displayTouchRead(tx, ty)) delay(20);
  uint32_t tDown = 0;
  bool down = false;
  for (;;){
    bool now = displayTouchRead(tx, ty);
    if (now && !down){ down = true; tDown = millis(); x = tx; y = ty; }
    if (now && down && millis() - tDown >= LONG_PRESS_MS) return SPLASH_LONG;
    if (!now && down) return SPLASH_TAP;
    delay(15);
  }
}

// rend une image complete de l'animation (t en secondes)
static void renderFrame(float t, bool& alive){
  alive = false;
  for (int sy = 0; sy < 240; sy += STRIP){
    memset(strip, 0, 320 * STRIP * sizeof(uint16_t));
    for (int i = 0; i < NB; i++){
      const Blk& k = blk[i];
      float age = t - k.delay;
      float px = k.x, py = k.y, size = BS - 1;     // 1 px d'ecart : effet "pixels"
      if (age > 0){
        if (age >= LIFE_S) continue;
        px += k.vx * age;
        py += k.vy * age + 0.5f * GRAVITY * age * age;
        size = (BS - 1) * (1.0f - age / LIFE_S);
      }
      alive = true;
      int s = (int)(size + 0.5f);
      if (s <= 0) continue;
      int x0 = (int)px + (BS - 1 - s) / 2, y0 = (int)py + (BS - 1 - s) / 2;
      int x1 = x0 + s, y1 = y0 + s;
      if (y1 <= sy || y0 >= sy + STRIP || x1 <= 0 || x0 >= 320) continue;
      if (x0 < 0) x0 = 0; if (x1 > 320) x1 = 320;
      if (y0 < sy) y0 = sy; if (y1 > sy + STRIP) y1 = sy + STRIP;
      for (int yy = y0; yy < y1; yy++){
        uint16_t* row = strip + (yy - sy) * 320;
        for (int xx = x0; xx < x1; xx++) row[xx] = k.c;
      }
    }
    displayPushRgb565(0, sy, 320, STRIP, strip);
  }
}

void splashExplode(int x, int y){
  if (!blk || !strip) return;
  for (int i = 0; i < NB; i++){
    Blk& k = blk[i];
    float dx = k.x + BS / 2 - x, dy = k.y + BS / 2 - y;
    float d = sqrtf(dx * dx + dy * dy) + 1.0f;
    float speed = 140 + 520 * (1.0f - fminf(d, 400) / 400) + (esp_random() % 120);
    k.vx = dx / d * speed + ((int)(esp_random() % 120) - 60);
    k.vy = dy / d * speed + ((int)(esp_random() % 120) - 60) - 160;   // petit saut vers le haut
    k.delay = d / SHOCK_PX_S;
  }
  bool alive = true;
  renderFrame(-1, alive);                // l'image se "pixellise"
  delay(120);
  uint32_t t0 = millis(), frames = 0;
  while (alive){
    float t = (millis() - t0) / 1000.0f;
    renderFrame(t, alive);
    frames++;
    if (t > 3.0f) break;                 // securite
  }
  memset(strip, 0, 320 * STRIP * sizeof(uint16_t));
  for (int sy = 0; sy < 240; sy += STRIP) displayPushRgb565(0, sy, 320, STRIP, strip);
  Serial.printf("[splash] explosion : %lu images en %lu ms\n",
                (unsigned long)frames, (unsigned long)(millis() - t0));
}
