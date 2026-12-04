// ============================================================================
//  SPECTRE  —  analyseur de son : spectre, waterfall et spectre 3D, inspire de
//  VSISA (identificateur de modes radio). Source : une petite musique 8 bits
//  originale (player.cpp), jouee sur l'enceinte Bluetooth (appli WIFI BT) ou
//  sur le haut-parleur de la carte (GPIO26). Lecteur MP3 : SPECTRE PLUS.
//
//  Chaque image : FFT de 512 echantillons (fenetre de Hann), 0 a 8 kHz sur
//  320 colonnes, niveau en dB sur 70 dB (reglage automatique du haut de
//  l'echelle). L'image est composee dans une memoire de 320 x 226 octets
//  (index de couleur), puis convertie en RGB565 par bandes et envoyee a l'ecran.
//
//  Vues : 1. spectre + waterfall   2. waterfall plein ecran   3. spectre 3D
//         4. waterfall 3D (surface coloree en relief)   5. les trois ensemble
//  Toucher : balayer gauche / droite = vue suivante / precedente ;
//            un toucher = pause / lecture ; double toucher = reglages (OK) ;
//            appui long (5 s) = lanceur.
//  Option BT : le son part aussi vers l'enceinte Bluetooth memorisee par le
//  lanceur (redemarrage de l'appli pour activer / couper le Bluetooth).
// ============================================================================
#include <Arduino.h>
#include <TFT_eSPI.h>
#include <Preferences.h>
#include "theme.h"
#include "touch.h"
#include "bootsel.h"
#include "version.h"
#include "gesture.h"
#include "dmenu.h"
#include "player.h"
#include "btaudio.h"
#include "btspk.h"
#include "chime.h"
#include <esp_bt.h>

static TFT_eSPI tft;
static const int W = 320, H = 240, TOP = 14;        // bandeau du haut (texte), puis image
static const int FH = H - TOP;                      // 226 lignes d'image
static uint8_t* fbRow[240];                         // image en index de couleur, ligne par ligne
// (la memoire est en morceaux de 16 lignes : avec le Bluetooth, aucun bloc libre ne fait 72 Ko)
#define ROW(y) fbRow[y]
static uint16_t* strip;                             // bande convertie en RGB565
static int STRIP = 32;                              // lignes par envoi (16 avec le Bluetooth)

// ---- couleurs : degrades de VSISA + couleurs d'interface (index 250..255) ------------------------
enum { C_BG = 0, C_GRID = 250, C_GRID2, C_LAB, C_PEAK, C_LINE, C_HEAD };
static uint16_t lut[256];
static uint32_t uiLab = 0x8D9BAD, uiLine = 0xF2B544, uiBg = 0x05080C;

struct Stop { float p; uint8_t r, g, b; };
static const Stop S_DAY[]   = {{0,2,8,24},{.18,11,42,74},{.38,26,95,180},{.55,63,169,245},{.7,155,231,255},{.85,255,224,138},{1,255,138,61}};
static const Stop S_NIGHT[] = {{0,0,0,0},{.25,30,0,0},{.5,110,4,0},{.75,210,25,10},{.9,255,70,40},{1,255,130,100}};
static const Stop S_PHOS[]  = {{0,0,0,0},{.25,0,22,4},{.5,0,90,20},{.75,30,200,70},{.9,90,255,130},{1,210,255,220}};
static const Stop S_PHOSB[] = {{0,0,0,0},{.25,0,8,26},{.5,0,40,110},{.75,30,130,220},{.9,110,200,255},{1,220,242,255}};
static const Stop S_PHOSA[] = {{0,0,0,0},{.25,26,12,0},{.5,110,52,0},{.75,225,140,10},{.9,255,190,60},{1,255,235,190}};
static const Stop S_KHAKI[] = {{0,8,7,4},{.3,40,35,20},{.6,110,98,62},{.85,195,176,128},{1,240,228,190}};

