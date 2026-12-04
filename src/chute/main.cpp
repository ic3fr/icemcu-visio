// ============================================================================
//  CHUTE  —  jeu de blocs qui tombent (original), pour NiceMCU-32S 2.8IPS
//
//  Pieces de 3 a 5 blocs, puits 10 x 18, look "phosphore" du theme choisi.
//  Dessin direct TFT_eSPI (sprite du puits pousse a chaque image) : le panneau
//  de droite affiche les performances reelles de la carte.
//
//  Commandes tactiles (paysage) :
//    gauche / droite de l'ecran : deplacer (repete si on maintient)
//    centre, en haut            : tourner
//    centre, en bas (maintenir) : accelerer      glisser vers le bas : lacher
//    bas-gauche ("|| pause")    : pause (-> reprendre ou revenir au lanceur)
//    centre en haut, appui 5 s  : revenir au lanceur (aussi sur titre / pause)
//  (pas de double toucher ici : il ferait tourner la piece deux fois)
// ============================================================================
#include <Arduino.h>
#include <TFT_eSPI.h>
#include <Wire.h>
#include <Preferences.h>
#include "board_config.h"
#include "theme.h"
#include "touch.h"
#include "bootsel.h"
#include "gesture.h"
#include "version.h"
#include "chime.h"

static TFT_eSPI tft;
static TFT_eSprite well(&tft);

// ---- geometrie ----------------------------------------------------------------
static const int COLS = 10, ROWS = 18, CELL = 12;
static const int WX = 100, WY = 12;                 // coin du puits a l'ecran
static const int WW = COLS * CELL, WH = ROWS * CELL; // 120 x 216

// ---- couleurs (d'apres le theme memorise) ----------------------------------------
static Palette P;
static uint16_t cBg, cPanel, cText, cDim, cAcc, cLine;
static uint16_t cPiece[8], cHi[8], cLo[8];

static uint16_t c565(uint32_t h){ return tft.color565((h >> 16) & 255, (h >> 8) & 255, h & 255); }
static uint32_t lerp24(uint32_t a, uint32_t b, float t){
  int r = ((a >> 16) & 255) + (int)((((b >> 16) & 255) - (int)((a >> 16) & 255)) * t);
  int g = ((a >> 8) & 255)  + (int)((((b >> 8) & 255)  - (int)((a >> 8) & 255))  * t);
  int bl = (a & 255)        + (int)(((b & 255)         - (int)(a & 255))         * t);
  return ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)bl;
}
static void initColors(){
  P = PALS[themeLoad()];
  cBg = c565(P.bg); cPanel = c565(P.panel); cText = c565(P.text);
  cDim = c565(P.dim); cAcc = c565(P.accent); cLine = c565(P.line);
  for (int i = 0; i < 8; i++){
    uint32_t base = lerp24(P.dim, P.accent, 0.15f + 0.85f * i / 7.0f);
    cPiece[i] = c565(base);
    cHi[i]    = c565(lerp24(base, P.accent, 0.6f));
    cLo[i]    = c565(lerp24(base, P.bg, 0.55f));
  }
}

// ---- pieces (3 a 5 blocs) ----------------------------------------------------------
struct Shape { uint8_t n; int8_t x[5], y[5]; };
static const Shape SHAPES[8] = {
  {3, {0,1,2},     {1,1,1}},        // barre de 3
  {3, {0,0,1},     {0,1,1}},        // coin de 3
  {4, {0,1,0,1},   {0,0,1,1}},      // carre
  {5, {0,1,0,1,0}, {0,0,1,1,2}},    // P
  {5, {0,2,0,1,2}, {0,0,1,1,1}},    // U
  {5, {0,1,2,1,1}, {0,0,0,1,2}},    // T long
  {5, {0,0,0,1,2}, {0,1,2,2,2}},    // V
  {5, {0,1,1,1,2}, {0,0,1,2,2}},    // Z long
};
// tirage : les petites pieces un peu plus souvent (jeu plus fluide)
static const uint8_t BAG[] = {0,0,1,1,2,2,3,4,5,6,7};
static uint8_t bag[sizeof(BAG)]; static int bagPos = sizeof(BAG);

