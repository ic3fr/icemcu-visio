// ============================================================================
//  display.h  —  TFT_eSPI + LVGL + tactile CST816D + retroeclairage PWM
// ============================================================================
#pragma once
#include <Arduino.h>

class TFT_eSPI;

void displayInit();                 // init ecran, LVGL, tactile, backlight
void displayTick();                 // a appeler dans loop()
void displaySetBacklight(int pct);  // 0..100 (%), x luminosite generale, gere l'inversion actif-bas
void displaySetBrightness(int pct); // luminosite generale 10..100 % (sans l'enregistrer)
// Envoie un bloc de pixels RGB565 (uint16 natifs) directement a l'ecran, sans LVGL.
void displayPushRgb565(int x, int y, int w, int h, uint16_t* px);
// Lecture tactile en coordonnees ecran (selon l'orientation), hors LVGL.
bool displayTouchRead(int& x, int& y);
// Bascule portrait (240x320) / paysage (320x240) : ecran, LVGL et tactile.
void displaySetPortrait(bool portrait);
bool displayIsPortrait();
// Acces direct a l'ecran TFT_eSPI (dessin hors LVGL, ex. polices TFT).
TFT_eSPI& displayTft();
// Gestes communs (gesture.h) sur le tactile LVGL : appui de 5 s -> menu du
// lanceur ; double toucher -> onDoubleTap() (parametres) ; toucher simple ->
// onTap(x, y) (afficher / masquer la barre des menus), si fourni.
void displayEnableGestures(void (*onDoubleTap)(), void (*onTap)(int x, int y) = nullptr);

// calibrage du tactile : 4 croix + verification au centre, correction enregistree pour
// toutes les applis (parametres du lanceur). Bloquant ; renvoie vrai si enregistre.
bool displayCalibrate();
