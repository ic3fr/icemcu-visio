// ============================================================================
//  rui.h  —  Interface du firmware RADIO (7 onglets : HF, VHF, Avions, Sondes, ISS, Soleil, Etat)
// ============================================================================
#pragma once
#include <Arduino.h>

void ruiBuild();
void ruiUpdateHf();
void ruiUpdateVhf();
void ruiUpdatePlanes();
void ruiUpdateSondes();
void ruiUpdateIss();         // passages, SSTV, repeteur FM
void ruiUpdateSun();         // echelles NOAA et indices solaires
void ruiUpdateSdo();         // image SDO du Soleil
void ruiSdoHide();           // avant de liberer l'image
void ruiTick1s();            // lieu, WiFi, ages des donnees, ligne grise
void ruiShowTab(int t);          // 2 = avions (ouvert par l'icone avion du lanceur)
bool ruiPlanesTabActive();
bool ruiSondesTabActive();
bool ruiIssTabActive();
bool ruiSunTabActive();
int  ruiSdoWanted();          // vue SDO demandee (0..2)
int  ruiRangeKm();           // portee du radar avions (20 / 50 / 100 / 150 km)
int  ruiSondeRangeKm();
bool ruiAlarmPlanes();          // alarme sonore : avion a moins de 20 km
bool ruiAlarmSondes();          // ... ballon-sonde a moins de 20 km
bool ruiAlarmIss();             // ... ISS a portee radio (CQ CQ CQ en morse)      // portee du radar sondes (20 a 400 km)
