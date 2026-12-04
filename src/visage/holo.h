// ============================================================================
//  holo.h  —  Visage "hologramme" : peau de points fins eclaires, noeuds
//  lumineux relies a leurs voisins, uniquement la face tournee vers l'ecran,
//  contours des yeux et de la bouche en option. La lumiere s'additionne dans
//  une image de 240 x 240 (lueur), puis passe en couleurs : arc-en-ciel teinte
//  par l'humeur (RGB) ou degrade du theme.
//  Donnees : holodata.c (scripts/make_holo.py, scan Lee Perry-Smith CC-BY 3.0).
// ============================================================================
#pragma once
#include <Arduino.h>
#include "mood.h"

class TFT_eSPI;

struct HoloAnim {
  float yaw, pitch;        // rotation de la tete
  float mouth;             // ouverture de la bouche 0..1.2
  float smile;             // -1 (moue) .. 1 (sourire)
  float talk;              // intensite de la parole 0..1 (lueur, ondulation)
  float eyeOpen;           // 0 (ferme) .. 1.3 (grand ouvert) : clignement, surprise
  float t;                 // temps (s)
  bool rgb;                // couleurs RGB (sinon degrade du theme)
  bool contours;           // contours des yeux et de la bouche
  Mood mood;               // teinte de l'humeur (mode RGB)
};

extern "C" const int HOLO_LEVELS;      // nombre de densites (holodata.c)
bool holoBegin(uint8_t theme);           // reserve l'image (2 x 57,6 Ko) et prepare les couleurs
void holoSetTheme(uint8_t theme);
void holoSetLevel(int level);            // densite de la peau : 0 (legere) .. HOLO_LEVELS-1 (dense)
int  holoPoints();                       // nombre de points de peau actuels
void holoRender(TFT_eSPI& tft, int x0, const HoloAnim& a);   // dessine dans le carre 240 x 240 en x0
