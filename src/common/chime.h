// ============================================================================
//  chime.h  —  Petit carillon de demarrage sur le haut-parleur (GPIO26)
//
//  Trois notes douces (do - mi - sol aigus, ~0,35 s), volume faible, jouees
//  par le convertisseur interne (8 bits) au demarrage de chaque appli.
//  Reglage : NVS "ui", cle "chime" (vrai par defaut).
// ============================================================================
#pragma once
#include <Arduino.h>

void chimePlay();                 // bloque ~0,35 s (rien si le carillon est coupe)
