// ============================================================================
//  usblink.h  —  Installation depuis l'ordinateur par le cable USB
//
//  La page ICE-MCU-Visio (docs/index.html, Chrome, Web Serial) parle
//  au lanceur par le port serie (921 600 bauds). Commandes, une par ligne :
//    ICE HELLO                 -> ICE OK <version> <Mo libres>
//    ICE LS                    -> F <chemin> <taille> ... puis END
//    ICE LS /vsisa             -> meme chose pour tout le dossier /vsisa (sous-dossiers compris)
//    ICE PUT <chemin> <taille> -> READY, puis l'ordinateur envoie le fichier
//                                 par blocs de 4 096 octets ; chaque bloc est
//                                 confirme par "ACK <recus>" ; fin : DONE
//    ICE DEL <chemin>          -> OK
//    ICE CFG <cle> <valeur>    -> OK   (cle : city, lat, lon, tz, iana, bt, aiskey)
//    ICE RUN <icone>           -> OK   (lance l'appli, ex. spectre)
//    ICE BYE                   -> OK   (fin de session, l'ecran se met a jour)
//  Erreur : "ERR <message>". Chemins acceptes : /firmware/<nom>.bin,
//  /spectre/<nom>.mp3, /splash.raw, /vsisa/... (fichiers de VSISA, 3 niveaux).
// ============================================================================
#pragma once
#include <Arduino.h>

static const uint32_t USB_BAUD = 921600;

// attend "ICE HELLO" pendant ms millisecondes (au demarrage) ; true si l'ordinateur est la
bool usbWaitHello(uint32_t ms);
// traite les commandes recues (a appeler dans loop) ; true si une session est en cours
bool usbLoop();
// session ICE INSTALLER en cours (le WiFi du lanceur est alors coupe)
bool usbSessionActive();
