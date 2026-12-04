// ============================================================================
//  bell.h  —  Carillon facon « attachez vos ceintures » (haut-parleur GPIO26)
//
//  Un « ding » doux de cabine d'avion (cloche aigue, longue extinction), et du morse.
//  Joue dans une tache a part : l'ecran et le reseau continuent pendant le son.
// ============================================================================
#pragma once
#include <Arduino.h>

void bellRing(int times);         // ajoute 'times' dings a la file (joues a la suite)
void bellMorse(const char* text);  // joue un texte en morse (bip 700 Hz), ex. "CQ CQ CQ"