static uint16_t c565(uint8_t r, uint8_t g, uint8_t b){ return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3); }
static uint16_t h565(uint32_t h){ return c565(h >> 16, h >> 8, h); }
static uint32_t mixh(uint32_t a, uint32_t b, float k){       // k = part de a
  return ((uint32_t)(((a >> 16) & 255) * k + ((b >> 16) & 255) * (1 - k)) << 16) |
         ((uint32_t)(((a >> 8) & 255) * k + ((b >> 8) & 255) * (1 - k)) << 8) |
          (uint32_t)((a & 255) * k + (b & 255) * (1 - k));
}

static void buildLut(uint8_t th){
  const Stop* s; int n;
  switch (th){
    case TH_RED:   s = S_NIGHT; n = 6; break;
    case TH_AMBER: s = S_PHOSA; n = 6; break;
    case TH_BLUE:  s = S_PHOSB; n = 6; break;
    case TH_KHAKI: s = S_KHAKI; n = 5; break;
    case TH_COLOR: s = S_DAY;   n = 7; break;
    default:       s = S_PHOS;  n = 6; break;
  }
  for (int i = 0; i < 250; i++){
    float v = i / 249.0f; int k = 0;
    while (k < n - 2 && v > s[k + 1].p) k++;
    float u = (v - s[k].p) / (s[k + 1].p - s[k].p);
    lut[i] = c565(s[k].r + (s[k + 1].r - s[k].r) * u, s[k].g + (s[k + 1].g - s[k].g) * u, s[k].b + (s[k + 1].b - s[k].b) * u);
  }
  const Palette& P = PALS[th];
  if (th == TH_COLOR){ uiBg = 0x05080C; uiLab = 0x8D9BAD; uiLine = 0xF2B544; }
  else { uiBg = th == TH_KHAKI ? 0x080704 : 0x000000; uiLab = P.text; uiLine = P.accent; }
  lut[C_BG]    = h565(uiBg);
  lut[C_GRID]  = h565(mixh(uiLab, uiBg, 0.22f));
  lut[C_GRID2] = h565(mixh(uiLab, uiBg, 0.12f));
  lut[C_LAB]   = h565(mixh(uiLab, uiBg, 0.75f));
  lut[C_PEAK]  = h565(mixh(0xE1E7EF, uiBg, 0.45f));
  lut[C_LINE]  = h565(uiLine);
  lut[C_HEAD]  = h565(mixh(uiLine, 0xFFFFFF, 0.6f));
}

// ---- FFT 512 points ------------------------------------------------------------------------------
static const int NFFT = 512;
static float re[NFFT], im[NFFT], win[NFFT];
static void fft(){
  for (int i = 1, j = 0; i < NFFT; i++){                     // permutation en ordre inverse des bits
    int bit = NFFT >> 1;
    for (; j & bit; bit >>= 1) j ^= bit;
    j ^= bit;
    if (i < j){ float t = re[i]; re[i] = re[j]; re[j] = t; t = im[i]; im[i] = im[j]; im[j] = t; }
  }
  for (int len = 2; len <= NFFT; len <<= 1){
    float a = -2 * PI / len, wr = cosf(a), wi = sinf(a);
    for (int i = 0; i < NFFT; i += len){
      float cr = 1, ci = 0;
      for (int k = 0; k < len / 2; k++){
        int u = i + k, v = i + k + len / 2;
        float xr = re[v] * cr - im[v] * ci, xi = re[v] * ci + im[v] * cr;
        re[v] = re[u] - xr; im[v] = im[u] - xi; re[u] += xr; im[u] += xi;
        float t = cr * wr - ci * wi; ci = cr * wi + ci * wr; cr = t;
      }
    }
  }
}

// ---- analyse : spectre 0..1 sur 320 colonnes, historique pour waterfall / 3D ---------------------
static float spec[W], peak[W];
// echelle de frequence affichee : 0 a FMAX (au-dela, la musique a peu d'energie)
static const float FMAX = 11025;
static float binHz(){ return playerRate() / (float)NFFT; }          // largeur d'une case de la FFT
static float binMax(){ return min(FMAX / binHz(), NFFT / 2.0f - 1); }
static const int HIST = 226;                                 // lignes d'historique
static uint8_t* histRow[HIST];                               // HIST x W, index de couleur (par morceaux)
static int histN = HIST;                                     // lignes reelles (moitie avec le Bluetooth : memoire)
// r-ieme ligne d'historique affichee (0 = la plus recente), a l'echelle de histN
#define HIDX(r) ((histHead + (r) * histN / HIST) % histN)
#define HROW(i) histRow[i]
static int histHead = 0;                                     // ligne la plus recente
static float topDb = -20;                                    // haut de l'echelle (reglage automatique)
static const float DR = 70;                                  // dynamique affichee (dB)
static bool frozen = false, peakOn = true;            // frozen : pause (son et image)

