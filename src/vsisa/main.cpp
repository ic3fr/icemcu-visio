// ============================================================================
//  VSISA  —  identificateur de modes radio (78 signaux simules), version carte
//  NiceMCU-32S de la page https://ic3fr.github.io/VSISA/ (depot ic3fr/VSISA).
//
//  Tout est sur la carte SD, dossier /vsisa (prepare par src/mcu/build_sd.py du
//  depot VSISA) : sons WAV, empreinte et waterfall calcules d'avance, fiches et
//  interface en 13 langues, polices lissees. Le firmware ne garde que le programme.
//
//  Ecrans :
//    LISTE    signaux par groupe ; toucher = ecouter ; glisser haut/bas = defiler ;
//             "?" = son mystere ; "≡" = reglages
//    ECOUTE   spectre + waterfall en direct (ou empreinte : glisser gauche/droite) ;
//             toucher l'image = ecouter / arreter ; boutons : liste, ecouter, fiche, mystere
//    FICHE    principe, aspect a l'ecran, details, fiche du livre (glisser = page)
//    MYSTERE  un signal au hasard, 4 reponses, score garde en memoire
//    REGLAGES langue, haut-parleur, Bluetooth, boucle, bruit, volume, mode nuit
//  Appui long (5 s) : lanceur ICE BOOT. Double toucher sur l'image : reglages.
// ============================================================================
#include <Arduino.h>
#include <TFT_eSPI.h>
#include <SD.h>
#include <Preferences.h>
#include <esp_bt.h>
#include "theme.h"
#include "touch.h"
#include "bootsel.h"
#include "version.h"
#include "gesture.h"
#include "btspk.h"
#include "chime.h"
#include "player.h"
#include "btaudio.h"
#include "data.h"

static TFT_eSPI tft;
static const int W = 320, H = 240;
// ecran ECOUTE : bandeau, spectre, graduations, image (waterfall / empreinte), boutons
static const int HDR = 22, SPY = 22, SPH = 42, RUY = 64, RUH = 16, ARY = 80, ARH = 120, BARY = 200, BARH = 40;
static const int QAH = 80;                     // mystere : image reduite, reponses dessous
static const float DR = 55;                    // dynamique affichee (dB), comme la page
static const float DB0 = -150, DBQ = 0.6f;     // octets des fichiers .spc -> dB

// ---- couleurs ------------------------------------------------------------------------------------
enum { C_BG = 0, C_GRID = 250, C_GRID2, C_LAB, C_PEAK, C_LINE, C_HEAD };
static uint16_t lut[256];
struct Ui { uint16_t bg, panel, text, dim, acc, line, ok, bad; } U;
struct Stop { float p; uint8_t r, g, b; };
static const Stop S_DAY[]   = {{0,2,8,24},{.18,11,42,74},{.38,26,95,180},{.55,63,169,245},{.7,155,231,255},{.85,255,224,138},{1,255,138,61}};
static const Stop S_NIGHT[] = {{0,0,0,0},{.25,30,0,0},{.5,110,4,0},{.75,210,25,10},{.9,255,70,40},{1,255,130,100}};
static const Stop S_PHOS[]  = {{0,0,0,0},{.25,0,22,4},{.5,0,90,20},{.75,30,200,70},{.9,90,255,130},{1,210,255,220}};
static const Stop S_PHOSB[] = {{0,0,0,0},{.25,0,8,26},{.5,0,40,110},{.75,30,130,220},{.9,110,200,255},{1,220,242,255}};
static const Stop S_PHOSA[] = {{0,0,0,0},{.25,26,12,0},{.5,110,52,0},{.75,225,140,10},{.9,255,190,60},{1,255,235,190}};
static const Stop S_KHAKI[] = {{0,8,7,4},{.3,40,35,20},{.6,110,98,62},{.85,195,176,128},{1,240,228,190}};
static uint16_t c565(uint8_t r, uint8_t g, uint8_t b){ return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3); }
static uint16_t h565(uint32_t h){ return c565(h >> 16, h >> 8, h); }
static uint32_t mixh(uint32_t a, uint32_t b, float k){
  return ((uint32_t)(((a >> 16) & 255) * k + ((b >> 16) & 255) * (1 - k)) << 16) |
         ((uint32_t)(((a >> 8) & 255) * k + ((b >> 8) & 255) * (1 - k)) << 8) |
          (uint32_t)((a & 255) * k + (b & 255) * (1 - k));
}

// ---- reglages -------------------------------------------------------------------------------------
static const uint8_t NOISE_LV[] = { 0, 15, 30, 50, 75, 100 };   // curseur "Bruit" de la page (0..100)
static const uint8_t VOL_LV[] = { 25, 50, 75, 100 };
static String langCode = "fr";
static int langI = 0;
static bool spkOn = true, btOn = false, loopOn = false, night = false;
static int noiseI = 1, volI = 2, lastMode = 0;
static uint16_t scoreOk = 0, scoreN = 0;

static void save(){
  Preferences p; p.begin("vsisa", false);
  p.putString("lang", langCode); p.putBool("spk", spkOn); p.putBool("loop", loopOn); p.putBool("night", night);
  p.putUChar("noise", noiseI); p.putUChar("vol", volI); p.putUShort("mode", lastMode);
  p.putUShort("ok", scoreOk); p.putUShort("n", scoreN);
  p.end();
  btEnabledSave(btOn);                         // reglage commun (firmware WIFI BT)
}
static void load(){
  Preferences p; p.begin("vsisa", true);
  langCode = p.getString("lang", "fr"); spkOn = p.getBool("spk", true); loopOn = p.getBool("loop", false);
  night = p.getBool("night", false);
  noiseI = constrain((int)p.getUChar("noise", 1), 0, (int)sizeof(NOISE_LV) - 1);
  volI = constrain((int)p.getUChar("vol", 2), 0, (int)sizeof(VOL_LV) - 1);
  lastMode = p.getUShort("mode", 0); scoreOk = p.getUShort("ok", 0); scoreN = p.getUShort("n", 0);
  p.end();
  btOn = btEnabledLoad();
}
static float noiseLevel(){ return NOISE_LV[noiseI] / 100.0f * 0.2f; }

