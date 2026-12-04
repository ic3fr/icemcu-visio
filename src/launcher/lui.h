// ============================================================================
//  lui.h  —  Ecran du lanceur : compte a rebours, menu, installation
// ============================================================================
#pragma once
#include <Arduino.h>

void luiInit();

// compte a rebours avant de lancer l'application
void luiShowCountdown(const String& appName);
void luiCountdown(int seconds);
bool luiCountdownTouched();        // l'ecran a-t-il ete touche ?

// accueil : icones des applications (+ engrenage -> parametres)
void luiShowHome();
void luiRefreshHome();             // versions trouvees sur la SD, application installee
void luiRefreshBar();              // barre du haut : heure, WiFi, Bluetooth
void luiToast(const String& msg, bool error = false);   // message temporaire sur l'accueil

// parametres (WiFi, lieu, versions, liste des firmwares)
void luiShowMenu();
bool luiTakeParamsRequest();       // rouvrir les parametres apres un changement de couleur
void luiRefreshStatus();           // WiFi, adresse, lieu, application installee
void luiRefreshFiles();            // liste des firmwares de la carte SD
void luiMessage(const String& msg, bool error = false);

// installation
void luiShowInstall(const String& name);
void luiInstallProgress(uint32_t done, uint32_t total);
void luiInstallResult(bool ok, const String& msg);