struct Piece { uint8_t type; int8_t x[5], y[5]; uint8_t n; int px, py; };
static Piece cur, nxt;

static uint8_t board[ROWS][COLS];   // 0 = vide, sinon type + 1

static uint8_t drawType(){
  if (bagPos >= (int)sizeof(BAG)){
    memcpy(bag, BAG, sizeof(BAG));
    for (int i = sizeof(BAG) - 1; i > 0; i--){ int j = esp_random() % (i + 1); uint8_t t = bag[i]; bag[i] = bag[j]; bag[j] = t; }
    bagPos = 0;
  }
  return bag[bagPos++];
}
static void makePiece(Piece& p, uint8_t t){
  p.type = t; p.n = SHAPES[t].n;
  for (int i = 0; i < p.n; i++){ p.x[i] = SHAPES[t].x[i]; p.y[i] = SHAPES[t].y[i]; }
  p.px = COLS / 2 - 1; p.py = 0;
}
static bool fits(const Piece& p, int dx, int dy){
  for (int i = 0; i < p.n; i++){
    int x = p.px + p.x[i] + dx, y = p.py + p.y[i] + dy;
    if (x < 0 || x >= COLS || y >= ROWS) return false;
    if (y >= 0 && board[y][x]) return false;
  }
  return true;
}
static void rotate(Piece& p){
  int w = 0, h = 0;
  for (int i = 0; i < p.n; i++){ w = max(w, (int)p.x[i] + 1); h = max(h, (int)p.y[i] + 1); }
  int s = max(w, h);
  Piece r = p;
  for (int i = 0; i < p.n; i++){ r.x[i] = s - 1 - p.y[i]; r.y[i] = p.x[i]; }
  // recale en haut a gauche
  int mx = 9, my = 9;
  for (int i = 0; i < r.n; i++){ mx = min(mx, (int)r.x[i]); my = min(my, (int)r.y[i]); }
  for (int i = 0; i < r.n; i++){ r.x[i] -= mx; r.y[i] -= my; }
  static const int KICK[] = {0, -1, 1, -2, 2};
  for (int k : KICK) if (fits(r, k, 0)){ r.px += k; p = r; return; }
}

// ---- etat du jeu ----------------------------------------------------------------------
enum State { S_TITLE, S_PLAY, S_PAUSE, S_OVER };
static State state = S_TITLE;
static uint32_t score = 0, best = 0, lines = 0, level = 1;
static uint32_t tFall = 0;
static bool panelDirty = true;

// effet de lignes : clignotement puis particules
static int8_t clearRows[5]; static int nClear = 0; static uint32_t tClear = 0;
struct Part { float x, y, vx, vy; uint16_t c; uint16_t life; };
static const int NPART = 140;
static Part parts[NPART];

static uint32_t fallMs(){ return (uint32_t)max(70, 750 - (int)(level - 1) * 65); }

static void newGame(){
  memset(board, 0, sizeof(board));
  score = 0; lines = 0; level = 1; nClear = 0;
  for (auto& q : parts) q.life = 0;
  makePiece(cur, drawType());
  makePiece(nxt, drawType());
  tFall = millis();
  panelDirty = true;
  state = S_PLAY;
}

static void spawnParticles(int row){
  int made = 0;
  for (auto& q : parts){
    if (q.life) continue;
    q.x = (esp_random() % WW);
    q.y = row * CELL + CELL / 2;
    q.vx = ((int)(esp_random() % 200) - 100) / 40.0f;
    q.vy = -((int)(esp_random() % 160) + 40) / 40.0f;
    q.c = (esp_random() & 1) ? cAcc : cText;
    q.life = 30 + esp_random() % 25;
    if (++made >= 28) break;
  }
}