static void buildColors(){
  uint8_t th = night ? TH_RED : themeLoad();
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
  uint32_t bg, panel, text, dim, acc, line, ok, bad;
  if (th == TH_COLOR){ bg = 0x05080C; panel = 0x111923; text = 0xE1E7EF; dim = 0x8D9BAD; acc = 0xF2B544; line = 0x2A3542; ok = 0x30D158; bad = 0xFF453A; }
  else { bg = th == TH_KHAKI ? 0x080704 : 0x000000; panel = P.panel; text = P.text; dim = P.dim; acc = P.accent; line = P.line; ok = P.ok; bad = P.bad; }
  if (th == TH_KHAKI){ panel = 0x1C190F; text = 0xC3B091; dim = 0x8A7A55; acc = 0xF0E4BE; line = 0x5E5236; ok = 0xF0E4BE; bad = 0xFF5040; }
  U = { h565(bg), h565(panel), h565(text), h565(dim), h565(acc), h565(line), h565(ok), h565(bad) };
  lut[C_BG]    = h565(bg);
  lut[C_GRID]  = h565(mixh(dim, bg, 0.30f));
  lut[C_GRID2] = h565(mixh(dim, bg, 0.18f));
  lut[C_LAB]   = h565(mixh(dim, bg, 0.75f));
  lut[C_PEAK]  = h565(mixh(text, bg, 0.45f));
  lut[C_LINE]  = h565(acc);
  lut[C_HEAD]  = h565(mixh(acc, 0xFFFFFF, 0.6f));
}

// ---- polices (carte SD) et texte UTF-8 ----------------------------------------------------------
static String curFont;
static bool sdOk = false;
static void useFont(const String& fam){
  if (curFont == fam || !sdOk) return;
  if (curFont.length()) tft.unloadFont();
  tft.loadFont(String("vsisa/font/") + fam, SD);
  curFont = fam;
}
static void bodyFont(){ useFont(gLangs.empty() ? String("latin") : gLangs[langI].font); }
static inline int u8len(uint8_t c){ return c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 1; }
static int tw(const String& s){ return tft.textWidth(s); }
static String fit(const String& s, int maxW){
  if (tw(s) <= maxW) return s;
  String r = s;
  while (r.length()){
    int i = r.length() - 1;
    while (i > 0 && ((uint8_t)r[i] & 0xC0) == 0x80) i--;          // debut du dernier caractere
    r.remove(i);
    if (tw(r + "…") <= maxW) return r + "…";
  }
  return r;
}
static void text(const String& s, int x, int y, uint16_t fg, uint16_t bg, uint8_t datum = TL_DATUM){
  tft.setTextColor(fg, bg); tft.setTextDatum(datum); tft.drawString(s, x, y);
}
static bool isCjk(uint32_t cp){ return (cp >= 0x2E80 && cp <= 0x9FFF) || (cp >= 0xF900 && cp <= 0xFAFF) || (cp >= 0xFF00 && cp <= 0xFFEF); }
// coupe un texte en lignes de largeur maxW : aux espaces, ou entre deux ideogrammes / kana
static void wrap(const String& s, int maxW, std::vector<String>& out){
  String line, word;
  auto flushWord = [&](){
    if (!word.length()) return;
    if (line.length() && tw(line + word) > maxW){ line.trim(); out.push_back(line); line = ""; word.trim(); }
    while (tw(word) > maxW && word.length() > 1){                  // mot trop long : coupe
      String a; int i = 0;
      while (i < (int)word.length()){ int k = u8len(word[i]); if (tw(a + word.substring(i, i + k)) > maxW) break; a += word.substring(i, i + k); i += k; }
      if (!a.length()) break;
      out.push_back(a); word = word.substring(a.length());
    }
    line += word; word = "";
  };
  for (int i = 0; i < (int)s.length();){
    int k = u8len(s[i]);
    uint8_t c = s[i];
    uint32_t cp = k == 1 ? c : k == 2 ? ((c & 0x1F) << 6) | (s[i + 1] & 0x3F)
                : k == 3 ? ((c & 0x0F) << 12) | ((s[i + 1] & 0x3F) << 6) | (s[i + 2] & 0x3F) : 0;
    String ch = s.substring(i, i + k);
    i += k;
    if (ch == " "){ word += ch; flushWord(); }
    else if (isCjk(cp)){ flushWord(); word = ch; flushWord(); }
    else word += ch;
  }
  flushWord();
  line.trim();
  if (line.length()) out.push_back(line);
}