static void analyse(){
  static int16_t smp[NFFT];
  playerLatest(smp, NFFT);
  for (int i = 0; i < NFFT; i++){ re[i] = smp[i] / 32768.0f * win[i]; im[i] = 0; }
  fft();
  float mx = -200;
  static float db[NFFT / 2];
  for (int k = 1; k < NFFT / 2; k++){
    float m = re[k] * re[k] + im[k] * im[k];
    db[k] = 10 * log10f(m + 1e-12f);
    if (db[k] > mx) mx = db[k];
  }
  topDb = mx > topDb ? topDb + (mx - topDb) * 0.3f : topDb - 0.05f;   // monte vite, redescend lentement
  if (topDb < -40) topDb = -40;
  histHead = (histHead + histN - 1) % histN;
  uint8_t* row = HROW(histHead);
  float bm = binMax();
  for (int x = 0; x < W; x++){
    float fb_ = 1 + x * (bm - 2) / (float)(W - 1);             // colonne -> case de frequence
    int k = (int)fb_; float t = fb_ - k;
    float d = db[k] * (1 - t) + db[min(k + 1, NFFT / 2 - 1)] * t;
    float v = constrain((d - (topDb - DR)) / DR, 0.0f, 1.0f);
    spec[x] = spec[x] * 0.4f + v * 0.6f;                        // lissage leger
    peak[x] = max(spec[x], peak[x] - 0.004f);
    row[x] = (uint8_t)(v * 249);
  }
}

// ---- vues ------------------------------------------------------------------------------------------
enum { V_SPEC = 0, V_WATER, V_3D, V_W3D, V_ALL, V_N };
static int view = V_SPEC;
static const char* VIEW_NAME[V_N] = { "SPECTRE + WATERFALL", "WATERFALL", "SPECTRE 3D", "WATERFALL 3D", "LES 3 GRAPHIQUES" };

static void fillRows(int y0, int h, uint8_t c){ for (int y = y0; y < y0 + h; y++) memset(ROW(y), c, W); }
// n lignes de W octets, par morceaux de 16 lignes
static bool allocRows(uint8_t** rows, int n, bool zero){
  for (int y = 0; y < n; y += 16){
    int k = min(16, n - y);
    uint8_t* m = (uint8_t*)(zero ? calloc(k, W) : malloc(k * W));
    if (!m) return false;
    for (int i = 0; i < k; i++) rows[y + i] = m + i * W;
  }
  return true;
}
static void freeRows(uint8_t** rows, int n){
  for (int y = 0; y < n; y += 16){ if (rows[y]) free(rows[y]); for (int i = y; i < min(y + 16, n); i++) rows[i] = nullptr; }
}
// image a hauteur reduite (Bluetooth : memoire) : div lignes de l'ecran partagent
// la meme memoire (div = 2 : 36 Ko au lieu de 72 ; div = 4 : 18 Ko)
static bool allocSharedRows(int div){
  static uint8_t* part[FH];
  int n = (FH + div - 1) / div;
  if (!allocRows(part, n, false)){ freeRows(part, n); return false; }
  for (int y = 0; y < FH; y++) fbRow[y] = part[y / div];
  return true;
}
static inline void px(int x, int y, uint8_t c){ if ((unsigned)x < W && (unsigned)y < FH) ROW(y)[x] = c; }
static void vline(int x, int y0, int y1, uint8_t c){
  if ((unsigned)x >= W) return;
  if (y0 > y1){ int t = y0; y0 = y1; y1 = t; }
  y0 = max(y0, 0); y1 = min(y1, FH - 1);
  for (int y = y0; y <= y1; y++) ROW(y)[x] = c;
}
static int freqX(float hz){ return (int)((hz / binHz() - 1) * (W - 1) / (binMax() - 2)); }

