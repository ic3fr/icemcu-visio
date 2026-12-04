// ============================================================================
//  VISAGE  —  visage "hologramme" pour une intelligence artificielle
//
//  Tete tiree d'un vrai scan 3D (Lee Perry-Smith, CC-BY 3.0 ;
//  scripts/make_holo.py) : peau de points fins eclaires, noeuds lumineux
//  relies a leurs voisins, uniquement la face tournee vers l'ecran (holo.cpp).
//  Couleurs RGB par defaut, teintees par l'humeur (colere rouge, joie verte,
//  surprise jaune-orange, tristesse bleue) ; ou couleurs du theme.
//  Animation : la tete tourne doucement, la bouche s'ouvre quand il parle
//  (et la lueur s'intensifie), sourire / moue selon l'expression, clignements.
//
//  Toucher : un toucher = il parle un moment (et change d'humeur en auto) ;
//            double toucher = reglages (fermes par OK) ; appui 5 s = lanceur.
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
#include "holo.h"
#include "mood.h"
#include "chime.h"

static TFT_eSPI tft;
static Palette P;
static uint8_t themeId;
static const int BX = 40;                          // le visage occupe le carre 240 x 240 a droite

// ---- reglages -----------------------------------------------------------------------------------
static int dens = 1;                               // densite de la peau (0..3)
static bool talkOn = true, turnOn = true, moodOn = true, rgbOn = true, contOn = false;

// ---- expressions et humeur ------------------------------------------------------------------------
struct Expr { float smile, eyeOpen, mouthOpen; };
enum { EX_NEUTRAL = 0, EX_SMILE, EX_SURPRISE, EX_SAD, EX_ANGRY, EX_N };
static const char* EXPR_NAME[EX_N] = { "NEUTRE", "JOIE", "SURPRIS", "TRISTE", "COLERE" };
static const Expr EXPRS[EX_N] = {
  { 0.05f, 1.00f, 0.00f },   // neutre
  { 1.00f, 0.80f, 0.10f },   // joie
  { 0.00f, 1.35f, 0.55f },   // surprise
  {-0.80f, 0.85f, 0.00f },   // tristesse
  {-0.40f, 0.70f, 0.05f },   // colere
};
// couleur d'humeur : r, g, b, force du melange avec l'arc-en-ciel
static const float MOOD_COL[EX_N][4] = { {1, 1, 1, 0}, {0.15f, 1.0f, 0.30f, 0.75f}, {1.0f, 0.75f, 0.10f, 0.70f},
                                         {0.20f, 0.35f, 1.0f, 0.75f}, {1.0f, 0.12f, 0.08f, 0.85f} };
static Expr cur = EXPRS[EX_NEUTRAL];
static int expr = EX_NEUTRAL;
static Mood mood = { 1, 1, 1, 0 };

// ---- animation ---------------------------------------------------------------------------------------
static float tSec = 0, yaw = 0, pitch = 0, talk = 0, blink = 0, syllTarget = 0;
static uint32_t talkUntil = 0, nextSyll = 0, nextBlink = 0, nextExpr = 0, nextTalk = 0, blinkStart = 0;
static float frand(){ return (esp_random() & 0xFFFF) / 65535.0f; }

static void animate(){
  uint32_t now = millis();
  tSec = now / 1000.0f;
  // tete : va-et-vient lent (le visage de trois quarts de chaque cote)
  float yawT = turnOn ? 0.55f * sinf(tSec * 0.45f) + 0.08f * sinf(tSec * 1.3f) : 0;
  float pitT = turnOn ? 0.10f * sinf(tSec * 0.31f) : 0;
  yaw += (yawT - yaw) * 0.08f; pitch += (pitT - pitch) * 0.08f;
  // humeur : une nouvelle toutes les 6 a 10 s en automatique ; sinon visage neutre
  if (!moodOn) expr = EX_NEUTRAL;
  else if (now > nextExpr){ expr = esp_random() % EX_N; nextExpr = now + 6000 + esp_random() % 4000; }
  const Expr& tg = EXPRS[expr];
  cur.smile += (tg.smile - cur.smile) * 0.06f;
  cur.eyeOpen += (tg.eyeOpen - cur.eyeOpen) * 0.06f;
  cur.mouthOpen += (tg.mouthOpen - cur.mouthOpen) * 0.06f;
  const float* mc = MOOD_COL[expr];
  if (mc[3] > 0){ mood.r += (mc[0] - mood.r) * 0.04f; mood.g += (mc[1] - mood.g) * 0.04f; mood.b += (mc[2] - mood.b) * 0.04f; }
  mood.amt += (mc[3] - mood.amt) * 0.04f;
  // parole : syllabes de 90 a 220 ms ; il parle de temps en temps
  if (talkOn && now > nextTalk && now > talkUntil){ talkUntil = now + 1500 + esp_random() % 3000; nextTalk = talkUntil + 1500 + esp_random() % 5000; }
  if (now < talkUntil){
    if (now > nextSyll){ syllTarget = 0.25f + 0.75f * frand(); if (frand() < 0.2f) syllTarget = 0; nextSyll = now + 90 + esp_random() % 130; }
  } else syllTarget = 0;
  talk += (syllTarget - talk) * 0.35f;
  // clignement : toutes les 2,5 a 6 s, ~160 ms
  if (now > nextBlink){ blinkStart = now; nextBlink = now + 2500 + esp_random() % 3500; }
  float ph = (now - blinkStart) / 160.0f;
  blink = ph < 1 ? sinf(ph * PI) : 0;
}