// ---- boutons ---------------------------------------------------------------------------------------
struct Btn { int16_t x, y, w, h; uint8_t id; };
static std::vector<Btn> btns;
static void button(int x, int y, int w, int h, const String& label, uint8_t id, bool sel = false, uint16_t col = 0){
  uint16_t face = sel ? U.line : U.panel;
  tft.fillRoundRect(x, y, w, h, 5, face);
  tft.drawRoundRect(x, y, w, h, 5, col ? col : sel ? U.acc : U.line);
  text(fit(label, w - 6), x + w / 2, y + h / 2 + 1, col ? col : sel ? U.acc : U.text, face, MC_DATUM);
  btns.push_back({ (int16_t)x, (int16_t)y, (int16_t)w, (int16_t)h, id });
}
// icones dessinees (plus nettes que les symboles de la police) : centre (cx, cy), couleur c, fond f
enum Ico { I_HOME, I_PREV, I_NEXT, I_PLAY, I_STOP, I_BACK };
static void drawIco(Ico k, int cx, int cy, uint16_t c, uint16_t f){
  switch (k){
    case I_HOME:                                                  // maison : toit, murs, porte
      tft.fillTriangle(cx - 11, cy - 1, cx, cy - 11, cx + 11, cy - 1, c);
      tft.fillRect(cx - 7, cy - 1, 14, 10, c);
      tft.fillRect(cx - 2, cy + 3, 5, 6, f);
      break;
    case I_PREV:                                                  // |<  : signal precedent
      tft.fillRect(cx - 9, cy - 8, 3, 16, c);
      tft.fillTriangle(cx + 8, cy - 8, cx + 8, cy + 8, cx - 5, cy, c);
      break;
    case I_NEXT:                                                  // >|  : signal suivant
      tft.fillRect(cx + 6, cy - 8, 3, 16, c);
      tft.fillTriangle(cx - 8, cy - 8, cx - 8, cy + 8, cx + 5, cy, c);
      break;
    case I_PLAY: tft.fillTriangle(cx - 6, cy - 9, cx - 6, cy + 9, cx + 9, cy, c); break;
    case I_STOP: tft.fillRoundRect(cx - 8, cy - 8, 16, 16, 2, c); break;
    case I_BACK: tft.fillTriangle(cx + 7, cy - 9, cx + 7, cy + 9, cx - 8, cy, c); break;
  }
}
static void buttonIco(int x, int y, int w, int h, Ico k, uint8_t id, bool sel = false){
  uint16_t face = sel ? U.line : U.panel, col = sel ? U.acc : U.text;
  tft.fillRoundRect(x, y, w, h, 5, face);
  tft.drawRoundRect(x, y, w, h, 5, sel ? U.acc : U.line);
  drawIco(k, x + w / 2, y + h / 2, col, face);
  btns.push_back({ (int16_t)x, (int16_t)y, (int16_t)w, (int16_t)h, id });
}
static int hit(int x, int y){
  for (auto& b : btns) if (x >= b.x - 3 && x < b.x + b.w + 3 && y >= b.y - 3 && y < b.y + b.h + 3) return b.id;
  return -1;
}
static void menuIcon(int x, int y, uint16_t c){ for (int i = 0; i < 3; i++) tft.fillRect(x - 9, y - 6 + i * 6, 18, 2, c); }

// ---- images en memoire (index de couleur) ---------------------------------------------------------
static uint8_t* specRow[SPH];
static uint8_t* areaRow[ARH];
static uint8_t headRow[W];
static uint16_t* strip;
static const int STRIP = 8;
static bool allocRows(uint8_t** rows, int n){
  for (int y = 0; y < n; y += 16){
    int k = min(16, n - y);
    uint8_t* m = (uint8_t*)calloc(k, W);
    if (!m) return false;
    for (int i = 0; i < k; i++) rows[y + i] = m + i * W;
  }
  return true;
}

// ---- signal en cours --------------------------------------------------------------------------------
static int cur = 0, var = 0;
static File spc;
static uint16_t nrows = 0, FPH = 120;
static float vmaxC = -20, nw = 0, pn = 0, vmin = -75;
static float P10[256], EXPR[256];
static float specV[W], peakV[W], avgV[W];
static bool peakOn = false;
enum { V_WF = 0, V_FP };
static int view = V_WF;
static int areaHead = 0, lastRow = 0;
static float headP = -1;                       // position de lecture (0..1) sur l'empreinte
static bool wasPlaying = false;
static uint32_t rs = 0x2545F491;
static inline uint8_t rnd8(){ rs ^= rs << 13; rs ^= rs >> 17; rs ^= rs << 5; return rs >> 24; }

// bruit ajoute en direct : puissance par case de FFT = ecart-type^2 x nw (calcule par render.mjs)
static void applyNoise(){
  float l = noiseLevel();
  pn = l * l * nw;
  float top = max(powf(10, vmaxC / 10), pn * 5.8f);           // haut de l'echelle (99,7 % du bruit)
  vmin = 10 * log10f(top) - DR;
  playerSetNoise(l);
}
// ligne de spectre (octets dB) -> index de couleur + valeur 0..1
static void conv(const uint8_t* q, uint8_t* idx, float* v){
  for (int x = 0; x < W; x++){
    float p = P10[q[x]] + pn * EXPR[rnd8()];
    float u = (10 * log10f(p) - vmin) / DR;
    u = u < 0 ? 0 : u > 1 ? 1 : u;
    if (idx) idx[x] = (uint8_t)(u * 249);
    if (v) v[x] = u;
  }
}
static void loadFingerprint(bool toArea){
  static uint8_t q[W];
  float acc[W]; memset(acc, 0, sizeof(acc));
  float v[W];
  for (int y = 0; y < FPH; y++){
    spc.seek(16 + (uint32_t)y * W);
    if (spc.read(q, W) != W) memset(q, 0, W);
    conv(q, toArea && y < ARH ? areaRow[y] : nullptr, v);
    for (int x = 0; x < W; x++) acc[x] += v[x];
  }
  for (int x = 0; x < W; x++) avgV[x] = acc[x] / FPH;
}
static String wavPath(){ return String(VS_DIR "/sig/") + gModes[cur].id + "_" + var + ".wav"; }

static bool openSignal(int i, int v){
  if (spc) spc.close();
  cur = i; var = v;
  spc = SD.open(String(VS_DIR "/sig/") + gModes[cur].id + "_" + var + ".spc");
  uint8_t h[16];
  if (!spc || spc.read(h, 16) != 16 || memcmp(h, "VSP1", 4)){ nrows = 0; return false; }
  nrows = h[6] | (h[7] << 8); FPH = h[8] | (h[9] << 8);
  vmaxC = (int16_t)(h[10] | (h[11] << 8)) / 10.0f;
  nw = (h[12] | (h[13] << 8) | ((uint32_t)h[14] << 16) | ((uint32_t)h[15] << 24)) / 1e9f;
  applyNoise();
  return true;
}