static void lockPiece(){
  for (int i = 0; i < cur.n; i++){
    int y = cur.py + cur.y[i];
    if (y < 0){ state = S_OVER; panelDirty = true; return; }
    board[y][cur.px + cur.x[i]] = cur.type + 1;
  }
  nClear = 0;
  for (int y = 0; y < ROWS; y++){
    bool full = true;
    for (int x = 0; x < COLS; x++) if (!board[y][x]){ full = false; break; }
    if (full && nClear < 5) clearRows[nClear++] = y;
  }
  if (nClear){
    tClear = millis();
    for (int i = 0; i < nClear; i++) spawnParticles(clearRows[i]);
    static const uint16_t PTS[6] = {0, 100, 300, 600, 1000, 1500};
    score += PTS[nClear] * level;
    lines += nClear;
    level = 1 + lines / 10;
    if (score > best){
      best = score;
      Preferences pr; pr.begin("chute", false); pr.putUInt("best", best); pr.end();
    }
  }
  cur = nxt; cur.px = COLS / 2 - 1; cur.py = 0;
  makePiece(nxt, drawType());
  if (!fits(cur, 0, 0)){ state = S_OVER; }
  panelDirty = true;
}

static void finishClear(){
  for (int i = 0; i < nClear; i++){
    int r = clearRows[i];
    for (int y = r; y > 0; y--) memcpy(board[y], board[y - 1], COLS);
    memset(board[0], 0, COLS);
  }
  nClear = 0;
}

// ---- tactile CST816D (lecture I2C directe, comme l'afficheur) ------------------------

// ---- dessin ----------------------------------------------------------------------------
static void cellTo(TFT_eSprite& s, int cx, int cy, uint8_t t){
  int x = cx * CELL, y = cy * CELL;
  s.fillRect(x + 1, y + 1, CELL - 2, CELL - 2, cPiece[t]);
  s.drawFastHLine(x, y, CELL - 1, cHi[t]);
  s.drawFastVLine(x, y, CELL - 1, cHi[t]);
  s.drawFastHLine(x + 1, y + CELL - 1, CELL - 1, cLo[t]);
  s.drawFastVLine(x + CELL - 1, y + 1, CELL - 1, cLo[t]);
}

static void drawWell(){
  well.fillSprite(cBg);
  for (int x = 1; x < COLS; x++) for (int y = 1; y < ROWS; y++) well.drawPixel(x * CELL, y * CELL, cLine);
  for (int y = 0; y < ROWS; y++) for (int x = 0; x < COLS; x++)
    if (board[y][x]) cellTo(well, x, y, board[y][x] - 1);

  if (nClear){                                   // lignes completes : clignotent
    bool on = ((millis() - tClear) / 60) % 2 == 0;
    for (int i = 0; i < nClear; i++) if (on) well.fillRect(0, clearRows[i] * CELL, WW, CELL, cAcc);
  } else if (state == S_PLAY || state == S_PAUSE){
    int g = 0;                                   // ombre : ou la piece va tomber
    while (fits(cur, 0, g + 1)) g++;
    for (int i = 0; i < cur.n; i++){
      int y = cur.py + cur.y[i] + g;
      if (y >= 0) well.drawRect((cur.px + cur.x[i]) * CELL + 1, y * CELL + 1, CELL - 2, CELL - 2, cDim);
    }
    for (int i = 0; i < cur.n; i++){
      int y = cur.py + cur.y[i];
      if (y >= 0) cellTo(well, cur.px + cur.x[i], y, cur.type);
    }
  }
  for (auto& q : parts){                         // particules
    if (!q.life) continue;
    q.x += q.vx; q.y += q.vy; q.vy += 0.18f; q.life--;
    if (q.x < 0 || q.x >= WW || q.y >= WH){ q.life = 0; continue; }
    if (q.y >= 0) well.fillRect((int)q.x, (int)q.y, 2, 2, q.c);
  }
  if (state == S_PAUSE || state == S_OVER || state == S_TITLE){
    well.fillRect(6, WH / 2 - 34, WW - 12, 68, cPanel);
    well.drawRect(6, WH / 2 - 34, WW - 12, 68, cDim);
    well.setTextDatum(MC_DATUM);
    well.setTextColor(cAcc, cPanel);
    const char* t = state == S_PAUSE ? "PAUSE" : state == S_OVER ? "FIN" : "CHUTE";
    well.drawString(t, WW / 2, WH / 2 - 16, 4);
    well.setTextColor(cText, cPanel);
    well.drawString(state == S_PAUSE ? "toucher: reprendre" : "toucher: jouer", WW / 2, WH / 2 + 12, 1);
    well.drawString("bas: lanceur", WW / 2, WH / 2 + 24, 1);
  }
  well.pushSprite(WX, WY);
}