static void drawSpectrum(int y0, int h){                     // spectre dans les lignes y0..y0+h-1
  fillRows(y0, h, C_BG);
  for (int db = 0; db > -DR + 1; db -= 20){                  // lignes de niveau
    int y = y0 + (int)((-db) / DR * (h - 1));
    memset(ROW(y), C_GRID, W);
  }
  for (int f = 1000; f < FMAX; f += 1000) vline(freqX(f), y0, y0 + h - 1, C_GRID2);
  int prev = y0 + h - 1;
  for (int x = 0; x < W; x++){
    int y = y0 + h - 1 - (int)(spec[x] * (h - 1));
    for (int yy = y + 1; yy < y0 + h; yy++) ROW(yy)[x] = (uint8_t)(20 + 70 * (y0 + h - yy) / h);   // remplissage
    vline(x, prev, y, C_LINE);                               // trace continu
    prev = y;
    if (peakOn){ int yp = y0 + h - 1 - (int)(peak[x] * (h - 1)); px(x, yp, C_PEAK); }
  }
}

static void drawWaterfall(int y0, int h){                    // le plus recent en haut
  for (int r = 0; r < h; r++) memcpy(ROW(y0 + r), HROW(HIDX(r)), W);
}

// spectre 3D : lignes de l'historique en perspective, de l'avant (recent) vers le fond ;
// "horizon flottant" : un point n'est dessine que s'il depasse tout ce qui est devant
static void draw3D(int y0 = 0, int h = FH){                  // dans les lignes y0..y0+h-1
  fillRows(y0, h, C_BG);
  static int16_t horizon[W];
  for (int x = 0; x < W; x++) horizon[x] = y0 + h;
  const int NL = h < 120 ? 24 : 36, ROWSTEP = h < 120 ? 6 : 4;   // moins de lignes en petit
  const float depth = h * 0.42f, amp = h * 0.52f, skew = W * 0.18f;
  // sol : cadre en perspective
  for (int k = 0; k < NL; k += NL - 1){
    float d = k / (float)(NL - 1), sc = 1 - 0.32f * d, cx = W / 2 + skew * (d - 0.5f);
    int xl = (int)(cx - W * 0.46f * sc), xr = (int)(cx + W * 0.46f * sc), y = (int)(y0 + h - 6 - d * depth);
    for (int x = max(0, xl); x <= min(W - 1, xr); x++) px(x, y, C_GRID);
  }
  for (int k = 0; k < NL; k++){
    float d = k / (float)(NL - 1);                           // 0 avant .. 1 fond
    float sc = 1 - 0.32f * d, cx = W / 2 + skew * (d - 0.5f);
    float xl = cx - W * 0.46f * sc, xr = cx + W * 0.46f * sc, base = y0 + h - 6 - d * depth;
    const uint8_t* row = HROW(HIDX(k * ROWSTEP));
    int prevY = -1;
    for (int x = max(0, (int)xl); x <= min(W - 1, (int)xr); x++){
      float u = (x - xl) / (xr - xl);
      int src = constrain((int)(u * (W - 1)), 0, W - 1);
      uint8_t v = row[src];
      int y = (int)(base - v / 249.0f * amp * sc);
      if (y < horizon[x] && y >= y0){                        // visible : au-dessus de ce qui est devant
        uint8_t c = k == 0 ? C_HEAD : (uint8_t)(50 + v * 199 / 249 * (1 - 0.5f * d));
        if (prevY >= 0 && abs(prevY - y) > 1) vline(x, max(y0, min(prevY, y)), max(prevY, y), c);
        px(x, y, c);
        horizon[x] = y;
      }
      prevY = y;
    }
  }
}

