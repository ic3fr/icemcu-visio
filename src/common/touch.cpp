// ============================================================================
//  touch.cpp
// ============================================================================
#include "touch.h"
#include "mirror.h"
#include "board_config.h"
#include "theme.h"
#include <TFT_eSPI.h>
#include <Wire.h>
#include <Preferences.h>

// ---- calibrage (parametres du lanceur) : correction lineaire en paysage, commune a toutes
// les applis : x' = ax * x + bx, y' = ay * y + by (NVS "touch") -------------------------------
static bool sCalLoaded = false, sLastMirror = false;
static float sAx = 1, sBx = 0, sAy = 1, sBy = 0;
static void calLoad(){
  if (sCalLoaded) return;
  sCalLoaded = true;
  Preferences p; p.begin("touch", true);
  sAx = p.getFloat("ax", 1); sBx = p.getFloat("bx", 0); sAy = p.getFloat("ay", 1); sBy = p.getFloat("by", 0);
  p.end();
  if (sAx < 0.7f || sAx > 1.4f || sAy < 0.7f || sAy > 1.4f){ sAx = sAy = 1; sBx = sBy = 0; }   // valeurs absurdes
}
void touchCalApply(int& x, int& y){
  if (sLastMirror) return;                   // clic d'ICE INSTALLER : deja exact
  calLoad();
  x = constrain((int)lroundf(sAx * x + sBx), 0, 319);
  y = constrain((int)lroundf(sAy * y + sBy), 0, 239);
}
void touchCalSet(float ax, float bx, float ay, float by){
  sAx = ax; sBx = bx; sAy = ay; sBy = by; sCalLoaded = true;
  Preferences p; p.begin("touch", false);
  p.putFloat("ax", ax); p.putFloat("bx", bx); p.putFloat("ay", ay); p.putFloat("by", by);
  p.end();
}
void touchCalGet(float& ax, float& bx, float& ay, float& by){ calLoad(); ax = sAx; bx = sBx; ay = sAy; by = sBy; }

bool touchReadRaw(int& rx, int& ry){
  mirrorPoll();                              // commandes d'ICE INSTALLER (ecran deporte)
  int mx, my;
  sLastMirror = false;
  if (mirrorTouch(mx, my)){ rx = (SCREEN_W - 1) - my; ry = mx; sLastMirror = true; return true; }   // clic sur la page
  Wire.beginTransmission(TOUCH_ADDR);
  Wire.write(0x02);                          // registre : nombre de points, puis X, Y
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom(TOUCH_ADDR, 5) < 5) return false;
  uint8_t f = Wire.read(), xh = Wire.read(), xl = Wire.read(), yh = Wire.read(), yl = Wire.read();
  if (!f) return false;
  rx = ((xh & 0x0F) << 8) | xl;
  ry = ((yh & 0x0F) << 8) | yl;
  return true;
}

bool touchReadLandscape(int& x, int& y){
  int rx, ry;
  if (!touchReadRaw(rx, ry)) return false;
  x = constrain(ry, 0, 319);
  y = constrain((SCREEN_W - 1) - rx, 0, 239);
  touchCalApply(x, y);
  return true;
}

void directBacklight(){
  int pct = PALS[themeLoad()].backlight * brightLoad() / 100;
  uint32_t duty = 255 * pct / 100;
  if (BL_ACTIVE_LOW) duty = 255 - duty;
  ledcWrite(BL_LEDC_CHANNEL, duty);
}

void directInit(TFT_eSPI& tft){
  ledcSetup(BL_LEDC_CHANNEL, BL_LEDC_FREQ, BL_LEDC_RES);
  ledcAttachPin(PIN_BACKLIGHT, BL_LEDC_CHANNEL);
  ledcWrite(BL_LEDC_CHANNEL, BL_ACTIVE_LOW ? 255 : 0);   // eteint pendant l'init
  tft.init();
  tft.setRotation(1);                        // paysage 320 x 240
  tft.fillScreen(TFT_BLACK);
  // le reset du tactile est partage avec l'ecran : deja pulse par tft.init()
  Wire.begin(PIN_TOUCH_SDA, PIN_TOUCH_SCL, TOUCH_I2C_HZ);
  directBacklight();
}
