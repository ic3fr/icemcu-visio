// ============================================================================
//  PIXEL 3D (ex-FORMES)  —  formes 3D en points RGB, en rotation, pour
//  NiceMCU-32S 2.8IPS (fichier : forme-x.y.bin, reglages NVS "forme")
//
//  300 a 10 000 points poses sur une forme (sphere, cube, pyramide, tore, ADN,
//  galaxie, noeud de trefle, ruban de Mobius, coeur, tornade, Saturne, atome,
//  attracteur de Lorenz, coquillage, vague, etoile),
//  colores selon leur position (cube RGB), projetes en perspective, ombres
//  selon la profondeur. Passage d'une forme a l'autre par morphing : chaque
//  point glisse vers sa place dans la forme suivante. Seul le carre de la
//  forme (230 x 230) est redessine, par bandes.
//
//  Toucher : balayer vers la gauche / la droite = forme suivante / precedente ;
//            glisser lentement = faire tourner (avec elan) ;
//            option "Auto" : forme suivante toute seule (10 s, 30 s ou 1 min) ;
//            un toucher = afficher / masquer le panneau d'infos ;
//            double toucher = parametres (nombre de points, coloration
//            RGB / arc / theme), fermes par OK ; couleurs et luminosite : lanceur ;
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
#include <Fonts/glcdfont.c>                    // police 5x7 (table "font") pour ecrire dans la bande

static TFT_eSPI tft;

// ---- zone de rendu --------------------------------------------------------------
static const int BOX = 230;                         // carre contenant la forme
static const int BX = (320 - BOX) / 2 + 20;         // decale a droite : place pour l'info
static const int BY = (240 - BOX) / 2;
static const int STRIP = 46;                        // 5 bandes de 46 lignes
static uint16_t* strip;

// ---- points -----------------------------------------------------------------------
static const int NMAX = 10000;                      // nombre de points : choisi dans le menu
static const int NC = 7;
static const int NCHOICE[NC] = { 300, 600, 900, 1600, 2000, 5000, 10000 };
static int N = 900;                                 // points affiches
// tableaux reserves a la demande : 18 octets par point (10 000 points ~ 180 Ko).
// Position actuelle en entiers 16 bits (Q = 8192 pour 1,0) ; position visee sur
// 8 bits (127 pour 1,0 : ~0,8 pixel d'ecart, invisible)
static const float Q = 8192.0f, IQ = 1.0f / 8192.0f;
static int16_t *px, *py, *pz;                       // position actuelle
static int8_t *tx, *ty, *tz;                        // position visee (forme choisie)
static int16_t *sx, *sy;                            // projection a l'ecran (dans la zone)
static uint8_t *zb;                                 // tranche de profondeur (bits 0-3) et taille du point (bits 4-5)
static uint16_t *col, *order;                       // couleur ombree, ordre de dessin (fond -> avant)

static bool allocPoints(int n){
  void** P[] = { (void**)&px, (void**)&py, (void**)&pz, (void**)&sx, (void**)&sy, (void**)&col,
                 (void**)&order, (void**)&tx, (void**)&ty, (void**)&tz, (void**)&zb };
  const size_t S[] = { 2, 2, 2, 2, 2, 2, 2, 1, 1, 1, 1 };   // les plus gros d'abord
  for (auto p : P){ free(*p); *p = nullptr; }
  for (int i = 0; i < 11; i++){
    *P[i] = malloc(S[i] * n);
    if (!*P[i]){
      Serial.printf("[formes] bloc %d refuse (%u Ko libres, bloc max %u Ko)\n", i, ESP.getFreeHeap() / 1024,
                    heap_caps_get_largest_free_block(MALLOC_CAP_8BIT) / 1024);
      for (auto p : P){ free(*p); *p = nullptr; }
      return false;
    }
  }
  return true;
}
// reserve n points ; si la memoire manque, on essaie moins
static void setCount(int n){
  while (!allocPoints(n)){
    Serial.printf("[formes] memoire insuffisante pour %d points\n", n);
    n = n > 5000 ? 5000 : 2000;
  }
  N = n;
  Serial.printf("[formes] %d points, %u Ko libres\n", N, ESP.getFreeHeap() / 1024);
}

static int mode = 0;                                // 0 RGB, 1 arc-en-ciel, 2 theme
static const char* MODE_NAME[3] = {"RGB", "ARC", "THEME"};
static Palette P;
static bool panelOn = true;                           // panneau d'infos (option du menu)
static bool menuOn = false;
static bool formulaOn = false;                      // formule de la forme (option du menu)
// changement de forme automatique : bouton du menu qui passe d'une duree a l'autre
static const int NAUTO = 4;
static const char* const AUTO_NAME[NAUTO] = { "Auto", "10 s", "30 s", "1 min" };
static const uint32_t AUTO_MS[NAUTO] = { 0, 10000, 30000, 60000 };
static int autoIdx = 0;
static uint32_t tShape = 0;                         // dernier changement de forme
static DMenu menu = { "PIXEL 3D v" APP_VERSION, 5, { "RGB", "Arc", "Theme", "Formule", "Auto" }, { true, false, false, false, false },
                      "NOMBRE DE POINTS", NC, { "300", "600", "900", "1600", "2000", "5000", "10k" }, 2, false };

