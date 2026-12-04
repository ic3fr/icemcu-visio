// ============================================================================
//  display.cpp
// ============================================================================
#include "display.h"
#include "mirror.h"
#include "board_config.h"
#include <TFT_eSPI.h>
#include <lvgl.h>
#include <Wire.h>
#include "gesture.h"
#include "touch.h"
#include "theme.h"
#include "bootsel.h"

static TFT_eSPI tft = TFT_eSPI();

// ---- orientation ---------------------------------------------------------------
// Par defaut PAYSAGE 320x240 (setRotation 1, USB a droite ; a l'envers -> 3).
// displaySetPortrait(true) bascule en PORTRAIT 240x320 (setRotation 0), utilise
// par le menu du lanceur.
#define LCD_ROTATION 1
#define LCD_HOR 320
#define LCD_VER 240
static bool sPortrait = false;
static lv_disp_drv_t disp_drv;

// tactile natif (portrait, x:0..239, y:0..319) -> coordonnees ecran
static void toScreen(int rx, int ry, int& x, int& y){
  if (sPortrait){
    x = constrain(rx, 0, SCREEN_W - 1);
    y = constrain(ry, 0, SCREEN_H - 1);
  } else {
    x = constrain(ry, 0, LCD_HOR - 1);
    y = constrain((SCREEN_W - 1) - rx, 0, LCD_VER - 1);
    touchCalApply(x, y);                          // calibrage (parametres du lanceur)
  }
}

// ---- buffers LVGL (double buffer partiel ; garde la RAM statique basse) -----
static const uint32_t BUF_LINES = 16;
static lv_disp_draw_buf_t draw_buf;
static lv_color_t buf1[LCD_HOR * BUF_LINES];
static lv_color_t buf2[LCD_HOR * BUF_LINES];

// ---- flush : envoie un bloc a l'ecran --------------------------------------
static void flush_cb(lv_disp_drv_t* drv, const lv_area_t* area, lv_color_t* px){
  uint32_t w = area->x2 - area->x1 + 1;
  uint32_t h = area->y2 - area->y1 + 1;
  tft.startWrite();
  tft.setAddrWindow(area->x1, area->y1, w, h);
  tft.pushColors((uint16_t*)px, w * h, true);
  tft.endWrite();
  lv_disp_flush_ready(drv);
}

// ---- tactile CST816D : lecture directe I2C ---------------------------------
static bool touchRead(int& x, int& y){ return touchReadRaw(x, y); }   // touch.cpp

// lecture tactile en coordonnees ecran (selon l'orientation), utilisable hors LVGL
bool displayTouchRead(int& x, int& y){
  int rx, ry;
  if (!touchRead(rx, ry)) return false;
  toScreen(rx, ry, x, y);
  return true;
}

// gestes communs (double toucher, appui 5 s) : actives par displayEnableGestures()
static void (*sOnDouble)() = nullptr;
static void (*sOnTap)(int, int) = nullptr;
static bool sGestOn = false, sDoublePending = false, sLongPending = false, sTapPending = false;
static int sTapX, sTapY;
static Gesture sGest;

static void touch_cb(lv_indev_drv_t* drv, lv_indev_data_t* data){
  int rx, ry;
  bool down = touchRead(rx, ry);
  if (down){
    int lx, ly;
    toScreen(rx, ry, lx, ly);
    data->point.x = lx;
    data->point.y = ly;
    data->state = LV_INDEV_STATE_PRESSED;
  } else {
    data->state = LV_INDEV_STATE_RELEASED;
  }
  if (sGestOn){
    GestEvt e = sGest.feed(down, data->point.x, data->point.y);
    if (e == GE_DOUBLE) sDoublePending = true;
    if (e == GE_TAP){ sTapPending = true; sTapX = sGest.tapX; sTapY = sGest.tapY; }
    if (e == GE_LONG) sLongPending = true;
  }
}

void displayEnableGestures(void (*onDoubleTap)(), void (*onTap)(int x, int y)){
  sOnDouble = onDoubleTap;
  sOnTap = onTap;
  // toucher simple signale tout de suite (pas d'attente du double toucher) :
  // l'appli ouvre son menu aussitot, et le referme si un double toucher suit
  sGest.delayTap = false;
  sGestOn = true;
}

