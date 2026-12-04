// ============================================================================
//  board_config.h  —  Brochage NiceMCU-32S-DEV 2.8IPS
//  Source : github.com/NiceMCU-01/NiceMCU-32S-DEV_2.8IPS
//           include/nicemcu/board_config.h  (valeurs CONFIRMEES)
//  (Les pins de l'ecran ST7789 sont passees a TFT_eSPI via platformio.ini.)
// ============================================================================
#pragma once

// ---- Ecran ST7789 (SPI) — reference, geres par TFT_eSPI --------------------
#define PIN_TFT_MOSI   13
#define PIN_TFT_SCLK   14
#define PIN_TFT_CS     15
#define PIN_TFT_DC     12
#define PIN_TFT_RST     2    // reset PARTAGE avec le tactile
#define PIN_BACKLIGHT  25
// Polarite du retroeclairage : 0 = actif-HAUT (HIGH = allume), 1 = actif-BAS.
// Si l'ecran reste noir apres le demarrage, inverser cette valeur.
#define BL_ACTIVE_LOW   0

// ---- Tactile CST816D (I2C) -------------------------------------------------
#define PIN_TOUCH_SDA  33
#define PIN_TOUCH_SCL  32
#define PIN_TOUCH_INT  36    // /!\ GPIO36 input-only sur ESP32 (OK pour un INT)
#define PIN_TOUCH_RST   2    // partage avec l'ecran (kSharedReset)
#define TOUCH_ADDR    0x15
#define TOUCH_I2C_HZ 400000

// ---- Carte microSD (bus VSPI) --------------------------------------------------
// CS = GPIO5 VERIFIE sur la carte (sonde de broches). Le connecteur marque "SPI"
// (IO27 CS) est un connecteur d'extension distinct, pas le lecteur SD.
#define PIN_SD_CS       5
#define PIN_SD_SCK     18
#define PIN_SD_MISO    19
#define PIN_SD_MOSI    23

// ---- Ecran ---------------------------------------------------------------
#define SCREEN_W 240
#define SCREEN_H 320

// ---- Backlight PWM (LEDC) --------------------------------------------------
#define BL_LEDC_CHANNEL 0
#define BL_LEDC_FREQ    5000
#define BL_LEDC_RES     8      // 8 bits -> 0..255