enum { SH_SPHERE = 0, SH_CUBE, SH_PYRAMID, SH_TORUS, SH_DNA, SH_GALAXY,
       SH_KNOT, SH_MOBIUS, SH_HEART, SH_TORNADO, SH_SATURN, SH_ATOM, SH_LORENZ, SH_SHELL,
       SH_WAVE, SH_STAR, SH_N };
static const char* SHAPE_NAME[SH_N] = { "SPHERE", "CUBE", "PYRAMIDE", "TORE", "ADN", "GALAXIE",
                                        "NOEUD", "MOBIUS", "COEUR", "TORNADE", "SATURNE", "ATOME",
                                        "LORENZ", "COQUILLE", "VAGUE", "ETOILE" };
static int shape = 0;

// formules affichees (option du menu), texte CP437 (police 5x7 de l'ecran)
static const char* const FORMULA[SH_N][3] = {
  { "x\xFD" " + y\xFD" " + z\xFD" " = 1", "points : spirale de Fibonacci", "\xE9" "(i) = i\xFA" "\xE3" "(3 - \xFB" "5)" },   // SPHERE
  { "max(|x|, |y|, |z|) = a", "6 faces carr\x82" "es, c\x93" "t\x82" " 2a", "" },   // CUBE
  { "|x|, |z| \xF3" " b(1 - t)", "y = yb + t\xFA" "h,  0 \xF3" " t \xF3" " 1", "" },   // PYRAMIDE
  { "(\xFB" "(x\xFD" " + z\xFD" ") - R)\xFD" " + y\xFD" " = r\xFD" "", "R = 0,66   r = 0,28", "" },   // TORE
  { "x = R cos t,  z = R sin t", "y = k\xFA" "t ; brin 2 : t + \xE3" "", "" },   // ADN
  { "bras : \xE9" " = 3,2\xE3" "\xFA" "r + (0 ou \xE3" ")", "bulbe : r < 0,18", "" },   // GALAXIE
  { "x = sin t + 2 sin 2t", "y = cos t - 2 cos 2t", "z = -sin 3t   (tr\x8A" "fle)" },   // NOEUD
  { "x = (1 + v cos(u/2)) cos u", "y = v sin(u/2)", "z = (1 + v cos(u/2)) sin u" },   // MOBIUS
  { "x = 16 sin^3 t", "y = 13cos t - 5cos 2t", "    - 2cos 3t - cos 4t" },   // COEUR
  { "r = 0,08 + 0,78 t\xFD" "", "\xE9" " = 26\xE3" "\xFA" "t,  y = 1,8 t", "" },   // TORNADE
  { "plan\x8A" "te : x\xFD" " + y\xFD" " + z\xFD" " = r\xFD" "", "anneaux : 0,66 < r < 0,98", "inclin\x82" "s de 26\xF8" "" },   // SATURNE
  { "orbites : x = a cos t, y = b sin t", "3 ellipses tourn\x82" "es de 60\xF8" "", "" },   // ATOME
  { "dx/dt = \xE5" "(y - x)", "dy/dt = x(28 - z) - y", "dz/dt = xy - \xE1" "\xFA" "z  (\xE5" "=10 \xE1" "=8/3)" },   // LORENZ
  { "R = e^(0,09 u)", "x = R(1 + 0,75 cos v) cos u", "y = R(0,75 sin v - 0,35 u)" },   // COQUILLE
  { "y = 0,32 cos(9r)\xFA" "e^(-1,6 r)", "r = \xFB" "(x\xFD" " + z\xFD" ")", "" },   // VAGUE
  { "10 sommets : r = 0,95 / 0,38", "\xE9" "k = \xE3" "/2 + k\xFA" "\xE3" "/5", "\x82" "paisseur 0,3" },   // ETOILE
};

static inline uint16_t rgb565(float r, float g, float b){
  int R = constrain((int)(r * 255), 0, 255), G = constrain((int)(g * 255), 0, 255), B = constrain((int)(b * 255), 0, 255);
  return (uint16_t)(((R & 0xF8) << 8) | ((G & 0xFC) << 3) | (B >> 3));
}

static void hue(float h, float& r, float& g, float& b){         // h 0..1
  float k = h * 6.0f;
  r = constrain(fabsf(k - 3.0f) - 1.0f, 0.0f, 1.0f);
  g = constrain(2.0f - fabsf(k - 2.0f), 0.0f, 1.0f);
  b = constrain(2.0f - fabsf(k - 4.0f), 0.0f, 1.0f);
}