// waterfall 3D : chaque ligne de l'historique devient une crete coloree (couleurs du
// waterfall), dessinee du fond vers l'avant ; les cretes de devant cachent celles du fond
static void drawW3D(){
  fillRows(0, FH, C_BG);
  const int NL = 56, ROWSTEP = 3;                            // 56 lignes, une toutes les 3 images
  const float depth = FH * 0.46f, amp = FH * 0.40f, skew = W * 0.16f;
  for (int k = NL - 1; k >= 0; k--){                         // fond -> avant
    float d = k / (float)(NL - 1);
    float sc = 1 - 0.34f * d, cx = W / 2 + skew * (d - 0.5f);
    float xl = cx - W * 0.47f * sc, xr = cx + W * 0.47f * sc;
    int base = (int)(FH - 4 - d * depth);
    const uint8_t* row = HROW(HIDX(k * ROWSTEP));
    float shade = 1 - 0.45f * d;                             // le fond un peu plus sombre
    for (int x = max(0, (int)xl); x <= min(W - 1, (int)xr); x++){
      int src = constrain((int)((x - xl) / (xr - xl) * (W - 1)), 0, W - 1);
      uint8_t v = row[src];
      int y = (int)(base - v / 249.0f * amp * sc);
      uint8_t top = (uint8_t)(v * shade), body = (uint8_t)(v * shade * 0.55f);
      // crete : couleur du niveau ; dessous : meme couleur assombrie (masque ce qui est derriere)
      for (int yy = max(0, y + 1); yy <= min(FH - 1, base); yy++) ROW(yy)[x] = body;
      if (y >= 0 && y < FH) ROW(y)[x] = max<uint8_t>(top, 30);
    }
  }
}

static void push(){
  for (int y0 = 0; y0 < FH; y0 += STRIP){
    int h = min(STRIP, FH - y0);
    for (int r = 0; r < h; r++){
      const uint8_t* s = ROW(y0 + r); uint16_t* d = strip + r * W;
      for (int i = 0; i < W; i++) d[i] = lut[s[i]];
    }
    tft.startWrite();
    tft.setAddrWindow(0, TOP + y0, W, h);
    tft.pushColors(strip, W * h, true);
    tft.endWrite();
  }
}

// ---- bandeau du haut -------------------------------------------------------------------------------
static void drawHeader(float fps){
  uint16_t bg = h565(uiBg), lab = h565(mixh(uiLab, uiBg, 0.75f)), acc = h565(uiLine);
  tft.fillRect(0, 0, W, TOP, bg);
  tft.setTextDatum(TL_DATUM);
  tft.setTextColor(acc, bg);
  tft.drawString(VIEW_NAME[view], 2, 3, 1);
  tft.setTextColor(lab, bg);
  char b[40];
  // morceau en cours (a droite)
  String t = playerTracks() ? playerTrackName() : String("aucun MP3 dans /spectre");
  if (t.length() > 22) t = t.substring(0, 21) + ".";
  if (frozen) t = "PAUSE  " + t;
  tft.setTextDatum(TR_DATUM);
  tft.drawString(t, W - 2, 3, 1);
  (void)fps; (void)b;
  if (btAudioStarted()){                                     // etat de l'enceinte Bluetooth
    tft.setTextColor(btAudioConnected() ? acc : lab, bg);
    tft.setTextDatum(TL_DATUM);
    tft.drawString(btAudioConnected() ? "BT" : "BT...", 120, 3, 1);
  }
  if (view == V_SPEC || view == V_WATER || view == V_ALL){   // graduations de frequence (kHz)
    tft.setTextDatum(TC_DATUM);
    for (int f = 2000; f < FMAX; f += 2000){ snprintf(b, sizeof(b), "%dk", f / 1000); tft.drawString(b, freqX(f), 3, 1); }
  }
}

// ---- reglages (double toucher) ------------------------------------------------------------------
static bool menuOn = false, soundOn = true, btOn = false;
static DMenu menu = { "SPECTRE v" APP_VERSION, 3, { "Haut-parleur", "Crete", "BT" }, { true, true, false },
                      "AFFICHAGE", 5, { "Spec.", "Water.", "Sp 3D", "Wa 3D", "Les 3" }, 0, false };