static void label(const char* k, const char* v, int x, int y){
  tft.setTextDatum(TL_DATUM);
  tft.setTextColor(cDim, cBg);   tft.drawString(k, x, y, 1);
  tft.setTextColor(cAcc, cBg);   tft.drawString(v, x, y + 10, 2);
}

static void drawPanels(){
  char b[24];
  tft.fillRect(4, 40, 90, 150, cBg);
  snprintf(b, sizeof(b), "%lu", (unsigned long)score); label("SCORE", b, 6, 44);
  snprintf(b, sizeof(b), "%lu", (unsigned long)lines); label("LIGNES", b, 6, 80);
  snprintf(b, sizeof(b), "%lu", (unsigned long)level); label("NIVEAU", b, 6, 116);
  snprintf(b, sizeof(b), "%lu", (unsigned long)best);  label("RECORD", b, 6, 152);
  // piece suivante
  tft.fillRect(228, 22, 88, 64, cBg);
  tft.setTextColor(cDim, cBg); tft.setTextDatum(TL_DATUM);
  tft.drawString("SUIVANT", 230, 14, 1);
  static TFT_eSprite nx(&tft);
  if (!nx.created()){ nx.setColorDepth(16); nx.createSprite(5 * CELL, 5 * CELL); }
  nx.fillSprite(cBg);
  for (int i = 0; i < nxt.n; i++) cellTo(nx, nxt.x[i], nxt.y[i], nxt.type);
  nx.pushSprite(232, 26);
}

static void drawStatic(){
  tft.fillScreen(cBg);
  tft.drawRect(WX - 2, WY - 2, WW + 4, WH + 4, cLine);
  tft.setTextDatum(TL_DATUM);
  tft.setTextColor(cAcc, cBg);
  tft.drawString("CHUTE", 6, 12, 4);
  tft.setTextColor(cDim, cBg);
  tft.drawString("v" APP_VERSION, 72, 22, 1);
  tft.setTextColor(cDim, cBg);
  tft.drawString("|| pause", 6, 222, 1);
  tft.drawString("PERF", 230, 104, 1);
  panelDirty = true;
}

static void drawPerf(float fps, float ms){
  char b[24];
  tft.setTextDatum(TL_DATUM);
  tft.setTextColor(cText, cBg);
  snprintf(b, sizeof(b), "%4.0f img/s ", fps);           tft.drawString(b, 230, 118, 1);
  snprintf(b, sizeof(b), "%4.1f ms/img ", ms);           tft.drawString(b, 230, 130, 1);
  snprintf(b, sizeof(b), "%u MHz    ", getCpuFrequencyMhz()); tft.drawString(b, 230, 142, 1);
  snprintf(b, sizeof(b), "%u Ko libres ", ESP.getFreeHeap() / 1024); tft.drawString(b, 230, 154, 1);
  tft.setTextColor(cDim, cBg);
  snprintf(b, sizeof(b), "SPI %d MHz", SPI_FREQUENCY / 1000000); tft.drawString(b, 230, 166, 1);
}