// ---- formes : N points dans le cube -1..1 -----------------------------------------------
static uint32_t rngState = 12345;
static float rnd(){ rngState = rngState * 1664525u + 1013904223u; return (rngState >> 8) / 16777216.0f; }   // 0..1

static inline int8_t toT(float v){ return (int8_t)constrain((int)lroundf(v * 127.0f), -127, 127); }
static void put(int& n, float x, float y, float z){ if (n < N){ tx[n] = toT(x); ty[n] = toT(y); tz[n] = toT(z); n++; } }
static void makeShape(int sh){
  int n = 0;
  rngState = 12345 + sh;
  switch (sh){
    case SH_SPHERE: {                                   // spirale de Fibonacci
      const float golden = PI * (3.0f - sqrtf(5.0f));
      for (int i = 0; i < N; i++){
        float y = 1.0f - 2.0f * (i + 0.5f) / N, r = sqrtf(1.0f - y * y), a = golden * i;
        put(n, cosf(a) * r, y, sinf(a) * r);
      }
    } break;
    case SH_CUBE: {                                     // 6 faces, grille g x g
      const float h = 0.62f;
      int g = max(3, (int)sqrtf(N / 6.0f));
      for (int f = 0; f < 6; f++)
        for (int i = 0; i < g * g; i++){
          float u = ((i % g) / (float)(g - 1) * 2 - 1) * h, v = ((i / g) / (float)(g - 1) * 2 - 1) * h;
          int ax = f / 2; float w = (f % 2) ? h : -h;
          if (ax == 0) put(n, w, u, v); else if (ax == 1) put(n, u, w, v); else put(n, u, v, w);
        }
      for (int e = 0; n < N; e++){                       // le reste sur les aretes verticales
        int m = max(2, (N - 6 * g * g) / 4);
        float t = (e % m) / (float)max(1, m - 1) * 2 - 1; int k = (e / m) % 4;
        put(n, (k & 1) ? h : -h, t * h, (k & 2) ? h : -h);
      }
    } break;
    case SH_PYRAMID: {                                  // base carree + 4 faces triangulaires
      const float b = 0.62f, yb = -0.55f, ya = 0.80f;
      int gb = max(3, (int)sqrtf(N * 0.11f));
      for (int i = 0; i < gb * gb; i++) put(n, ((i % gb) / (float)(gb - 1) * 2 - 1) * b, yb, ((i / gb) / (float)(gb - 1) * 2 - 1) * b);
      int perFace = (N - gb * gb) / 4;
      int R = max(3, (int)((sqrtf(8.0f * perFace + 1) - 1) / 2));     // R(R+1)/2 ~ points par face
      const float C[4][2] = { {-b, -b}, {b, -b}, {b, b}, {-b, b} };
      for (int f = 0; f < 4; f++){
        const float* p0 = C[f]; const float* p1 = C[(f + 1) % 4];
        for (int r = 0; r < R; r++)                                    // rangees vers le sommet
          for (int k = 0; k <= R - 1 - r; k++){
            float a = r / (float)(R - 1), t = (R - 1 - r) ? k / (float)(R - 1 - r) : 0.5f;
            float x = (p0[0] + (p1[0] - p0[0]) * t) * (1 - a), z = (p0[1] + (p1[1] - p0[1]) * t) * (1 - a);
            put(n, x, yb + (ya - yb) * a, z);
          }
      }
    } break;
    case SH_TORUS: {                                    // anneau : nu x nv
      const float R = 0.66f, r = 0.28f;
      int nv = max(6, (int)sqrtf(N / 1.44f)), nu = N / nv;
      for (int i = 0; i < nu; i++)
        for (int j = 0; j < nv; j++){
          float u = i * 2 * PI / nu, v = j * 2 * PI / nv;
          put(n, (R + r * cosf(v)) * cosf(u), r * sinf(v), (R + r * cosf(v)) * sinf(u));
        }
    } break;
    case SH_DNA: {                                      // double helice + barreaux
      const float R = 0.42f;
      int S = N / 3;                                    // points par brin ; le dernier tiers : barreaux
      for (int i = 0; i < S; i++){
        float t = i / (float)(S - 1), y = t * 1.9f - 0.95f, a = t * 4 * PI;
        put(n, R * cosf(a), y, R * sinf(a));
        put(n, R * cosf(a + PI), y, R * sinf(a + PI));
      }
      for (int k = 0; n < N; k++){
        int per = max(4, (N - 2 * S) / 30);             // 30 barreaux
        int rung = k / per; float t = (rung % 30 + 0.5f) / 30.0f, y = t * 1.9f - 0.95f, a = t * 4 * PI;
        float s = (k % per) / (float)(per - 1) * 2 - 1;
        put(n, R * cosf(a) * s, y, R * sinf(a) * s);
      }
    } break;
    case SH_GALAXY: {                                   // bulbe + 2 bras spiraux, disque fin
      for (int i = 0; i < N / 5; i++){
        float r = 0.18f * powf(rnd(), 0.6f), a = rnd() * 2 * PI, e = (rnd() - 0.5f) * PI;
        put(n, r * cosf(a) * cosf(e), r * sinf(e) * 0.6f, r * sinf(a) * cosf(e));
      }
      while (n < N){
        float t = rnd(), arm = (n & 1) ? PI : 0;
        float r = 0.15f + 0.85f * t, a = arm + t * 3.2f * PI + (rnd() - 0.5f) * 0.5f;
        put(n, r * cosf(a), (rnd() - 0.5f) * 0.06f, r * sinf(a));
      }
    } break;
    case SH_KNOT: {                                     // noeud de trefle : tube autour de la courbe
      int M = N / 8;
      for (int i = 0; i < M; i++){
        float t = i * 2 * PI / M;
        float cx = sinf(t) + 2 * sinf(2 * t), cy = cosf(t) - 2 * cosf(2 * t), cz = -sinf(3 * t);
        float dx = cosf(t) + 4 * cosf(2 * t), dy = -sinf(t) + 4 * sinf(2 * t), dz = -3 * cosf(3 * t);
        float L = sqrtf(dx * dx + dy * dy + dz * dz); dx /= L; dy /= L; dz /= L;
        float ux = -dy, uy = dx, uz = 0; float ul = sqrtf(ux * ux + uy * uy) + 1e-6f; ux /= ul; uy /= ul;
        float vx = dy * uz - dz * uy, vy = dz * ux - dx * uz, vz = dx * uy - dy * ux;
        for (int k = 0; k < 8; k++){
          float a = k * 2 * PI / 8, r = 0.35f;
          put(n, (cx + r * (cosf(a) * ux + sinf(a) * vx)) / 3.3f,
                 (cy + r * (cosf(a) * uy + sinf(a) * vy)) / 3.3f,
                 (cz + r * (cosf(a) * uz + sinf(a) * vz)) / 3.3f);
        }
      }
    } break;
    case SH_MOBIUS: {                                   // ruban de Mobius : une seule face
      int nv = max(5, (int)sqrtf(N / 4.0f)), nu = N / nv;
      for (int i = 0; i < nu; i++)
        for (int j = 0; j < nv; j++){
          float u = i * 2 * PI / nu, v = (j / (float)(nv - 1) * 2 - 1) * 0.35f;
          float r = 0.62f + v * cosf(u / 2);
          put(n, r * cosf(u), v * sinf(u / 2), r * sinf(u));
        }
    } break;
    case SH_HEART: {                                    // coeur : 13 tranches du contour classique
      for (int k = -6; k <= 6; k++){
        float sc = sqrtf(1 - (k / 7.0f) * (k / 7.0f));
        int per = N / 13;
        for (int i = 0; i < per; i++){
          float t = i * 2 * PI / per, st = sinf(t);
          float x = 16 * st * st * st, y = 13 * cosf(t) - 5 * cosf(2 * t) - 2 * cosf(3 * t) - cosf(4 * t);
          put(n, x / 18.0f * sc, y / 18.0f * sc + 0.08f, k * 0.06f);
        }
      }
    } break;
    case SH_TORNADO: {                                  // tornade : spirale qui s'evase vers le haut
      for (int i = 0; i < N; i++){
        float t = i / (float)(N - 1), a = t * 26 * PI;
        float r = 0.08f + 0.78f * t * t;
        put(n, r * cosf(a), t * 1.8f - 0.9f, r * sinf(a));
      }
    } break;
    case SH_SATURN: {                                   // planete + anneaux inclines
      const float tilt = 0.45f, ct = cosf(tilt), st = sinf(tilt);
      int S = N * 55 / 100;
      const float golden = PI * (3.0f - sqrtf(5.0f));
      for (int i = 0; i < S; i++){
        float y = 1.0f - 2.0f * (i + 0.5f) / S, r = sqrtf(1.0f - y * y), a = golden * i;
        put(n, cosf(a) * r * 0.48f, y * 0.48f, sinf(a) * r * 0.48f);
      }
      while (n < N){
        float rr = 0.66f + 0.32f * sqrtf(rnd()), a = rnd() * 2 * PI;
        if (rr > 0.84f && rr < 0.87f) continue;          // division de Cassini
        float x = rr * cosf(a), z = rr * sinf(a);
        put(n, x, -z * st, z * ct);
      }
    } break;
    case SH_ATOM: {                                     // noyau + 3 orbites d'electrons
      int S = N / 4;
      for (int i = 0; i < S; i++){                      // noyau : boules serrees
        float r = 0.16f * cbrtf(rnd()), a = rnd() * 2 * PI, e = acosf(2 * rnd() - 1);
        put(n, r * sinf(e) * cosf(a), r * cosf(e), r * sinf(e) * sinf(a));
      }
      int per = (N - S) / 3;
      for (int o = 0; o < 3; o++){
        float rot = o * PI / 3, cr = cosf(rot), sr = sinf(rot), tl = 0.5f;
        for (int i = 0; i < per; i++){
          float t = i * 2 * PI / per;
          float x = 0.95f * cosf(t), y = 0.32f * sinf(t), z = 0;
          float y1 = y * cosf(tl), z1 = y * sinf(tl);     // inclinaison puis rotation autour de y
          put(n, x * cr + z1 * sr, y1, -x * sr + z1 * cr);
        }
      }
    } break;
    case SH_LORENZ: {                                   // attracteur etrange de Lorenz
      float x = 0.1f, y = 0, z = 0;
      const float dt = 0.004f;
      for (int i = 0; i < 2000; i++){ float dx = 10 * (y - x), dy = x * (28 - z) - y, dz = x * y - 8.0f / 3 * z; x += dx * dt; y += dy * dt; z += dz * dt; }
      int step = max(1, (int)(36.0f / dt / N));         // 36 unites de temps, reparties sur les points
      for (int i = 0; i < N; i++){
        for (int k = 0; k < step; k++){ float dx = 10 * (y - x), dy = x * (28 - z) - y, dz = x * y - 8.0f / 3 * z; x += dx * dt; y += dy * dt; z += dz * dt; }
        put(n, x / 27.0f * 0.92f, (z - 25.0f) / 27.0f * 0.92f, y / 27.0f * 0.92f);   // x, y +/-27 ; z 0..50
      }
    } break;
    case SH_SHELL: {                                    // coquillage en spirale (surface)
      int nv = max(6, (int)sqrtf(N / 5.0f)), nu = N / nv;
      float mn[3] = { 1e9, 1e9, 1e9 }, mx[3] = { -1e9, -1e9, -1e9 }, sc = 1, c[3] = { 0, 0, 0 };
      for (int pass = 0; pass < 2; pass++){             // 1er passage : boite englobante ; 2e : points
        for (int i = 0; i < nu; i++)
          for (int j = 0; j < nv; j++){
            float u = i / (float)nu * 6 * PI, v = j * 2 * PI / nv;
            float R = expf(0.09f * u), w = R * (1 + 0.75f * cosf(v));
            float q[3] = { w * cosf(u), R * (0.75f * sinf(v)) - 0.35f * u * R, w * sinf(u) };
            if (pass == 0) for (int k = 0; k < 3; k++){ mn[k] = min(mn[k], q[k]); mx[k] = max(mx[k], q[k]); }
            else put(n, (q[0] - c[0]) * sc, (q[1] - c[1]) * sc, (q[2] - c[2]) * sc);
          }
        float half = 0;
        for (int k = 0; k < 3; k++){ c[k] = (mn[k] + mx[k]) / 2; half = max(half, (mx[k] - mn[k]) / 2); }
        sc = 0.92f / half;
      }
    } break;
    case SH_WAVE: {                                     // ondes circulaires sur une surface
      int g = max(6, (int)sqrtf(N));
      for (int i = 0; i < g && n < N; i++)
        for (int j = 0; j < g && n < N; j++){
          float x = i / (float)(g - 1) * 1.8f - 0.9f, z = j / (float)(g - 1) * 1.8f - 0.9f;
          float r = sqrtf(x * x + z * z);
          put(n, x, 0.32f * cosf(r * 9) * expf(-r * 1.6f), z);
        }
    } break;
    case SH_STAR: {                                     // etoile a 5 branches en relief
      float vx[10], vy[10];
      for (int k = 0; k < 10; k++){ float a = PI / 2 + k * PI / 5, r = (k & 1) ? 0.38f : 0.95f; vx[k] = r * cosf(a); vy[k] = r * sinf(a); }
      auto inside = [&](float x, float y){               // point dans l'etoile (pair-impair)
        bool c = false;
        for (int i = 0, j = 9; i < 10; j = i++)
          if (((vy[i] > y) != (vy[j] > y)) && (x < (vx[j] - vx[i]) * (y - vy[i]) / (vy[j] - vy[i]) + vx[i])) c = !c;
        return c;
      };
      int faces = N * 70 / 100;
      while (n < faces){                                // deux faces, epaisseur 0,3
        float x = rnd() * 1.9f - 0.95f, y = rnd() * 1.9f - 0.95f;
        if (inside(x, y)) put(n, x, y, (n & 1) ? 0.15f : -0.15f);
      }
      int m = 0;
      while (n < N){                                    // tranche : le long du contour
        int k = m % 10; float t = rnd(); m++;
        float x = vx[k] + (vx[(k + 1) % 10] - vx[k]) * t, y = vy[k] + (vy[(k + 1) % 10] - vy[k]) * t;
        put(n, x, y, rnd() * 0.3f - 0.15f);
      }
    } break;
  }
  for (int k = 0; n < N; k++){ tx[n] = tx[k]; ty[n] = ty[k]; tz[n] = tz[k]; n++; }   // complement
}