static void save(){
  Preferences p; p.begin("spectre", false);
  p.putUChar("view", view); p.putBool("son", soundOn); p.putBool("crete", peakOn);
  btEnabledSave(btOn);                                       // reglage commun (firmware WIFI BT)
  p.end();
}

void setup(){
  Serial.begin(921600);                 // meme vitesse que le lanceur : ICE INSTALLER reste connecte (ecran deporte)
  bootReturnToLauncherNext();
  bootClaimName("spectre");
  chimePlay();                               // petites notes de demarrage (haut-parleur)
  directInit(tft);                                           // ecran, tactile, retroeclairage
  { Preferences p; p.begin("spectre", true);
    view = constrain((int)p.getUChar("view", 0), 0, V_N - 1);
    soundOn = p.getBool("son", true); peakOn = p.getBool("crete", true);
    p.end(); }
  btOn = btEnabledLoad();
  buildLut(themeLoad());
  // sans Bluetooth, on rend les 56 Ko que le controleur radio garde au demarrage.
  // Avec : le Bluetooth demarre AVANT les images (sa pile demande ~80 Ko) ; les
  // images prennent ensuite ce qui reste, l'historique est reduit si besoin.
  if (!btOn) esp_bt_controller_mem_release(ESP_BT_MODE_BTDM);
  else {
    btAudioStart();
    uint32_t t = millis();
    while (millis() - t < 2500) delay(50);                   // la pile Bluetooth s'installe (tache)
    Serial.printf("[spectre] Bluetooth demarre, %u Ko libres\n", ESP.getFreeHeap() / 1024);
  }
  if (btOn) STRIP = 2;                                      // envoi a l'ecran 2 lignes a la fois (1,3 Ko)
  bool playOk = playerBegin(btOn);                           // musique 8 bits (tables)
  Serial.printf("[spectre] musique %s, %u Ko libres\n", playOk ? "OK" : "en defaut", ESP.getFreeHeap() / 1024);
  strip = (uint16_t*)malloc(W * STRIP * 2);
  int fbDiv = 1;
  bool memOk = strip != nullptr;
  if (memOk && !btOn) memOk = allocRows(fbRow, FH, false);
  else if (memOk){                                           // garder ~24 Ko pour la liaison Bluetooth (deja etablie)
    const uint32_t KEEP = 24 * 1024 + 28 * W;
    for (fbDiv = 2; fbDiv <= 8; fbDiv *= 2)
      if (ESP.getFreeHeap() >= (uint32_t)(FH / fbDiv) * W + KEEP && allocSharedRows(fbDiv)) break;
    memOk = fbDiv <= 8;
  }
  const uint32_t RESERVE = btOn ? 20 * 1024 : 28 * 1024;    // lecture du MP3, liaison Bluetooth
  for (histN = btOn ? 28 : HIST; memOk; histN /= 2){         // historique : 226, 113, 56 ou 28 lignes (28 avec le Bluetooth)
    if (histN < 28){ memOk = false; break; }
    if (ESP.getFreeHeap() < (uint32_t)histN * W + RESERVE) continue;
    if (allocRows(histRow, histN, true)) break;
    freeRows(histRow, histN);
  }
  Serial.printf("[spectre] image 1/%d, ", fbDiv);
  Serial.printf("[spectre] images %s, historique %d lignes, %u Ko libres (bloc max %u Ko)\n", memOk ? "OK" : "MEMOIRE INSUFFISANTE",
                histN, ESP.getFreeHeap() / 1024, heap_caps_get_largest_free_block(MALLOC_CAP_8BIT) / 1024);
  if (!memOk){                                               // pas assez : on coupe le Bluetooth
    tft.fillScreen(TFT_BLACK); tft.setTextDatum(MC_DATUM); tft.setTextColor(TFT_WHITE, TFT_BLACK);
    tft.drawString("Memoire insuffisante : Bluetooth coupe", W / 2, H / 2, 2);
    if (btOn) btEnabledSave(false);
    delay(1500); ESP.restart();
  }
  for (int i = 0; i < NFFT; i++) win[i] = 0.5f - 0.5f * cosf(2 * PI * i / (NFFT - 1));
  playerSetSpeaker(soundOn);
  playerStart();
  drawHeader(0);
  Serial.printf("[spectre] pret, %u Ko libres\n", ESP.getFreeHeap() / 1024);
}

