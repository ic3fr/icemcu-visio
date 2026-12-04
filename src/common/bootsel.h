// ============================================================================
//  bootsel.h  —  Bascule entre le lanceur (partition "factory") et
//                l'application installee (partition "ota_0")
//
//  Principe : au demarrage, une application appelle bootReturnToLauncherNext()
//  pour que le PROCHAIN redemarrage passe par le lanceur. Le lanceur affiche un
//  compte a rebours puis relance l'application (bootLaunchApp). Ainsi, meme si
//  une application plante, on revient toujours au lanceur.
// ============================================================================
#pragma once
#include <Arduino.h>

bool bootIsLauncher();                  // tourne-t-on depuis "factory" ?
bool bootHasLauncher();                 // une partition "factory" existe-t-elle ?
void bootReturnToLauncherNext();        // prochain demarrage -> lanceur
void bootOpenLauncherMenu();            // redemarre dans le menu du lanceur (sans compte a rebours)
bool bootConsumeMenuRequest();          // lanceur : un menu a-t-il ete demande ?

bool bootAppAvailable();                // une application valide est-elle dans ota_0 ?
void bootLaunchApp();                   // demarre l'application (redemarrage)
String bootInstalledName();             // nom du firmware installe (memorise par le lanceur)
void bootSetInstalledName(const char* name);
// Une application se declare : si le nom memorise ne la designe pas (ex. flash
// par USB), il devient "<base> (USB)". Un nom de fichier SD contenant <base> est garde.
void bootClaimName(const char* base);

// Onglet a ouvrir au prochain lancement de l'application (ex. icone "avion" du
// lanceur -> RADIO sur l'onglet des avions). -1 = aucun ; lu une seule fois.
void bootSetStartTab(int tab);
int  bootTakeStartTab();
