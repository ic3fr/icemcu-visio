// ============================================================================
//  mirror.h  —  Ecran deporte dans ICE INSTALLER (par le cable USB)
//
//  Copie : la bibliotheque d'ecran (lib/TFT_eSPI, modifiee) appelle des rappels
//  a chaque ecriture ; quand la page le demande, chaque fenetre et ses pixels
//  partent sur le port serie en paquets binaires :
//    A5 5A <type> <longueur 16 bits LE> <donnees>
//      'W' fenetre : x0 y0 x1 y1 (int16 LE)
//      'F' remplissage : couleur RGB565 (u16), nombre (u32)
//      'P' pixels bruts RGB565 (u16 LE)        'R' pixels RLE : [n u8][couleur u16]...
//  Le texte du journal ("[appli] ...") reste lisible entre les paquets.
//
//  Commandes recues (une ligne) :
//    ICE SCREEN 1 / ICE SCREEN 0   copie active / arretee
//    ICE TOUCH x y 1 / ICE TOUCH x y 0   toucher a distance (paysage 320 x 240)
//
//  Toutes les applis tournent a SERIAL_BAUD (921 600 bauds) pour que la page
//  reste connectee quand le lanceur demarre une appli.
// ============================================================================
#pragma once
#include <Arduino.h>

static const uint32_t SERIAL_BAUD = 921600;

void mirrorEnable(bool on);
bool mirrorEnabled();
// lignes recues : lues ici (applis) ou fournies par le lanceur (usblink)
void mirrorPoll();                          // lit le port serie (si pas de lecteur externe)
bool mirrorHandleLine(const String& line);  // true si la ligne etait une commande du miroir
void mirrorSetExternalReader(bool ext);     // lanceur : c'est usblink qui lit le port
// toucher a distance (coordonnees paysage) ; true si un doigt "distant" est pose
bool mirrorTouch(int& x, int& y);
// appele a l'activation pour redessiner tout l'ecran (LVGL : invalider l'ecran)
void mirrorSetRedraw(void (*fn)());
