// ============================================================================
//  btaudio.h  —  Son de SPECTRE envoye en Bluetooth (A2DP) vers l'enceinte
//  memorisee par le lanceur (btspk.h) ; nom vide : la premiere enceinte trouvee
//  est utilisee et memorisee. Le son est converti de 16 000 a 44 100 /s.
// ============================================================================
#pragma once
#include <Arduino.h>

void btAudioStart();                 // demarre le Bluetooth (une seule fois)
void btAudioMute(bool mute);         // coupe le son envoye (la liaison reste)
bool btAudioStarted();
bool btAudioConnected();
String btAudioName();                // enceinte visee ou connectee
