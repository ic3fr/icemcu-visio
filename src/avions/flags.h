// ============================================================================
//  flags.h  —  Pays d'immatriculation d'un avion (d'apres son adresse OACI
//  24 bits) et petit drapeau 12 x 8 px. Donnees : flagdata.c (make_flags.py).
// ============================================================================
#pragma once
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// types de dessin
enum { FL_V3 = 0, FL_H3, FL_H2, FL_V2, FL_NORD, FL_DOT, FL_UK, FL_US, FL_CH, FL_CA,
       FL_ES, FL_PT, FL_GR, FL_CZ, FL_IL, FL_BR, FL_AU, FL_AE, FL_PLAIN, FL_NONE = 255 };

typedef struct {
  uint32_t start, end;       // plage d'adresses OACI
  const char* name;          // pays (francais, sans accents)
  uint8_t type;              // FL_*
  uint32_t c1, c2, c3;       // couleurs 0xRRGGBB
} FlagRange;

extern const FlagRange FLAG_RANGES[];
extern const int FLAG_RANGE_N;

#ifdef __cplusplus
}

#include <TFT_eSPI.h>
static const int FLAG_W = 12, FLAG_H = 8;
// pays d'apres l'identifiant hexadecimal ("3c6589") ; nullptr si inconnu
const FlagRange* flagOf(const char* hex);
// dessine le drapeau (bord sombre compris) en (x, y) ; rien si pas de dessin
void flagDraw(TFT_eSPI& g, int x, int y, const FlagRange* f);
#endif
