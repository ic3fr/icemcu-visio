// ============================================================================
//  btaudio.cpp
// ============================================================================
#include "btaudio.h"
#include "btspk.h"
#include "player.h"
#include <BluetoothA2DPSource.h>

static BluetoothA2DPSource a2dp;
static String target;
static volatile bool started = false, muted = false;

// enceinte trouvee pendant la recherche : la bonne (ou la premiere si aucun nom memorise)
static bool onFound(const char* name, esp_bd_addr_t, int rssi){
  if (!name || !name[0]) return false;
  Serial.printf("[bt] trouve : %s (%d dBm)\n", name, rssi);
  if (!target.length()){ target = name; btSpeakerSave(target); return true; }
  return target.equalsIgnoreCase(name);
}

// l'enceinte demande des trames stereo a 44 100 /s : le lecteur VSISA les fournit
static int32_t onData(Frame* f, int32_t n){
  playerFrames(f, n);
  if (muted) for (int32_t i = 0; i < n; i++) f[i].channel1 = f[i].channel2 = 0;
  return n;
}

static void onState(esp_a2d_connection_state_t st, void*){
  static const char* N[] = { "deconnecte", "connexion...", "CONNECTE", "deconnexion..." };
  Serial.printf("[bt] %s %s, %u Ko libres\n", target.c_str(), st <= 3 ? N[st] : "?", ESP.getFreeHeap() / 1024);
}

void btAudioStart(){
  if (started) return;
  target = btSpeakerLoad();
  a2dp.set_ssid_callback(onFound);
  a2dp.set_auto_reconnect(true);
  a2dp.set_on_connection_state_changed(onState);
  a2dp.start(onData);
  started = true;
  Serial.printf("[bt] recherche de l'enceinte '%s', %u Ko libres\n", target.length() ? target.c_str() : "(premiere trouvee)", ESP.getFreeHeap() / 1024);
}
void btAudioMute(bool m){ muted = m; }
bool btAudioStarted(){ return started; }
bool btAudioConnected(){ return started && a2dp.is_connected(); }
String btAudioName(){ return target; }