// ---- retroeclairage (GPIO25, polarite dans board_config.h) -----------------
static int sBright = -1, sLastPct = 100;     // luminosite generale (theme.h), dernier reglage
void displaySetBrightness(int pct){             // reglage en direct (curseur du lanceur)
  sBright = constrain(pct, 10, 100);
  displaySetBacklight(sLastPct);
}

void displaySetBacklight(int pct){
  if (pct < 0) pct = 0; if (pct > 100) pct = 100;
  sLastPct = pct;
  if (sBright < 0) sBright = brightLoad();
  pct = pct * sBright / 100;
  uint32_t duty = (uint32_t)(255 * pct / 100);
  if (BL_ACTIVE_LOW) duty = 255 - duty;
  ledcWrite(BL_LEDC_CHANNEL, duty);
  Serial.printf("[ecran] retroeclairage %d%% (duty %u)\n", pct, duty);
}

void displayInit(){
  // Backlight PWM
  ledcSetup(BL_LEDC_CHANNEL, BL_LEDC_FREQ, BL_LEDC_RES);
  ledcAttachPin(PIN_BACKLIGHT, BL_LEDC_CHANNEL);
  displaySetBacklight(0);                 // eteint pendant l'init (anti-flash)

  // Ecran
  tft.init();
  tft.setRotation(LCD_ROTATION);          // paysage 320x240
  tft.fillScreen(TFT_BLACK);

  // Tactile (I2C). Le reset est partage avec l'ecran : il a deja ete pulse
  // par tft.init(), on ne le retouche donc pas ici.
  Wire.begin(PIN_TOUCH_SDA, PIN_TOUCH_SCL, TOUCH_I2C_HZ);

  // LVGL
  lv_init();
  lv_disp_draw_buf_init(&draw_buf, buf1, buf2, LCD_HOR * BUF_LINES);

  lv_disp_drv_init(&disp_drv);
  disp_drv.hor_res  = LCD_HOR;
  disp_drv.ver_res  = LCD_VER;
  disp_drv.flush_cb = flush_cb;
  disp_drv.draw_buf = &draw_buf;
  lv_disp_drv_register(&disp_drv);

  static lv_indev_drv_t indev_drv;
  lv_indev_drv_init(&indev_drv);
  indev_drv.type    = LV_INDEV_TYPE_POINTER;
  indev_drv.read_cb = touch_cb;
  lv_indev_drv_register(&indev_drv);

  displaySetBacklight(100);
  // ecran deporte (ICE INSTALLER) : a l'activation, LVGL redessine tout l'ecran
  mirrorSetRedraw([](){ lv_obj_invalidate(lv_scr_act()); lv_obj_invalidate(lv_layer_top()); });
}

void displayTick(){
  static uint32_t last = 0;
  uint32_t now = millis();
  lv_tick_inc(now - last);
  last = now;
  uint32_t t0 = millis();
  lv_timer_handler();
  uint32_t dt = millis() - t0;
  if (dt > 120) Serial.printf("[lent] rendu ecran %u ms\n", dt);   // diagnostic des lenteurs
  if (sLongPending){                      // appui 5 s : retour au lanceur
    sLongPending = false;
    Serial.println("[geste] appui long -> lanceur");
    bootOpenLauncherMenu();
  }
  if (sDoublePending){                    // double toucher : parametres
    sDoublePending = false;
    if (sOnDouble) sOnDouble();
  }
  if (sTapPending){                       // toucher simple : barre des menus
    sTapPending = false;
    if (sOnTap) sOnTap(sTapX, sTapY);
  }
}

void displayPushRgb565(int x, int y, int w, int h, uint16_t* px){
  tft.startWrite();
  tft.setAddrWindow(x, y, w, h);
  tft.pushColors(px, w * h, true);     // meme ordre d'octets que le rendu LVGL
  tft.endWrite();
}