static void initPoints(){
  makeShape(shape);
  for (int i = 0; i < N; i++){ px[i] = tx[i] << 6; py[i] = ty[i] << 6; pz[i] = tz[i] << 6; }   // 127 -> 8128
}

static int explodeF = 0;                            // images d'explosion restantes
static const int EXPLODE_FRAMES = 14;               // ~0,5 s : les points jaillissent, puis se regroupent

static void setShape(int sh){
  shape = (sh + SH_N) % SH_N;
  explodeF = EXPLODE_FRAMES;
  makeShape(shape);                                   // les points glissent vers la nouvelle forme
  Serial.printf("[formes] %s\n", SHAPE_NAME[shape]);
}

// explosion : chaque point file vers l'exterieur, de plus en plus vite ; la direction
// vient de sa position, plus un petit ecart propre au point (sans memoire en plus)
static inline int16_t clampQ(int v){ return (int16_t)constrain(v, -30000, 30000); }
static void explode(){
  int k = EXPLODE_FRAMES - explodeF;                  // 0, 1, 2... : acceleration
  for (int i = 0; i < N; i++){
    uint32_t h = (uint32_t)i * 2654435761u;
    int jx = (int)((h >> 8) & 255) - 128, jy = (int)((h >> 16) & 255) - 128, jz = (int)(h >> 24) - 128;
    int sp = 3 + k;                                   // pas : 3/32 puis plus
    px[i] = clampQ(px[i] + (px[i] * sp >> 5) + jx * sp);
    py[i] = clampQ(py[i] + (py[i] * sp >> 5) + jy * sp);
    pz[i] = clampQ(pz[i] + (pz[i] * sp >> 5) + jz * sp);
  }
  explodeF--;
}