// ---- dessin du spectre dans specRow --------------------------------------------------------------
static std::vector<float> tickHz;               // graduations (Hz affiches)
static String unitTxt;
static void makeTicks(){
  const Mode& m = gModes[cur];
  float a = m.f0 * m.scale, b = m.f1 * m.scale, w = b - a, raw = w / 6, p = powf(10, floorf(log10f(raw)));
  float st = p; for (float k : { 1.0f, 2.0f, 2.5f, 5.0f, 10.0f }) if (k * p >= raw){ st = k * p; break; }
  tickHz.clear();
  for (float f = ceilf(a / st) * st; f <= b + 0.01f; f += st) tickHz.push_back(f);
  unitTxt = w >= 4000 ? "kHz" : "Hz";
}
static int tickX(float hz){ const Mode& m = gModes[cur]; return (int)((hz / m.scale - m.f0) / (m.f1 - m.f0) * W); }
static void drawSpectrum(const float* v){
  for (int y = 0; y < SPH; y++) memset(specRow[y], C_BG, W);
  for (int db = 0; db >= -50; db -= 10){ int y = (int)((-db) / DR * (SPH - 1)); memset(specRow[y], C_GRID, W); }
  for (float f : tickHz){ int x = tickX(f); if (x > 0 && x < W) for (int y = 0; y < SPH; y++) specRow[y][x] = C_GRID2; }
  int prev = SPH - 1;
  for (int x = 0; x < W; x++){
    int y = SPH - 1 - (int)(v[x] * (SPH - 1));
    for (int yy = y + 1; yy < SPH; yy++) specRow[yy][x] = (uint8_t)(30 + 90 * (SPH - yy) / SPH);
    int a = min(prev, y), b = max(prev, y);
    for (int yy = a; yy <= b; yy++) specRow[yy][x] = C_LINE;
    prev = y;
    if (peakOn){ int yp = SPH - 1 - (int)(peakV[x] * (SPH - 1)); if (yp >= 0 && yp < SPH) specRow[yp][x] = C_PEAK; }
  }
}

// ---- etat des ecrans ---------------------------------------------------------------------------------
enum Scr { S_LIST, S_PLAY, S_SHEET, S_SET, S_LANG, S_NOSD };
static Scr scr = S_LIST;
static bool quiz = false, answered = false, good = false;
static int choice[4];
static void drawPlay();

static int areaH(){ return quiz ? QAH : ARH; }
static const uint8_t* areaLine(int r){            // r-ieme ligne affichee de l'image
  if (view == V_FP){
    int y = quiz ? r * FPH / QAH : r;
    if (headP >= 0 && y == (int)(headP * (FPH - 1))) return headRow;
    return areaRow[min(y, ARH - 1)];
  }
  return areaRow[(areaHead + r) % ARH];
}
static void pushBlock(int y0, int n, bool spec){
  for (int s = 0; s < n; s += STRIP){
    int h = min(STRIP, n - s);
    for (int r = 0; r < h; r++){
      const uint8_t* src = spec ? specRow[s + r] : areaLine(s + r);
      uint16_t* d = strip + r * W;
      for (int i = 0; i < W; i++) d[i] = lut[src[i]];
    }
    tft.startWrite(); tft.setAddrWindow(0, y0 + s, W, h); tft.pushColors(strip, W * h, true); tft.endWrite();
  }
}
static void pushImages(){ pushBlock(SPY, SPH, true); pushBlock(ARY, areaH(), false); }

// ---- ECOUTE ------------------------------------------------------------------------------------------------
enum { B_LIST = 1, B_PLAY, B_SHEET, B_MYST, B_NEXT, B_PREVS, B_NEXTS, B_A0 = 10, B_UP = 20, B_DOWN, B_BACK, B_OK = 30, B_SET, B_ROW0 = 40, B_LANG0 = 60, B_ITEM0 = 100 };

static void drawHeader(){
  tft.fillRect(0, 0, W, HDR, U.panel);
  bodyFont();
  const Mode& m = gModes[cur];
  String right = String((int)roundf(m.f0 * m.scale / (unitTxt == "kHz" ? 1000 : 1))) + "–" +
                 String(m.f1 * m.scale / (unitTxt == "kHz" ? 1000 : 1), unitTxt == "kHz" && fmodf(m.f1 * m.scale, 1000) ? 1 : 0) + " " + unitTxt;
  int rw = tw(right);
  text(right, W - 4, 3, U.dim, U.panel, TR_DATUM);
  String left;
  uint16_t col = U.acc;
  if (quiz && !answered){ left = T("mystery") + "  " + T("score") + " " + scoreOk + "/" + scoreN; }
  else if (quiz){ left = good ? T("good") : m.name; col = good ? U.ok : U.bad; }
  else left = m.name + (m.shortName.length() ? "  · " + m.shortName : "");
  text(fit(left, W - rw - 14), 4, 3, col, U.panel);
}
static void drawRuler(){
  tft.fillRect(0, RUY, W, RUH, U.bg);
  bodyFont();
  int lastR = -100;
  for (float f : tickHz){
    int x = tickX(f);
    String s = unitTxt == "kHz" ? String(f / 1000, fmodf(f, 1000) ? (fmodf(f, 100) ? 2 : 1) : 0) : String((int)f);
    int w = tw(s), l = constrain(x - w / 2, 0, W - w);
    if (l < lastR + 6) continue;
    text(s, l, RUY, U.dim, U.bg);
    tft.drawFastVLine(constrain(x, 0, W - 1), RUY, 2, U.dim);
    lastR = l + w;
  }
}
static void drawBar(){
  btns.clear();
  bodyFont();
  if (!quiz){
    tft.fillRect(0, BARY, W, BARH, U.bg);
    bool pl = playerPlaying();
    buttonIco(0, BARY + 3, 44, BARH - 4, I_HOME, B_LIST);               // maison : retour au menu
    buttonIco(47, BARY + 3, 44, BARH - 4, I_PREV, B_PREVS);              // signal precedent
    button(94, BARY + 3, 74, BARH - 4, pl ? T("stop") : T("play"), B_PLAY, pl);
    buttonIco(171, BARY + 3, 44, BARH - 4, I_NEXT, B_NEXTS);             // signal suivant
    button(218, BARY + 3, 66, BARH - 4, T("sheet"), B_SHEET);
    button(287, BARY + 3, 33, BARH - 4, "?", B_MYST);
    return;
  }
  tft.fillRect(0, ARY + QAH, W, H - ARY - QAH, U.bg);
  if (!answered){
    for (int i = 0; i < 4; i++)
      button((i % 2) * 161, ARY + QAH + 3 + (i / 2) * 39, 159, 36, gModes[choice[i]].name, B_A0 + i);
    return;
  }
  String msg = good ? T("good") : T("bad");
  msg.replace("{x}", gModes[cur].name);
  text(fit(msg, W - 8), W / 2, ARY + QAH + 10, good ? U.ok : U.bad, U.bg, TC_DATUM);
  text(T("score") + " : " + scoreOk + " / " + scoreN, W / 2, ARY + QAH + 30 - 4 + 4, U.dim, U.bg, TC_DATUM);
  bool pl = playerPlaying();
  buttonIco(0, BARY + 3, 56, BARH - 4, I_HOME, B_LIST);
  buttonIco(60, BARY + 3, 56, BARH - 4, pl ? I_STOP : I_PLAY, B_PLAY, pl);
  button(120, BARY + 3, 84, BARH - 4, T("sheet"), B_SHEET);
  button(208, BARY + 3, 112, BARH - 4, "? " + T("mystery"), B_NEXT, true);
}
static void drawPlay(){
  tft.fillScreen(U.bg);
  drawHeader(); drawRuler();
  drawSpectrum(playerPlaying() ? specV : avgV);
  pushImages();
  drawBar();
}

