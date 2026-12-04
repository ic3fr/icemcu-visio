// ============================================================================
//  player.h  —  Lecteur MP3 de SPECTRE
//
//  Lit les fichiers .mp3 du dossier /spectre de la carte SD, l'un apres
//  l'autre, en boucle (ordre alphabetique). Le son decode (Helix) part :
//    - vers l'enceinte Bluetooth (playerFrames, appele par l'A2DP, 44 100 /s) ;
//    - sinon vers le haut-parleur de la carte (DAC interne, GPIO26).
//  Les echantillons joues sont gardes (mono) pour l'analyse du spectre.
// ============================================================================
#pragma once
#include <Arduino.h>

struct Frame;

bool playerBegin(bool bluetooth);        // carte SD, liste des morceaux, decodeur (avant les images : memoire)
void playerStart();                      // demarre la lecture (tache)
int  playerTracks();                     // nombre de morceaux trouves
String playerTrackName();                // morceau en cours (sans ".mp3")
int  playerTrackIndex();
void playerNext(int dir);                // morceau suivant (+1) / precedent (-1)
void playerPause(bool p);
bool playerPaused();
void playerSetSpeaker(bool on);          // haut-parleur de la carte (sans Bluetooth)
uint32_t playerRate();                   // frequence d'echantillonnage du morceau (Hz)
// copie les n derniers echantillons joues (mono, n <= 1024)
void playerLatest(int16_t* out, int n);
uint32_t playerCount();                  // echantillons joues depuis le debut (controle)
// Bluetooth : remplit n trames stereo a 44 100 /s (silence si rien a jouer)
void playerFrames(Frame* f, int n);
