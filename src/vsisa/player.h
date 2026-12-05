// ============================================================================
//  player.h (VSISA)  —  lecture des sons de /vsisa/sig sur la carte SD
//
//  Fichiers WAV a 12 000 echantillons par seconde (16 bits, mono), prepares par
//  src/mcu/build_sd.py du depot VSISA. Le bruit (souffle) est ajoute en direct,
//  comme dans la page web. Le son part :
//    - vers le haut-parleur de la carte (DAC interne, GPIO26, 12 000 /s) ;
//    - ou vers l'enceinte Bluetooth (playerFrames, converti a 44 100 /s).
// ============================================================================
#pragma once
#include <Arduino.h>

struct Frame;

static const uint32_t VS_RATE = 12000;

bool playerBegin(bool bluetooth);        // carte SD (avant les images : memoire)
void playerStart();                      // haut-parleur + tache de lecture
void playerPlay(const String& path, bool loop);   // lance un son (remplace le precedent)
void playerStop();
void playerSetLoop(bool loop);
bool playerPlaying();
// position de lecture : echantillons joues depuis le debut (sans retour a zero en boucle)
uint32_t playerPos();
uint32_t playerPlayId();                 // change a chaque son ouvert (playerPos repart de 0)
uint32_t playerLength();                 // echantillons du son en cours
void playerSetNoise(float level);        // ecart-type du bruit ajoute (0 .. 0,2)
void playerSetVolume(float v);           // 0 .. 1
void playerSetSpeaker(bool on);
// Bluetooth : remplit n trames stereo a 44 100 /s (silence si rien a jouer)
void playerFrames(Frame* f, int n);