static void showStill(){                         // a l'arret : spectre moyen, empreinte sans curseur
  peakOn = false; headP = -1;
  drawSpectrum(avgV);
}
static void select(int i, bool hidden, int v = -1){
  playerStop();
  if (v < 0) v = random(max(1, (int)gModes[i].nvar));
  quiz = hidden;
  if (!hidden){ lastMode = i; save(); }
  openSignal(i, v);
  makeTicks();
  areaHead = 0;
  for (int y = 0; y < ARH; y++) memset(areaRow[y], 0, W);
  if (nrows) loadFingerprint(view == V_FP);
  showStill();
  scr = S_PLAY;
  drawPlay();
}
static void stepSignal(int dir);
static void startPlay(){
  if (!nrows) return;
  playerSetLoop(loopOn);
  uint32_t id = playerPlayId();
  playerPlay(wavPath(), loopOn);
  if (view == V_WF){ for (int y = 0; y < ARH; y++) memset(areaRow[y], 0, W); }
  lastRow = 0; peakOn = true;
  for (int x = 0; x < W; x++) peakV[x] = 0;
  uint32_t t = millis();
  while (playerPlayId() == id && millis() - t < 500) delay(5);   // la tache ouvre le fichier
  wasPlaying = true;
  drawBar();
}
static void stopPlay(){ playerStop(); delay(30); wasPlaying = false; showStill(); pushImages(); drawBar(); }

static void updatePlay(){
  bool pl = playerPlaying();
  if (pl && !wasPlaying) return;                              // arret demande, pas encore pris en compte
  if (!pl){
    if (wasPlaying){ wasPlaying = false; showStill(); pushImages(); drawBar(); }
    return;
  }
  const Mode& m = gModes[cur];
  uint32_t len = max(1u, playerLength());
  uint32_t pos = playerPos();
  float t = pos / (float)VS_RATE, dur = len / (float)VS_RATE;
  int target = (int)(t * m.rps);
  static uint8_t q[W];
  float v[W]; bool got = false;
  int added = 0;
  while (lastRow < target && added < 8){
    int k = loopOn ? lastRow % max(1, (int)nrows) : lastRow;
    if (k < nrows){ spc.seek(16 + (uint32_t)FPH * W + (uint32_t)k * W); if (spc.read(q, W) != W) memset(q, 0, W); conv(q, nullptr, v); }
    else memset(v, 0, sizeof(v));
    if (view == V_WF){
      areaHead = (areaHead + ARH - 1) % ARH;
      uint8_t* row = areaRow[areaHead];
      for (int x = 0; x < W; x++) row[x] = (uint8_t)(v[x] * 249);
    }
    lastRow++; added++; got = true;
  }
  if (added == 8) lastRow = target;
  if (got){
    memcpy(specV, v, sizeof(v));
    for (int x = 0; x < W; x++) peakV[x] = max(v[x], peakV[x] - 0.006f);
    drawSpectrum(specV);
  }
  float p = loopOn ? fmodf(t, dur) / dur : min(t, dur) / dur;
  bool headMoved = view == V_FP && (int)(p * (FPH - 1)) != (int)(headP * (FPH - 1));
  headP = p;
  if (got || headMoved) pushImages();
}

