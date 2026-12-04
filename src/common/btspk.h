// ============================================================================
//  btspk.h  —  Enceinte Bluetooth memorisee (commune a tous les firmwares)
//
//  Reglee par le firmware WIFI BT (et la page web du lanceur), gardee en NVS
//  (namespace "bt") pour tous les demarrages et tous les firmwares :
//    - "on"   : son envoye en Bluetooth (oui / non) ;
//    - "name" : nom de l'enceinte. Vide : la premiere enceinte trouvee est
//               utilisee et memorisee.
//  Le lanceur ne contient pas le Bluetooth (memoire pleine, et la liaison serait
//  coupee a chaque changement d'appli) : les applis qui produisent du son
//  (SPECTRE...) se connectent elles-memes a l'enceinte.
// ============================================================================
#pragma once
#include <Arduino.h>
#include <Preferences.h>

static inline String btSpeakerLoad(){
  Preferences p; p.begin("bt", false);      // ecriture : cree l'espace s'il n'existe pas encore
  String n = p.getString("name", "");
  p.end();
  return n;
}
static inline void btSpeakerSave(const String& name){
  Preferences p; p.begin("bt", false);
  p.putString("name", name);
  p.end();
}
static inline bool btEnabledLoad(){
  Preferences p; p.begin("bt", false);
  bool on = p.getBool("on", false);
  p.end();
  return on;
}
static inline void btEnabledSave(bool on){
  Preferences p; p.begin("bt", false);
  p.putBool("on", on);
  p.end();
}