// morphing : chaque point se rapproche de sa place (12 % du chemin par image)
static void morph(){
  if (explodeF > 0){ explode(); return; }
  for (int i = 0; i < N; i++){                        // entiers : 1/8 du chemin (+ arrondi)
    int d;
    d = (tx[i] << 6) - px[i]; px[i] += d / 8 + (d > 0) - (d < 0);
    d = (ty[i] << 6) - py[i]; py[i] += d / 8 + (d > 0) - (d < 0);
    d = (tz[i] << 6) - pz[i]; pz[i] += d / 8 + (d > 0) - (d < 0);
  }
}

// ---- tactile ------------------------------------------------------------------------

// ---- rotation / projection ---------------------------------------------------------------
static float angX = 0.35f, angY = 0.0f;
static float velX = 0.010f, velY = 0.022f;           // radians par image
static const float BASE_VX = 0.010f, BASE_VY = 0.022f;

static void project(){
  float cx = cosf(angX), sxn = sinf(angX), cy = cosf(angY), syn = sinf(angY);
  const float R = 96.0f, D = 3.2f;
  const float half = BOX / 2.0f;
  // profondeur -> 16 paquets pour dessiner du fond vers l'avant
  static uint16_t cnt[16];
  memset(cnt, 0, sizeof(cnt));
  for (int i = 0; i < N; i++){
    float X = px[i] * IQ, Y = py[i] * IQ, Z = pz[i] * IQ;
    float x1 = X * cy + Z * syn;
    float z1 = -X * syn + Z * cy;
    float y2 = Y * cx - z1 * sxn;
    float z2 = Y * sxn + z1 * cx;                  // -1 (fond) .. +1 (avant)
    float s = D / max(D - z2, 0.6f);               // perspective (points de l'explosion tres proches : limite)
    sx[i] = (int16_t)(half + x1 * R * s);
    sy[i] = (int16_t)(half - y2 * R * s);
    float depth = constrain((z2 + 1.0f) * 0.5f, 0.0f, 1.0f);   // 0..1
    uint8_t size = depth > 0.72f ? 3 : depth > 0.38f ? 2 : 1;
    float shade = 0.18f + 0.82f * depth * depth;
    float r, g, b;
    if (mode == 0){ r = (X + 1) * 0.5f; g = (Y + 1) * 0.5f; b = (Z + 1) * 0.5f; }
    else if (mode == 1){ hue(constrain((Y + 1) * 0.5f, 0.0f, 0.999f), r, g, b); }
    else {
      uint32_t c = P.text;                          // couleur principale du theme
      r = ((c >> 16) & 255) / 255.0f; g = ((c >> 8) & 255) / 255.0f; b = (c & 255) / 255.0f;
    }
    col[i] = rgb565(r * shade, g * shade, b * shade);
    uint8_t k = (uint8_t)min(15, (int)(depth * 16));
    zb[i] = k | (size << 4); cnt[k]++;
  }
  uint16_t start[16]; uint16_t acc = 0;
  for (int k = 0; k < 16; k++){ start[k] = acc; acc += cnt[k]; }
  for (int i = 0; i < N; i++) order[start[zb[i] & 15]++] = i;
}