// ---- LISTE --------------------------------------------------------------------------------------------------
struct Item { int8_t group; int16_t mode; };
static std::vector<Item> items;
static int listTop = 0;
static const int LTOP = 28, ROWH = 26, LROWS = (H - LTOP) / ROWH;
static void buildItems(){
  items.clear();
  for (int g = 0; g < 16; g++){
    bool any = false;
    for (int i = 0; i < (int)gModes.size(); i++) if (gModes[i].gi == g){
      if (!any){ items.push_back({ (int8_t)g, -1 }); any = true; }
      items.push_back({ -1, (int16_t)i });
    }
  }
}
// signal precedent / suivant, dans l'ordre de la liste (par groupe) ; la lecture reprend si elle etait en cours
static void stepSignal(int dir){
  if (items.empty()) buildItems();
  int pos = -1, n = items.size();
  for (int i = 0; i < n; i++) if (items[i].mode == cur){ pos = i; break; }
  if (pos < 0) return;
  int j = pos;
  for (int k = 0; k < n; k++){ j = (j + dir + n) % n; if (items[j].mode >= 0) break; }
  bool was = playerPlaying();
  select(items[j].mode, false);
  if (was) startPlay();
}
static void drawList(){
  btns.clear();
  bodyFont();
  tft.fillScreen(U.bg);
  tft.fillRect(0, 0, W, LTOP - 2, U.panel);
  text("VSISA", 6, 5, U.acc, U.panel);
  text(String(gModes.size()) + " " + T("signals"), 6 + tw("VSISA") + 10, 5, U.dim, U.panel);
  button(222, 1, 46, LTOP - 4, "?", B_MYST);
  tft.fillRoundRect(272, 1, 46, LTOP - 4, 5, U.panel); tft.drawRoundRect(272, 1, 46, LTOP - 4, 5, U.line);
  menuIcon(295, LTOP / 2 - 1, U.text);
  btns.push_back({ 272, 1, 46, (int16_t)(LTOP - 4), B_SET });
  for (int r = 0; r < LROWS && listTop + r < (int)items.size(); r++){
    const Item& it = items[listTop + r];
    int y = LTOP + r * ROWH;
    if (it.group >= 0){
      text(fit(groupName(it.group), W - 12), 6, y + 6, U.dim, U.bg);
      tft.drawFastHLine(6, y + ROWH - 2, W - 12, U.line);
      continue;
    }
    const Mode& m = gModes[it.mode];
    bool sel = it.mode == cur && !quiz;
    uint16_t bg = sel ? U.line : U.bg;
    if (sel) tft.fillRoundRect(2, y + 1, W - 4, ROWH - 2, 4, bg);
    int sw = m.shortName.length() ? tw(m.shortName) : 0;
    if (sw > 110){ sw = 110; }
    text(fit(m.name, W - 30 - sw), 18, y + 5, sel ? U.acc : U.text, bg);
    if (m.shortName.length()) text(fit(m.shortName, 110), W - 8, y + 5, U.dim, bg, TR_DATUM);
    btns.push_back({ 0, (int16_t)y, W, ROWH, (uint8_t)0 });  // id 0 : ligne de la liste
  }
  if (items.size() > (size_t)LROWS){                                // ascenseur
    int h = (H - LTOP) * LROWS / items.size(), y = LTOP + (H - LTOP - h) * listTop / (items.size() - LROWS);
    tft.fillRect(W - 3, LTOP, 3, H - LTOP, U.bg); tft.fillRect(W - 3, y, 3, h, U.dim);
  }
}
static void listShowCurrent(){
  for (int i = 0; i < (int)items.size(); i++) if (items[i].mode == cur){
    if (i < listTop + 1 || i >= listTop + LROWS) listTop = i - 2;
  }
  listTop = constrain(listTop, 0, max(0, (int)items.size() - LROWS));
}

// ---- FICHE ---------------------------------------------------------------------------------------------------
struct Line { String s; uint8_t style; };      // 0 texte, 1 intitule, 2 titre
static std::vector<Line> sheet;
static int sheetPage = 0, perPage = 8, lh = 20;
static const int STOP_Y = 26;
static void buildSheet(){
  sheet.clear();
  bodyFont();
  Sheet s;
  if (!dataLoadSheet(gModes[cur], s)) return;
  std::vector<String> l;
  auto add = [&](const String& t, uint8_t st){ l.clear(); wrap(t, W - 12, l); for (auto& x : l) sheet.push_back({ x, st }); };
  add(s.title, 2);
  add(groupName(gModes[cur].gi), 1);
  add(T("principle"), 1); add(s.how, 0);
  add(T("screen"), 1); add(s.look, 0);
  for (auto& r : s.rows){ add(r.first, 1); add(r.second, 0); }
  if (s.note.length()) add(s.note, 0);
  if (gModes[cur].ref.length()){ String b = T("book"); b.replace("{r}", gModes[cur].ref); add(b, 1); }
  lh = tft.fontHeight() + 1;
  perPage = (BARY - STOP_Y - 2) / lh;
}
static int sheetPages(){ return max(1, ((int)sheet.size() + perPage - 1) / perPage); }
static void drawSheet(){
  btns.clear();
  bodyFont();
  tft.fillScreen(U.bg);
  tft.fillRect(0, 0, W, STOP_Y - 3, U.panel);
  String pg = String(sheetPage + 1) + "/" + sheetPages();
  text(pg, W - 4, 3, U.dim, U.panel, TR_DATUM);
  text(fit(T("sheet") + " · " + gModes[cur].name, W - tw(pg) - 14), 4, 3, U.acc, U.panel);
  for (int i = 0; i < perPage; i++){
    int k = sheetPage * perPage + i;
    if (k >= (int)sheet.size()) break;
    const Line& L = sheet[k];
    text(L.s, 6, STOP_Y + i * lh, L.style == 2 ? U.acc : L.style == 1 ? U.dim : U.text, U.bg);
  }
  bool pl = playerPlaying();
  buttonIco(0, BARY + 3, 56, BARH - 4, I_BACK, B_BACK);
  button(60, BARY + 3, 64, BARH - 4, "▲", B_UP, false, sheetPage > 0 ? 0 : U.line);
  button(128, BARY + 3, 64, BARH - 4, "▼", B_DOWN, false, sheetPage + 1 < sheetPages() ? 0 : U.line);
  button(196, BARY + 3, 124, BARH - 4, pl ? T("stop") : T("play"), B_PLAY, pl);
}