// ---- entrees ------------------------------------------------------------------------
static bool wasDown = false;
static int  sx, sy, zone;           // zone : 0 gauche, 1 droite, 2 tourner, 3 accelerer
static uint32_t tDown = 0, tRep = 0;
static bool dropped = false;

static void handleTouch(){
  int x, y;
  bool down = touchReadLandscape(x, y);
  uint32_t now = millis();
  static Gesture g;                           // appui de 5 s immobile : lanceur
  if (g.feed(down, x, y) == GE_LONG && (zone == 2 || zone < 0)) bootOpenLauncherMenu();

  if (state != S_PLAY){                       // ecrans titre / pause / fin
    if (down && !wasDown){
      zone = -1;                              // l'appui continue sans action de jeu
      if (y > 200 && x > WX && x < WX + WW) bootOpenLauncherMenu();   // "bas : lanceur"
      if (state == S_PAUSE) state = S_PLAY, tFall = now;
      else { newGame(); drawStatic(); }
    }
    wasDown = down;
    return;
  }

  if (down && !wasDown){                      // debut d'appui
    sx = x; sy = y; tDown = now; tRep = now + 170; dropped = false;
    if (x < WX && y > 205){ state = S_PAUSE; wasDown = down; return; }   // "|| pause" en bas a gauche
    if (x < WX) zone = 0;
    else if (x >= WX + WW) zone = 1;
    else zone = (y < 150) ? 2 : 3;
    if (zone == 0 && fits(cur, -1, 0)) cur.px--;
    if (zone == 1 && fits(cur,  1, 0)) cur.px++;
  } else if (down && wasDown){                // maintien
    if ((zone == 0 || zone == 1) && now >= tRep){
      tRep = now + 65;
      int d = zone == 0 ? -1 : 1;
      if (fits(cur, d, 0)) cur.px += d;
    }
    if (zone == 2 && !dropped && y - sy > 45){  // glisser vers le bas : lacher
      dropped = true;
      while (fits(cur, 0, 1)){ cur.py++; score += 2; }
      lockPiece();
    }
  } else if (!down && wasDown){              // relachement
    if (zone == 2 && !dropped) rotate(cur);   // tape au centre : tourner
  }
  wasDown = down;
}

void setup(){
  Serial.begin(921600);                 // meme vitesse que le lanceur : ICE INSTALLER reste connecte (ecran deporte)
  bootReturnToLauncherNext();         // un redemarrage ramene au lanceur
  bootClaimName("chute");
  chimePlay();                               // petites notes de demarrage (haut-parleur)
  setCpuFrequencyMhz(240);

  directInit(tft);                             // ecran, tactile, retroeclairage (touch.cpp)
  initColors();

  well.setColorDepth(16);
  well.createSprite(WW, WH);
  Preferences pr; pr.begin("chute", false); best = pr.getUInt("best", 0); pr.end();
  makePiece(cur, drawType());
  makePiece(nxt, drawType());
  drawStatic();
  Serial.printf("[chute] pret, %u Ko libres\n", ESP.getFreeHeap() / 1024);
}

void loop(){
  static uint32_t tFps = 0, frames = 0, busyUs = 0;
  uint32_t t0 = micros();
  uint32_t now = millis();

  handleTouch();

  if (state == S_PLAY){
    if (nClear){
      if (now - tClear > 300) finishClear();
    } else {
      bool soft = wasDown && zone == 3;
      uint32_t period = soft ? 35 : fallMs();
      if (now - tFall >= period){
        tFall = now;
        if (fits(cur, 0, 1)){ cur.py++; if (soft) score += 1; }
        else lockPiece();
        if (soft) panelDirty = true;
      }
    }
  }

  drawWell();
  if (panelDirty){ drawPanels(); panelDirty = false; }

  busyUs += micros() - t0;
  frames++;
  if (now - tFps >= 500){
    float dt = (now - tFps) / 1000.0f;
    drawPerf(frames / dt, busyUs / 1000.0f / frames);
    tFps = now; frames = 0; busyUs = 0;
  }
}
