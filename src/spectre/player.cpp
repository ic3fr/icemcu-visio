// ============================================================================
//  player.cpp (SPECTRE)  —  "Petite marche du pixel" : air original 8 bits,
//  8 mesures en boucle, 16 000 echantillons par seconde.
//
//  4 voies facon console des annees 80 : melodie (carre 25 %), arpeges (carre
//  12,5 %), basse (triangle), batterie (bruit). Une tache sur le coeur 0
//  calcule le son et l'envoie au haut-parleur (DAC interne, GPIO26, via I2S) ;
//  avec le Bluetooth, l'enceinte le lit (playerFrames, converti a 44 100 /s).
//  Meme interface que le lecteur MP3 de SPECTRE PLUS (player.h).
// ============================================================================
#include "player.h"
#include <driver/i2s.h>
#include <SoundData.h>                   // struct Frame (ESP32-A2DP)

static const int SR = 16000;

// ---- partition : 8 mesures de 16 doubles-croches (150 bpm) ----------------------------
// melodie : numeros de note MIDI (0 = la note precedente continue en s'eteignant)
static const uint8_t LEAD[128] = {
  72,0,76,0, 79,0,76,72, 74,0,76,0, 72,0,0,0,      // C
  69,0,72,0, 76,0,74,72, 71,0,72,0, 69,0,0,0,      // Am
  65,0,69,0, 72,0,77,76, 74,0,72,0, 69,0,72,0,     // F
  71,0,74,0, 79,0,77,74, 76,0,74,0, 71,0,67,0,     // G
  72,0,76,0, 79,0,84,79, 81,0,79,0, 76,0,0,0,      // C
  69,0,72,0, 76,0,81,79, 77,0,76,0, 72,0,0,0,      // Am
  65,0,69,0, 72,0,77,76, 74,0,77,0, 81,0,79,0,     // F
  71,74,77,79, 77,74,71,74, 72,0,0,0, 0,0,0,0,     // G -> C
};
static const uint8_t CHORD[8][3] = { {60,64,67}, {57,60,64}, {53,57,60}, {55,59,62},
                                     {60,64,67}, {57,60,64}, {53,57,60}, {55,59,62} };
static const uint8_t BASS[8] = { 36, 33, 29, 31, 36, 33, 29, 31 };
static const int STEP = SR * 60 / 150 / 4;          // une double-croche : 1600 echantillons

// tables precalculees : le calcul doit tenir le rythme sans monopoliser le processeur
static float noteInc[128];                         // pas de phase par echantillon, par note MIDI
static float sineTab[256];
static inline float fastSin(float ph){ return sineTab[(int)(ph * 256) & 255]; }   // ph en tours

// ---- etat des voies --------------------------------------------------------------------------
static uint32_t sPos = 0;
static float leadPh = 0, leadInc = 0, leadA = 0;
static float arpPh = 0, bassPh = 0;
static float kickPh = 0, kickA = 0, kickF = 0, snareA = 0, hatA = 0;
static uint32_t rng = 1;
static volatile bool speaker = true, paused = false;
static bool btMode = false, i2sOk = false;

static inline float noise(){ rng = rng * 1664525u + 1013904223u; return ((int32_t)rng >> 8) / 8388608.0f; }

static int16_t nextSample(){
  uint32_t step = sPos / STEP, inStep = sPos % STEP;
  int bar = (step / 16) % 8, s16 = step % 16, idx = step % 128;
  if (inStep == 0){                                   // debut de double-croche : evenements
    if (LEAD[idx]){ leadInc = noteInc[LEAD[idx]]; leadA = 1.0f; }
    if (s16 == 0 || s16 == 8 || s16 == 10){ kickA = 1.0f; kickF = 160; kickPh = 0; }
    if (s16 == 4 || s16 == 12) snareA = 1.0f;
    if ((s16 & 1) == 0) hatA = 0.6f;
  }
  leadPh += leadInc; if (leadPh >= 1) leadPh -= 1;    // melodie : carre 50 %, filtre (moins aigre)
  static float leadLp = 0;
  leadLp += ((leadPh < 0.5f ? 1.0f : -1.0f) - leadLp) * 0.35f;
  float lead = leadLp * leadA;
  leadA *= 0.99985f;
  int an = CHORD[bar][(sPos / (STEP / 2)) % 3] + 12;  // arpeges : triangle doux (au lieu d'un carre 12,5 %)
  arpPh += noteInc[an]; if (arpPh >= 1) arpPh -= 1;
  float arp = 4.0f * fabsf(arpPh - 0.5f) - 1.0f;
  int bn = BASS[bar] + (((step / 2) & 1) ? 12 : 0);   // basse : triangle
  bassPh += noteInc[bn]; if (bassPh >= 1) bassPh -= 1;
  float bass = 4.0f * fabsf(bassPh - 0.5f) - 1.0f;
  kickPh += kickF / SR; if (kickPh >= 1) kickPh -= 1;  // batterie
  kickF = kickF * 0.9996f + 0.02f;
  float kick = fastSin(kickPh) * kickA; kickA *= 0.9992f;
  float sn = noise() * snareA; snareA *= 0.9990f;
  static float last = 0; float nz = noise(); float hat = (nz - last) * hatA; last = nz; hatA *= 0.996f;
  float m = 0.30f * lead + 0.14f * arp + 0.32f * bass + 0.38f * kick + 0.12f * sn + 0.06f * hat;
  sPos++;
  if (sPos >= (uint32_t)STEP * 128) sPos = 0;          // le morceau boucle
  // filtre passe-bas doux (~3 kHz) : enleve le grain des aigus a 16 000 /s et 8 bits
  static float out = 0;
  out += (m - out) * 0.7f;
  out = constrain(out, -1.0f, 1.0f);
  return (int16_t)(out * 30000);
}

