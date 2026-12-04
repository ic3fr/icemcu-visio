// ============================================================================
//  gesture.h  —  Gestes communs a tous les firmwares
//
//   - un toucher             -> menu de l'appli (navigation, panneau d'infos...)
//   - deux touchers rapides  -> reglages (fermes par OK)
//   - appui long de 5 s      -> redemarre dans le menu du lanceur
//
//  Applis LVGL : displayEnableGestures() (display.h) branche tout ceci sur le
//  tactile LVGL. Applis en dessin direct : appeler Gesture::feed() a chaque
//  lecture du tactile (meme quand l'ecran n'est pas touche).
// ============================================================================
#pragma once
#include <Arduino.h>

enum GestEvt : uint8_t { GE_NONE = 0, GE_TAP, GE_DOUBLE, GE_LONG };

static const uint32_t GESTURE_LONG_MS = 5000;

struct Gesture {
  // delayTap = true : un toucher simple n'est signale qu'apres le delai du
  // double toucher (350 ms), pour qu'un double toucher ne fasse pas aussi
  // deux actions simples (pages, couleurs...).
  bool delayTap = true;
  int tapX = 0, tapY = 0;           // position du dernier toucher signale

  // a appeler a chaque lecture du tactile ; renvoie l'evenement detecte
  GestEvt feed(bool down, int x, int y);
  bool holding() const { return _down && !_moved; }   // appui en cours, immobile
  uint32_t heldMs() const { return _down ? millis() - _t0 : 0; }

private:
  bool _down = false, _moved = false, _long = false, _pending = false;
  uint32_t _t0 = 0, _tRel = 0;
  int _sx = 0, _sy = 0, _px = 0, _py = 0;
};

// Panneau d'infos affiche ou non (FORMES, INFOSYS) : memorise, commun aux firmwares.
bool panelLoad();
void panelSave(bool visible);