// texte 5x7 ecrit directement dans la bande (y0 = premiere ligne de la bande)
static void stripText(const char* t, int x, int y, uint16_t c, int y0){
  for (; *t; t++, x += 6){
    const unsigned char* g = font + (uint8_t)*t * 5;
    for (int cx = 0; cx < 5; cx++){
      uint8_t bits = pgm_read_byte(g + cx);
      int X = x + cx;
      if (X < 0 || X >= BOX) continue;
      for (int b = 0; b < 8; b++) if (bits & (1 << b)){
        int Y = y + b - y0;
        if (Y >= 0 && Y < STRIP) strip[Y * BOX + X] = c;
      }
    }
  }
}
// formule par-dessus la forme, en bas du carre, sur un fond assombri
static void stripFormula(int y0){
  int nl = 0; while (nl < 3 && FORMULA[shape][nl][0]) nl++;
  int top = BOX - 6 - nl * 10;
  uint16_t c = rgb565(((P.text >> 16) & 255) / 255.0f, ((P.text >> 8) & 255) / 255.0f, (P.text & 255) / 255.0f);
  for (int y = max(top - 3, y0); y < min(BOX, y0 + STRIP); y++){
    uint16_t* row = strip + (y - y0) * BOX;
    for (int x = 0; x < BOX; x++) row[x] = (row[x] >> 2) & 0x39E7;   // 1/4 de la luminosite
  }
  for (int l = 0; l < nl; l++) stripText(FORMULA[shape][l], 4, top + l * 10, c, y0);
}