// ---- REGLAGES et LANGUE ------------------------------------------------------------------------------------------
static const int SET_N = 7, SET_Y = 30, SET_H = 26;
static void drawSettings(){
  btns.clear();
  bodyFont();
  tft.fillScreen(U.bg);
  tft.fillRect(0, 0, W, SET_Y - 4, U.panel);
  text(T("settings") + "  ·  VSISA v" APP_VERSION, 6, 4, U.acc, U.panel);
  button(262, 1, 56, SET_Y - 6, "OK", B_OK, true);
  String yes = "✓", no = "✗";
  String lab[SET_N] = { T("lang"), T("speaker"), T("bt"), T("loop"), T("noise"), T("volume"), T("night") };
  String val[SET_N] = { gLangs.empty() ? langCode : gLangs[langI].name, spkOn ? yes : no, btOn ? yes : no, loopOn ? yes : no,
                        String(NOISE_LV[noiseI]) + " %", String(VOL_LV[volI]) + " %", night ? yes : no };
  for (int i = 0; i < SET_N; i++){
    int y = SET_Y + i * SET_H;
    tft.fillRoundRect(4, y + 1, W - 8, SET_H - 3, 4, U.panel);
    text(fit(lab[i], 190), 12, y + 5, U.text, U.panel);
    text(val[i], W - 14, y + 5, U.acc, U.panel, TR_DATUM);
    btns.push_back({ 4, (int16_t)y, W - 8, SET_H, (uint8_t)(B_ROW0 + i) });
  }
  text(fit(T("hold"), W - 12), 6, SET_Y + SET_N * SET_H + 6, U.dim, U.bg);
}
static void drawLang(){
  btns.clear();
  tft.fillScreen(U.bg);
  useFont("langs");
  tft.fillRect(0, 0, W, SET_Y - 4, U.panel);
  button(262, 1, 56, SET_Y - 6, "OK", B_OK, true);
  for (int i = 0; i < (int)gLangs.size(); i++)
    button(4 + (i % 3) * 105, SET_Y + (i / 3) * 41, 101, 37, gLangs[i].name, B_LANG0 + i, i == langI);
  bodyFont();
  text(T("lang"), 6, 4, U.acc, U.panel);
}
static void setLang(int i){
  langI = i; langCode = gLangs[i].code;
  dataLoadLang(langCode);
  save();
}

// ---- mystere ----------------------------------------------------------------------------------------------------------
static void mystery(){
  int n = gModes.size();
  int m = random(n);
  choice[0] = m;
  for (int k = 1; k < 4; k++){
    int c; bool dup;
    do { c = random(n); dup = false; for (int j = 0; j < k; j++) if (choice[j] == c) dup = true; } while (dup);
    choice[k] = c;
  }
  for (int k = 3; k > 0; k--){ int j = random(k + 1); int t = choice[k]; choice[k] = choice[j]; choice[j] = t; }
  answered = false;
  select(m, true);
  startPlay();
}
static void answer(int i){
  good = choice[i] == cur;
  scoreN++; if (good) scoreOk++;
  answered = true; save();
  drawHeader(); drawBar();
}

static void showScreen(){
  switch (scr){
    case S_LIST: drawList(); break;
    case S_PLAY: drawPlay(); break;
    case S_SHEET: drawSheet(); break;
    case S_SET: drawSettings(); break;
    case S_LANG: drawLang(); break;
    default: break;
  }
}

// ---- touchers -----------------------------------------------------------------------------------------------------------
static Scr setBack = S_LIST;
static void openSettings(){ if (scr != S_SET && scr != S_LANG) setBack = scr; scr = S_SET; drawSettings(); }

static void onTap(int x, int y){
  int b = hit(x, y);
  switch (scr){
    case S_LIST:
      if (b == B_MYST){ mystery(); return; }
      if (b == B_SET){ openSettings(); return; }
      if (y >= LTOP){
        int r = listTop + (y - LTOP) / ROWH;
        if (r < (int)items.size() && items[r].mode >= 0){ select(items[r].mode, false); startPlay(); }
      }
      return;
    case S_PLAY:
      if (quiz && !answered && b >= B_A0 && b < B_A0 + 4){ answer(b - B_A0); return; }
      if (b == B_LIST){ playerStop(); quiz = false; scr = S_LIST; listShowCurrent(); drawList(); return; }
      if (!quiz && b == B_PREVS){ stepSignal(-1); return; }
      if (!quiz && b == B_NEXTS){ stepSignal(+1); return; }
      if (b == B_PLAY || (b < 0 && y >= ARY && y < ARY + areaH())){ playerPlaying() ? stopPlay() : startPlay(); return; }
      if (b == B_SHEET && (!quiz || answered)){ buildSheet(); sheetPage = 0; scr = S_SHEET; drawSheet(); return; }
      if (b == B_MYST || b == B_NEXT){ mystery(); return; }
      return;
    case S_SHEET:
      if (b == B_BACK){ scr = S_PLAY; drawPlay(); return; }
      if (b == B_UP && sheetPage > 0){ sheetPage--; drawSheet(); return; }
      if (b == B_DOWN && sheetPage + 1 < sheetPages()){ sheetPage++; drawSheet(); return; }
      if (b == B_PLAY){ playerPlaying() ? playerStop() : startPlay(); delay(60); drawSheet(); return; }
      return;
    case S_SET:
      if (b == B_OK){ scr = setBack; if (scr == S_LIST){ buildItems(); listShowCurrent(); } showScreen(); return; }
      if (b >= B_ROW0 && b < B_ROW0 + SET_N){
        switch (b - B_ROW0){
          case 0: scr = S_LANG; drawLang(); return;
          case 1: spkOn = !spkOn; playerSetSpeaker(spkOn); break;
          case 2: {
            btOn = !btOn; save();
            tft.fillScreen(U.bg); text(T("bt") + (btOn ? " ✓" : " ✗"), W / 2, H / 2, U.acc, U.bg, MC_DATUM);
            delay(700); ESP.restart();
          }
          case 3: loopOn = !loopOn; playerSetLoop(loopOn); break;
          case 4: noiseI = (noiseI + 1) % sizeof(NOISE_LV); applyNoise(); if (nrows) loadFingerprint(view == V_FP); break;
          case 5: volI = (volI + 1) % sizeof(VOL_LV); playerSetVolume(VOL_LV[volI] / 100.0f); break;
          case 6: night = !night; buildColors(); directBacklight(); break;
        }
        save(); drawSettings();
      }
      return;
    case S_LANG:
      if (b == B_OK){ scr = S_SET; drawSettings(); return; }
      if (b >= B_LANG0 && b < B_LANG0 + (int)gLangs.size()){ setLang(b - B_LANG0); bodyFont(); scr = S_SET; drawSettings(); }
      return;
    default: return;
  }
}

