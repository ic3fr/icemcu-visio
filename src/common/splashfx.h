// ============================================================================
//  splashfx.h  —  Image de demarrage (320x240, paysage) et explosion de
//                 l'image en blocs de pixels. Commun au lanceur et aux apps.
//
//  L'image est fournie par une fonction de lecture : le lanceur la lit sur la
//  carte SD, une application peut la lire dans sa propre flash.
// ============================================================================
#pragma once
#include <Arduino.h>

// Remplit nrows lignes de 320 pixels RGB565 a partir de la ligne y.
// Appelee dans l'ordre (y = 0, 8, 16...). Renvoie false en cas d'erreur.
typedef bool (*SplashRowsFn)(int y, uint16_t* rows, int nrows);

enum SplashResult { SPLASH_TAP, SPLASH_LONG };

bool splashShow(SplashRowsFn read);         // affiche l'image plein ecran
bool splashPrepare(SplashRowsFn read);      // decoupe en blocs (couleur moyenne 8x8)
// Attend un appui : court -> SPLASH_TAP (coordonnees renvoyees), long -> SPLASH_LONG.
SplashResult splashWaitTouch(int& x, int& y);
void splashExplode(int x, int y);           // explosion depuis (x, y) ; finit sur ecran noir
void splashRelease();                       // libere la memoire de l'effet