// ---- calibrage du tactile (parametres du lanceur) ---------------------------------
// 4 croix pres des coins : on mesure ou le doigt est lu (sans correction), on en deduit une
// correction lineaire par axe (moindres carres), puis une 5e croix au centre verifie.
static bool calPoint(int tx, int ty, int& mx, int& my, const char* msg){
  tft.fillScreen(TFT_BLACK);
  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(TFT_WHITE, TFT_BLACK);
  tft.drawString("CALIBRAGE DE L'ECRAN", 160, 100, 2);
  tft.setTextColor(TFT_LIGHTGREY, TFT_BLACK);
  tft.drawString(msg, 160, 124, 2);
  tft.drawString("toucher le centre de la croix rouge", 160, 144, 2);
  tft.drawFastHLine(tx - 14, ty, 29, TFT_RED); tft.drawFastVLine(tx, ty - 14, 29, TFT_RED);
  tft.drawCircle(tx, ty, 6, TFT_RED);
  uint32_t t0 = millis();
  int rx, ry;
  while (touchReadRaw(rx, ry)){ delay(10); if (millis() - t0 > 20000) return false; }   // doigt leve d'abord
  while (!touchReadRaw(rx, ry)){ delay(10); if (millis() - t0 > 30000) return false; }
  long sx = 0, sy = 0; int n = 0;
  uint32_t t1 = millis();
  while (touchReadRaw(rx, ry)){                  // moyenne pendant l'appui (apres 80 ms)
    if (millis() - t1 > 80){ sx += ry; sy += (SCREEN_W - 1) - rx; n++; }
    delay(10);
  }
  if (!n){ sx = ry; sy = (SCREEN_W - 1) - rx; n = 1; }
  mx = sx / n; my = sy / n;
  tft.fillCircle(tx, ty, 8, TFT_GREEN);
  delay(250);
  return true;
}
static void fit(const float* a, const float* b, int n, float& k, float& c){   // b = k*a + c
  float sa = 0, sb = 0, saa = 0, sab = 0;
  for (int i = 0; i < n; i++){ sa += a[i]; sb += b[i]; saa += a[i] * a[i]; sab += a[i] * b[i]; }
  float d = n * saa - sa * sa;
  k = fabsf(d) < 1e-3f ? 1 : (n * sab - sa * sb) / d;
  c = (sb - k * sa) / n;
}
bool displayCalibrate(){
  static const int T[4][2] = { {30, 30}, {290, 30}, {290, 210}, {30, 210} };
  static const char* const M[4] = { "1 / 5 : en haut a gauche", "2 / 5 : en haut a droite",
                                    "3 / 5 : en bas a droite", "4 / 5 : en bas a gauche" };
  float tx[4], ty[4], mx[4], my[4];
  for (int i = 0; i < 4; i++){
    int x, y;
    if (!calPoint(T[i][0], T[i][1], x, y, M[i])) return false;
    tx[i] = T[i][0]; ty[i] = T[i][1]; mx[i] = x; my[i] = y;
    Serial.printf("[calibrage] cible %d,%d lue %d,%d\n", T[i][0], T[i][1], x, y);
  }
  float ax, bx, ay, by;
  fit(mx, tx, 4, ax, bx);
  fit(my, ty, 4, ay, by);
  // verification au centre avec la nouvelle correction
  int x, y;
  if (!calPoint(160, 120, x, y, "5 / 5 : verification au centre")) return false;
  float cx = ax * x + bx, cy = ay * y + by;
  float err = sqrtf((cx - 160) * (cx - 160) + (cy - 120) * (cy - 120));
  bool ok = ax > 0.7f && ax < 1.4f && ay > 0.7f && ay < 1.4f && err < 20;
  Serial.printf("[calibrage] x' = %.3f x %+.1f, y' = %.3f y %+.1f, ecart au centre %.0f px -> %s\n",
                ax, bx, ay, by, err, ok ? "enregistre" : "refuse");
  tft.fillScreen(TFT_BLACK);
  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(ok ? TFT_GREEN : TFT_RED, TFT_BLACK);
  tft.drawString(ok ? "Calibrage enregistre" : "Calibrage refuse : a refaire", 160, 110, 2);
  char b[48]; snprintf(b, sizeof(b), "ecart au centre : %.0f px", err);
  tft.setTextColor(TFT_LIGHTGREY, TFT_BLACK);
  tft.drawString(b, 160, 134, 2);
  if (ok) touchCalSet(ax, bx, ay, by);
  delay(1800);
  lv_obj_invalidate(lv_scr_act());
  return ok;
}

void displaySetPortrait(bool portrait){
  if (portrait == sPortrait) return;
  sPortrait = portrait;
  tft.setRotation(portrait ? 0 : LCD_ROTATION);
  tft.fillScreen(TFT_BLACK);
  disp_drv.hor_res = portrait ? SCREEN_W : LCD_HOR;
  disp_drv.ver_res = portrait ? SCREEN_H : LCD_VER;
  lv_disp_drv_update(lv_disp_get_default(), &disp_drv);
}

bool displayIsPortrait(){ return sPortrait; }

TFT_eSPI& displayTft(){ return tft; }