static void render(){
  uint16_t bg = 0x0000;
  for (int y0 = 0; y0 < BOX; y0 += STRIP){
    for (int i = 0; i < BOX * STRIP; i++) strip[i] = bg;
    for (int n = 0; n < N; n++){
      int i = order[n];
      int s = zb[i] >> 4, x = sx[i] - s / 2, y = sy[i] - s / 2;
      if (y + s <= y0 || y >= y0 + STRIP) continue;
      for (int yy = max(y, y0); yy < min(y + s, y0 + STRIP); yy++){
        if (yy < 0 || yy >= BOX) continue;
        uint16_t* row = strip + (yy - y0) * BOX;
        for (int xx = max(x, 0); xx < min(x + s, BOX); xx++) row[xx] = col[i];
      }
    }
    if (formulaOn && y0 + STRIP > BOX - 40) stripFormula(y0);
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
  tft.setTextColor(cD, TFT_BLACK); tft.drawString("PIXEL 3D", 2, 6, 1);           // version : titre du menu (2 touchers)
  tft.setTextColor(cT, TFT_BLACK);
  snprintf(b, sizeof(b), "%-8s", SHAPE_NAME[shape]); tft.drawString(b, 2, 14, 1);
  tft.setTextColor(cT, TFT_BLACK);
  snprintf(b, sizeof(b), "%d  ", N);           tft.drawString(b, 2, 24, 2);
  tft.setTextColor(cD, TFT_BLACK); tft.drawString("points", 2, 42, 1);
  tft.setTextColor(cT, TFT_BLACK);
  snprintf(b, sizeof(b), "%.0f  ", fps);       tft.drawString(b, 2, 62, 2);
  tft.setTextColor(cD, TFT_BLACK); tft.drawString("img/s", 2, 80, 1);
  tft.setTextColor(cT, TFT_BLACK);
  snprintf(b, sizeof(b), "%-6s", MODE_NAME[mode]); tft.drawString(b, 2, 100, 1);
  tft.setTextColor(cD, TFT_BLACK);
  tft.drawString("balayer:", 2, 170, 1);    tft.drawString("forme", 2, 180, 1);
  tft.drawString("2 touchers:", 2, 194, 1); tft.drawString("reglages", 2, 204, 1);
  tft.drawString("appui 5 s:", 2, 218, 1); tft.drawString("lanceur", 2, 228, 1);
}

void setup(){
  Serial.begin(921600);                 // meme vitesse que le lanceur : ICE INSTALLER reste connecte (ecran deporte)
  bootReturnToLauncherNext();                  // un redemarrage ramene au lanceur
  bootClaimName("forme");
  chimePlay();                               // petites notes de demarrage (haut-parleur)
  setCpuFrequencyMhz(240);

  directInit(tft);                             // ecran, tactile, retroeclairage (touch.cpp)
  esp_bt_controller_mem_release(ESP_BT_MODE_BTDM);   // pas de Bluetooth : 56 Ko de plus pour les points
  P = PALS[themeLoad()];

  strip = (uint16_t*)malloc(BOX * STRIP * sizeof(uint16_t));
  panelOn = panelLoad();                         // memorise : panneau d'infos affiche ou non
  { Preferences pr; pr.begin("forme", true); N = pr.getUShort("n", 900); formulaOn = pr.getBool("formule", false);
    autoIdx = constrain((int)pr.getUChar("auto", 0), 0, NAUTO - 1); pr.end(); }
  if (N < 300 || N > NMAX) N = 900;
  setCount(N);
  menu.choice = 2;
  for (int i = 0; i < NC; i++) if (NCHOICE[i] == N) menu.choice = i;
  initPoints();
  drawInfo(0);
  Serial.printf("[formes] pret, %d points, %u Ko libres\n", N, ESP.getFreeHeap() / 1024);
}

void loop(){
  static uint32_t tFps = 0, frames = 0;
  static bool down = false;
  static int lx = 0, ly = 0, x0 = 0, y0 = 0;
  static uint32_t t0 = 0;
  static Gesture g;

  int x = 0, y = 0;
  bool now = touchReadLandscape(x, y);
  g.delayTap = !menuOn;                          // menu ouvert : toucher pris tout de suite
  GestEvt ev = g.feed(now, x, y);
  if (now && !down){ down = true; lx = x0 = x; ly = y0 = y; t0 = millis(); }
  else if (now && down){
    int dx = x - lx, dy = y - ly;
    if (abs(dx) + abs(dy) > 2){ velY = dx * 0.012f; velX = dy * 0.012f; }
    lx = x; ly = y;
  } else if (!now && down){
    down = false;
    int dx = lx - x0, dy = ly - y0;                // balayage rapide et horizontal : autre forme
    if (!menuOn && millis() - t0 < 600 && abs(dx) > 70 && abs(dx) > 2 * abs(dy)){
      setShape(shape + (dx < 0 ? 1 : -1));
      tShape = millis();
      velX = BASE_VX; velY = BASE_VY;              // pas d'elan du balayage
      drawInfo(0);
    }
  }
  if (ev == GE_LONG) bootOpenLauncherMenu();
  if (menuOn){                                  // menu ouvert : la forme est en pause
    if (ev == GE_TAP || ev == GE_DOUBLE){        // OK seul ferme le menu
      int r = dmenuTap(menu, g.tapX, g.tapY);
      if (r == DM_CLOSE){ menuOn = false; tft.fillScreen(TFT_BLACK); drawInfo(0); return; }
      if (r == DM_THEME || r == DM_BRIGHT){
        P = PALS[themeLoad()];
        directBacklight();
      }
      if (r >= DM_OPT0 && r < DM_OPT0 + 3){       // coloration des points : un seul choix actif
        mode = r - DM_OPT0;
        for (int i = 0; i < 3; i++) menu.optOn[i] = i == mode;
      }
      if (r == DM_OPT0 + 4){                       // changement automatique : duree suivante
        autoIdx = (autoIdx + 1) % NAUTO;
        menu.optName[4] = AUTO_NAME[autoIdx]; menu.optOn[4] = autoIdx > 0;
        tShape = millis();
        Preferences pr; pr.begin("forme", false); pr.putUChar("auto", autoIdx); pr.end();
      }
      if (r == DM_OPT0 + 3){                       // formule affichee ou non (memorise)
        formulaOn = menu.optOn[3];
        Preferences pr; pr.begin("forme", false); pr.putBool("formule", formulaOn); pr.end();
      }
      if (r == DM_CHOICE){                       // nombre de points : forme recalculee
        setCount(NCHOICE[menu.choice]);
        Preferences pr; pr.begin("forme", false); pr.putUShort("n", N); pr.end();
        initPoints();
      }
      if (r != DM_NONE) dmenuDraw(tft, menu);
    }
    delay(15);
    return;
  }
  if (ev == GE_TAP){                            // un toucher : panneau d'infos (le "menu")
    panelOn = !panelOn; panelSave(panelOn);
    if (panelOn) drawInfo(0); else tft.fillRect(0, 0, BX, 240, TFT_BLACK);
  }
  if (ev == GE_DOUBLE){
    menuOn = true;
    for (int i = 0; i < 3; i++) menu.optOn[i] = i == mode;
    menu.optOn[3] = formulaOn;
    menu.optName[4] = AUTO_NAME[autoIdx]; menu.optOn[4] = autoIdx > 0;
    dmenuDraw(tft, menu);
    return;
  }
  if (!down){                                   // l'elan retombe vers la rotation de base
    velX += (BASE_VX - velX) * 0.03f;
    velY += (BASE_VY - velY) * 0.03f;
  }
  angX += velX; angY += velY;
  if (AUTO_MS[autoIdx] && millis() - tShape >= AUTO_MS[autoIdx]){   // forme suivante toute seule
    tShape = millis();
    setShape(shape + 1);
    drawInfo(0);
  }

  morph();
  project();
  render();

  frames++;
  uint32_t t = millis();
  if (t - tFps >= 500){
    float fps = frames * 1000.0f / (t - tFps);
    drawInfo(fps);
    static int nlog = 0;
    if (++nlog % 6 == 0) Serial.printf("[formes] %.1f img/s, mode %s\n", fps, MODE_NAME[mode]);
    tFps = t; frames = 0;
  }
}