// ---- echantillons produits (analyse et Bluetooth) ------------------------------------------
static const int RING = 2048;                         // puissance de 2
static int16_t sRing[RING];
static volatile uint32_t sWr = 0;

void playerLatest(int16_t* out, int n){
  uint32_t w = sWr;
  for (int i = 0; i < n; i++) out[i] = sRing[(w - n + i) & (RING - 1)];
}
uint32_t playerCount(){ return sWr; }
uint32_t playerRate(){ return SR; }
int playerTracks(){ return 1; }
int playerTrackIndex(){ return 0; }
String playerTrackName(){ return "Petite marche du pixel"; }
void playerNext(int){}
void playerPause(bool p){ paused = p; }
bool playerPaused(){ return paused; }
void playerSetSpeaker(bool on){ speaker = on; }

// Bluetooth : lecture continue a 44 100 /s par interpolation ; la position de lecture
// suit l'ecriture avec ~50 ms de retard (recalee si elle derive)
void playerFrames(Frame* f, int n){
  static double rpos = -1;
  const double step = SR / 44100.0;
  double w = sWr;
  if (rpos < 0 || w - rpos > 1600 || w - rpos < 200) rpos = w - 800;
  for (int i = 0; i < n; i++){
    int16_t v = 0;
    if (!paused && rpos >= 0){
      uint32_t k = (uint32_t)rpos; float t = rpos - k;
      int16_t a = sRing[k & (RING - 1)], b = sRing[(k + 1) & (RING - 1)];
      v = (int16_t)(a + (b - a) * t);
    }
    f[i].channel1 = v; f[i].channel2 = v;
    rpos += step;
  }
}

// ---- sortie : I2S vers le DAC interne, canal GPIO26 seulement --------------------------------
// (le DAC de GPIO25 n'est pas active : cette broche pilote le retroeclairage)
static void audioTask(void*){
  static uint16_t buf[256 * 2];                       // trames stereo (gauche = GPIO26)
  // cadence fixe : 256 echantillons toutes les 16 ms = 16 000 par seconde
  TickType_t next = xTaskGetTickCount();
  for (;;){
    for (int i = 0; i < 256; i++){
      int16_t s = paused ? 0 : nextSample();
      sRing[sWr & (RING - 1)] = s; sWr = sWr + 1;
      uint16_t d = speaker && !btMode ? (uint16_t)(s + 32768) : 32768;   // DAC 8 bits : toute la plage (octet du haut)
      buf[2 * i] = d; buf[2 * i + 1] = d;
    }
    size_t wr;
    if (i2sOk) i2s_write(I2S_NUM_0, buf, sizeof(buf), &wr, 0);   // sans attendre
    vTaskDelayUntil(&next, pdMS_TO_TICKS(256 * 1000 / SR));      // 16 ms
  }
}

bool playerBegin(bool bluetooth){
  btMode = bluetooth;
  for (int n = 0; n < 128; n++) noteInc[n] = 440.0f * powf(2.0f, (n - 69) / 12.0f) / SR;
  for (int i = 0; i < 256; i++) sineTab[i] = sinf(2 * PI * i / 256);
  return true;
}

void playerStart(){
  if (!btMode){
    i2s_config_t cfg = {};
    cfg.mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_TX | I2S_MODE_DAC_BUILT_IN);
    cfg.sample_rate = SR;
    cfg.bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT;
    cfg.channel_format = I2S_CHANNEL_FMT_RIGHT_LEFT;
    cfg.communication_format = I2S_COMM_FORMAT_STAND_MSB;
    cfg.dma_buf_count = 4;
    cfg.dma_buf_len = 256;
    esp_err_t e = i2s_driver_install(I2S_NUM_0, &cfg, 0, nullptr);
    if (e == ESP_OK) e = i2s_set_dac_mode(I2S_DAC_CHANNEL_LEFT_EN);   // GPIO26 seulement
    i2sOk = e == ESP_OK;
    Serial.printf("[spectre] sortie son GPIO26 : %s\n", i2sOk ? "OK" : esp_err_to_name(e));
  }
  xTaskCreatePinnedToCore(audioTask, "audio", 4096, nullptr, 2, nullptr, 0);
}