// bandeau a gauche : nom, humeur, densite
static void drawInfo(){
  uint16_t cD = tft.color565((P.dim >> 16) & 255, (P.dim >> 8) & 255, P.dim & 255);
  uint16_t cA = tft.color565((P.accent >> 16) & 255, (P.accent >> 8) & 255, P.accent & 255);
  tft.fillRect(0, 0, BX, 240, TFT_BLACK);
  tft.setTextDatum(TL_DATUM);
  tft.setTextColor(cA, TFT_BLACK); tft.drawString("VISAGE", 1, 4, 1);
  tft.setTextColor(cD, TFT_BLACK); tft.drawString("v" APP_VERSION, 1, 14, 1);
  char b[12]; snprintf(b, sizeof(b), "%.6s", EXPR_NAME[expr]);
  tft.setTextColor(cA, TFT_BLACK); tft.drawString(b, 1, 34, 1);
  snprintf(b, sizeof(b), "%d", holoPoints());
  tft.setTextColor(cD, TFT_BLACK); tft.drawString(b, 1, 50, 1); tft.drawString("points", 1, 60, 1);
}

// ---- reglages (double toucher) -------------------------------------------------------------------
static bool menuOn = false;
static DMenu menu = { "VISAGE v" APP_VERSION, 5, { "Parle", "Tourne", "Humeur", "RGB", "Contour" },
                      { true, true, true, true, false },
                      "DENSITE DE LA PEAU (points)", 4, { "6600", "9700", "13000", "18300" }, 1, false };
static void save(){
  Preferences p; p.begin("visage", false);
  p.putUChar("dens", dens); p.putBool("parle", talkOn); p.putBool("tourne", turnOn);
  p.putBool("humeur", moodOn); p.putBool("rgb", rgbOn); p.putBool("contour", contOn);
  p.end();
}

void setup(){
  Serial.begin(921600);                 // meme vitesse que le lanceur : ICE INSTALLER reste connecte (ecran deporte)
  bootReturnToLauncherNext();
  bootClaimName("visage");
  chimePlay();                               // petites notes de demarrage (haut-parleur)
  directInit(tft);
  themeId = themeLoad(); P = PALS[themeId];
  { Preferences p; p.begin("visage", true);
    dens = constrain((int)p.getUChar("dens", 1), 0, HOLO_LEVELS - 1);
    talkOn = p.getBool("parle", true); turnOn = p.getBool("tourne", true);
    moodOn = p.getBool("humeur", true); rgbOn = p.getBool("rgb", true); contOn = p.getBool("contour", false);
    p.end(); }
  if (!holoBegin(themeId)) Serial.println("[visage] memoire insuffisante");
  holoSetLevel(dens);
  drawInfo();
  Serial.printf("[visage] pret, %d points de peau, %u Ko libres\n", holoPoints(), ESP.getFreeHeap() / 1024);
}

void loop(){
  static Gesture g;
  int x = 0, y = 0;
  bool now = touchReadLandscape(x, y);
  g.delayTap = !menuOn;
  GestEvt ev = g.feed(now, x, y);
  if (ev == GE_LONG) bootOpenLauncherMenu();
  if (menuOn){
    if (ev == GE_TAP || ev == GE_DOUBLE){
      int r = dmenuTap(menu, g.tapX, g.tapY);
      if (r == DM_CLOSE){ menuOn = false; tft.fillScreen(TFT_BLACK); drawInfo(); return; }
      if (r == DM_THEME){ themeId = themeLoad(); P = PALS[themeId]; directBacklight(); holoSetTheme(themeId); }
      if (r == DM_BRIGHT) directBacklight();
      if (r == DM_CHOICE){ dens = menu.choice; holoSetLevel(dens); }
      if (r >= DM_OPT0){
        talkOn = menu.optOn[0]; turnOn = menu.optOn[1]; moodOn = menu.optOn[2];
        rgbOn = menu.optOn[3]; contOn = menu.optOn[4];
      }
      if (r != DM_NONE){ save(); dmenuDraw(tft, menu); }
    }
    delay(10);
    return;
  }
  if (ev == GE_TAP){                                  // il parle un moment ; nouvelle humeur en auto
    talkUntil = millis() + 2500;
    if (moodOn){ expr = esp_random() % EX_N; nextExpr = millis() + 8000; }
  }
  if (ev == GE_DOUBLE){
    menuOn = true;
    menu.choice = dens;
    menu.optOn[0] = talkOn; menu.optOn[1] = turnOn; menu.optOn[2] = moodOn; menu.optOn[3] = rgbOn; menu.optOn[4] = contOn;
    dmenuDraw(tft, menu);
    return;
  }
  animate();
  HoloAnim ha = { yaw, pitch, constrain(cur.mouthOpen + talk * 0.9f, 0.0f, 1.2f), cur.smile, talk,
                  max(0.05f, cur.eyeOpen * (1 - blink)), tSec, rgbOn, contOn, mood };
  holoRender(tft, BX, ha);

  static int lastE = -1;
  if (expr != lastE){ lastE = expr; drawInfo(); }
  static uint32_t tF = 0, nF = 0;                     // images par seconde (journal)
  nF++;
  if (millis() - tF >= 3000){ Serial.printf("[visage] %.1f img/s, %d points, %u Ko libres\n", nF * 1000.0f / (millis() - tF), holoPoints(), ESP.getFreeHeap() / 1024); tF = millis(); nF = 0; }
}