static void onSwipe(int dx, int dy){
  bool horiz = abs(dx) > 2 * abs(dy) && abs(dx) > 60, vert = abs(dy) > 2 * abs(dx) && abs(dy) > 30;
  if (scr == S_LIST && vert){
    int steps = max(1, abs(dy) / ROWH) * (dy < 0 ? 1 : -1);
    int old = listTop;
    listTop = constrain(listTop + steps * 2, 0, max(0, (int)items.size() - LROWS));
    if (listTop != old) drawList();
  }
  else if (scr == S_PLAY && horiz){
    view = view == V_WF ? V_FP : V_WF;
    if (view == V_FP && nrows) loadFingerprint(true);
    else for (int y = 0; y < ARH; y++) memset(areaRow[y], 0, W);
    if (!playerPlaying()) headP = -1;
    pushImages();
  }
  else if (scr == S_SHEET && vert){
    int p = constrain(sheetPage + (dy < 0 ? 1 : -1), 0, sheetPages() - 1);
    if (p != sheetPage){ sheetPage = p; drawSheet(); }
  }
}

// ---- demarrage ------------------------------------------------------------------------------------------------------------------
void setup(){
  Serial.begin(921600);
  bootReturnToLauncherNext();
  bootClaimName("vsisa");
  chimePlay();
  directInit(tft);
  load();
  buildColors();
  for (int i = 0; i < 256; i++) P10[i] = powf(10, (DB0 + i * DBQ) / 10);
  for (int i = 0; i < 256; i++) EXPR[i] = -logf((i + 0.5f) / 256);
  randomSeed(esp_random());
  if (!btOn) esp_bt_controller_mem_release(ESP_BT_MODE_BTDM);
  else {
    btAudioStart();
    uint32_t t = millis();
    while (millis() - t < 2500) delay(50);                    // la pile Bluetooth s'installe
  }
  sdOk = playerBegin(btOn) && dataLoadIndex();
  strip = (uint16_t*)malloc(W * STRIP * 2);
  bool mem = strip && allocRows(specRow, SPH) && allocRows(areaRow, ARH);
  memset(headRow, C_HEAD, W);
  Serial.printf("[vsisa] SD %s, images %s, %u Ko libres\n", sdOk ? "OK" : "ABSENTE", mem ? "OK" : "MEMOIRE INSUFFISANTE", ESP.getFreeHeap() / 1024);
  if (!mem && btOn){ btEnabledSave(false); delay(500); ESP.restart(); }
  if (!sdOk){
    scr = S_NOSD;
    tft.fillScreen(U.bg); tft.setTextDatum(MC_DATUM); tft.setTextColor(U.acc, U.bg);
    tft.drawString("VSISA v" APP_VERSION, W / 2, 70, 4);
    tft.setTextColor(U.text, U.bg);
    tft.drawString("Carte SD : dossier /vsisa introuvable", W / 2, 120, 2);
    tft.drawString("SD card: /vsisa folder not found", W / 2, 142, 2);
    tft.setTextColor(U.dim, U.bg);
    tft.drawString("github.com/ic3fr/VSISA : src/mcu/build_sd.py", W / 2, 180, 1);
    tft.drawString("Appui 5 s : lanceur", W / 2, 210, 2);
    return;
  }
  langI = max(0, langIndex(langCode));
  langCode = gLangs[langI].code;
  dataLoadLang(langCode);
  bodyFont();
  playerSetSpeaker(spkOn);
  playerSetVolume(VOL_LV[volI] / 100.0f);
  playerSetNoise(noiseLevel());
  playerStart();
  buildItems();
  cur = constrain(lastMode, 0, (int)gModes.size() - 1);
  openSignal(cur, 0); makeTicks(); if (nrows) loadFingerprint(false);
  listShowCurrent();
  scr = S_LIST;
  drawList();
  Serial.printf("[vsisa] pret, %u Ko libres\n", ESP.getFreeHeap() / 1024);
}

void loop(){
  static Gesture g;
  static bool down = false;
  static int x0 = 0, y0 = 0, lx = 0, ly = 0;
  static uint32_t t0 = 0;
  g.delayTap = false;
  int x = 0, y = 0;
  bool now = touchReadLandscape(x, y);
  GestEvt ev = g.feed(now, x, y);
  if (now && !down){ down = true; x0 = lx = x; y0 = ly = y; t0 = millis(); }
  else if (now){ lx = x; ly = y; }
  else if (down){
    down = false;
    if (millis() - t0 < 800 && scr != S_NOSD) onSwipe(lx - x0, ly - y0);
  }
  if (ev == GE_LONG){ playerStop(); bootOpenLauncherMenu(); }
  if (scr == S_NOSD){ delay(20); return; }
  if (ev == GE_TAP) onTap(g.tapX, g.tapY);
  else if (ev == GE_DOUBLE && scr == S_PLAY && g.tapY >= ARY && g.tapY < ARY + areaH()){
    if (playerPlaying()) stopPlay();                         // le 1er toucher a lance le son
    openSettings();
  }
  if (scr == S_PLAY) updatePlay();
  else if (wasPlaying && !playerPlaying()){ wasPlaying = false; if (scr == S_SHEET) drawSheet(); }
  delay(scr == S_PLAY ? 4 : 15);
}