void loop(){
  static Gesture g;
  static bool down = false;
  static int x0 = 0, y0 = 0, lx = 0, ly = 0;
  static uint32_t t0 = 0, tFps = 0, frames = 0;
  static float fps = 0;
  int x = 0, y = 0;
  bool now = touchReadLandscape(x, y);
  g.delayTap = !menuOn;
  GestEvt ev = g.feed(now, x, y);
  if (now && !down){ down = true; x0 = lx = x; y0 = ly = y; t0 = millis(); }
  else if (now) { lx = x; ly = y; }
  else if (down){
    down = false;
    int dx = lx - x0, dy = ly - y0;
    if (!menuOn && millis() - t0 < 600 && abs(dx) > 70 && abs(dx) > 2 * abs(dy)){   // balayage : vue
      view = (view + (dx < 0 ? 1 : V_N - 1)) % V_N; save(); drawHeader(fps);
    }
    if (!menuOn && millis() - t0 < 600 && abs(dy) > 60 && abs(dy) > 2 * abs(dx)){   // haut / bas : morceau
      playerNext(dy < 0 ? 1 : -1);
      delay(150); drawHeader(fps);
    }
  }
  if (ev == GE_LONG) bootOpenLauncherMenu();

  if (menuOn){
    if (ev == GE_TAP || ev == GE_DOUBLE){
      int r = dmenuTap(menu, g.tapX, g.tapY);
      if (r == DM_CLOSE){ menuOn = false; drawHeader(fps); return; }
      if (r == DM_THEME){ buildLut(themeLoad()); directBacklight(); }
      if (r == DM_BRIGHT) directBacklight();
      if (r == DM_CHOICE) view = menu.choice;
      if (r >= DM_OPT0){
        soundOn = menu.optOn[0]; peakOn = menu.optOn[1];
        playerSetSpeaker(soundOn);
        if (menu.optOn[2] != btOn){                              // Bluetooth : redemarre l'appli
          btOn = menu.optOn[2]; save();
          tft.fillScreen(TFT_BLACK); tft.setTextDatum(MC_DATUM); tft.setTextColor(TFT_WHITE, TFT_BLACK);
          tft.drawString(btOn ? "Bluetooth : recherche de l'enceinte..." : "Bluetooth coupe", W / 2, H / 2, 2);
          delay(600); ESP.restart();
        }
      }
      if (r != DM_NONE){ save(); dmenuDraw(tft, menu); }
    }
    delay(10);
    return;
  }
  if (ev == GE_TAP){ frozen = !frozen; playerPause(frozen); drawHeader(fps); }
  if (ev == GE_DOUBLE){
    frozen = false; playerPause(false);
    menuOn = true;
    menu.choice = view; menu.optOn[0] = soundOn; menu.optOn[1] = peakOn; menu.optOn[2] = btOn;
    dmenuDraw(tft, menu);
    return;
  }

  if (!frozen) analyse();
  if (view == V_SPEC){ drawSpectrum(0, 70); memset(ROW(70), C_GRID, W); drawWaterfall(71, FH - 71); }
  else if (view == V_WATER) drawWaterfall(0, FH);
  else if (view == V_3D) draw3D();
  else if (view == V_W3D) drawW3D();
  else {                                                     // les 3 graphiques ensemble
    drawSpectrum(0, 54);
    memset(ROW(54), C_GRID, W);
    drawWaterfall(55, 80);
    memset(ROW(135), C_GRID, W);
    draw3D(136, FH - 136);
  }
  push();

  frames++;
  uint32_t t = millis();
  if (t - tFps >= 1000){
    static uint32_t lastCount = 0;
    uint32_t c = playerCount();
    Serial.printf("[spectre] %.1f img/s, son %u ech/s, %u Ko libres\n", frames * 1000.0f / (t - tFps), c - lastCount, ESP.getFreeHeap() / 1024);
    lastCount = c;
    fps = frames * 1000.0f / (t - tFps); tFps = t; frames = 0; drawHeader(fps);
  }
}
