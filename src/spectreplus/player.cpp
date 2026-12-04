// ============================================================================
//  player.cpp
// ============================================================================
#include "player.h"
#include "board_config.h"
#include <SD.h>
#include <SPI.h>
#include <driver/i2s.h>
#include <MP3DecoderHelix.h>
#include <SoundData.h>                   // struct Frame (ESP32-A2DP)
#include <vector>

using namespace libhelix;

static const char* DIR_MP3 = "/spectre";
static SPIClass sdSPI(VSPI);
static std::vector<String> tracks;
static volatile int cur = 0, want = -1;            // morceau en cours / demande de changement
static volatile bool paused = false, speaker = true;
static bool btMode = false, i2sOk = false;
static MP3DecoderHelix* mp3 = nullptr;
static volatile uint32_t rate = 44100;

// trames stereo decodees en attente (Bluetooth), gauche | droite << 16
static uint32_t* ring = nullptr;
static int RN = 0;                                  // taille (puissance de 2)
static volatile uint32_t wPos = 0, rPos = 0;

// echantillons joues (mono) pour la FFT
static const int MONO_N = 1024;                    // > 512 (taille de la FFT)
static int16_t mono[MONO_N];
static volatile uint32_t mWr = 0;
static inline void pushMono(int16_t v){ mono[mWr & (MONO_N - 1)] = v; mWr = mWr + 1; }

void playerLatest(int16_t* out, int n){
  uint32_t w = mWr;
  for (int i = 0; i < n; i++) out[i] = mono[(w - n + i) & (MONO_N - 1)];
}
uint32_t playerCount(){ return mWr; }
uint32_t playerRate(){ return rate; }
int playerTracks(){ return tracks.size(); }
int playerTrackIndex(){ return cur; }
String playerTrackName(){
  if (tracks.empty()) return "";
  String n = tracks[cur];
  if (n.length() > 4) n.remove(n.length() - 4);
  return n;
}
void playerNext(int dir){ if (!tracks.empty()) want = (cur + dir + tracks.size()) % tracks.size(); }
void playerPause(bool p){ paused = p; }
bool playerPaused(){ return paused; }
void playerSetSpeaker(bool on){ speaker = on; }

// ---- Bluetooth : l'A2DP demande des trames a 44 100 /s ---------------------------------------------
void playerFrames(Frame* f, int n){
  static float frac = 0;
  float step = rate / 44100.0f;                     // 1 si le morceau est a 44,1 kHz
  for (int i = 0; i < n; i++){
    uint32_t avail = wPos - rPos;
    if (paused || avail < 2){ f[i].channel1 = f[i].channel2 = 0; continue; }   // rien a jouer : silence
    uint32_t v = ring[rPos & (RN - 1)];
    int16_t l = (int16_t)(v & 0xFFFF), r = (int16_t)(v >> 16);
    f[i].channel1 = l; f[i].channel2 = r;
    pushMono((l + r) / 2);
    frac += step;
    while (frac >= 1 && wPos - rPos > 0){ rPos = rPos + 1; frac -= 1; }
  }
}

// ---- decodage : chaque trame MP3 decodee arrive ici (dans la tache du lecteur) -------------------
static void onPcm(MP3FrameInfo& info, short* pcm, size_t len, void*){
  int ch = info.nChans > 0 ? info.nChans : 1;
  int n = len / ch;
  if ((uint32_t)info.samprate != rate && info.samprate > 0){
    rate = info.samprate;
    if (!btMode && i2sOk) i2s_set_sample_rates(I2S_NUM_0, rate);
    Serial.printf("[spectre] morceau a %u Hz, %d voie(s)\n", rate, ch);
  }
  if (btMode){
    for (int i = 0; i < n; i++){
      while (wPos - rPos >= (uint32_t)RN){ if (want >= 0) return; vTaskDelay(2); }   // file pleine : on attend
      uint16_t l = pcm[i * ch], r = pcm[i * ch + (ch - 1)];
      ring[wPos & (RN - 1)] = l | ((uint32_t)r << 16);
      wPos = wPos + 1;
    }
    return;
  }
  // haut-parleur : DAC interne (gauche = GPIO26), l'ecriture bloquante donne le rythme
  static uint16_t buf[256 * 2];
  for (int i = 0; i < n; i += 256){
    int k = min(256, n - i);
    for (int j = 0; j < k; j++){
      int16_t m = (pcm[(i + j) * ch] + pcm[(i + j) * ch + (ch - 1)]) / 2;
      pushMono(m);
      uint16_t d = speaker ? (uint16_t)(m + 32768) : 32768;   // DAC 8 bits : toute la plage
      buf[2 * j] = d; buf[2 * j + 1] = d;
    }
    size_t wr;
    if (i2sOk) i2s_write(I2S_NUM_0, buf, k * 4, &wr, portMAX_DELAY);
    else vTaskDelay(pdMS_TO_TICKS(k * 1000 / rate));
  }
}

static void playTask(void*){
  static uint8_t in[512];
  for (;;){
    if (tracks.empty()){ vTaskDelay(pdMS_TO_TICKS(500)); continue; }
    if (want >= 0){ cur = want; want = -1; }
    String path = String(DIR_MP3) + "/" + tracks[cur];
    File f = SD.open(path);
    if (!f){ Serial.printf("[spectre] lecture impossible : %s\n", path.c_str()); cur = (cur + 1) % tracks.size(); vTaskDelay(200); continue; }
    Serial.printf("[spectre] lecture %d/%d : %s\n", cur + 1, (int)tracks.size(), tracks[cur].c_str());
    rPos = wPos;                                    // on oublie la fin du morceau precedent
    while (want < 0){
      while (paused && want < 0) vTaskDelay(pdMS_TO_TICKS(20));
      int n = f.read(in, sizeof(in));
      if (n <= 0) break;
      mp3->write(in, n);
    }
    f.close();
    if (want < 0) cur = (cur + 1) % tracks.size();
  }
}

bool playerBegin(bool bluetooth){
  btMode = bluetooth;
  sdSPI.begin(PIN_SD_SCK, PIN_SD_MISO, PIN_SD_MOSI, PIN_SD_CS);
  // un seul fichier ouvert a la fois (chaque fichier possible reserve ~4 Ko)
  bool sd = SD.begin(PIN_SD_CS, sdSPI, 20000000, "/sd", 1) || SD.begin(PIN_SD_CS, sdSPI, 4000000, "/sd", 1);
  if (sd){
    if (!SD.exists(DIR_MP3)) SD.mkdir(DIR_MP3);
    File d = SD.open(DIR_MP3);
    for (File e = d.openNextFile(); e; e = d.openNextFile()){
      String n = e.name();
      int s = n.lastIndexOf('/'); if (s >= 0) n = n.substring(s + 1);
      String low = n; low.toLowerCase();
      if (!e.isDirectory() && low.endsWith(".mp3") && !n.startsWith(".")) tracks.push_back(n);
      e.close();
      if (tracks.size() >= 100) break;
    }
    d.close();
    std::sort(tracks.begin(), tracks.end(), [](const String& a, const String& b){ return a.compareTo(b) < 0; });
  }
  Serial.printf("[spectre] carte SD %s, %d morceau(x) dans %s\n", sd ? "OK" : "ABSENTE", (int)tracks.size(), DIR_MP3);
  Serial.printf("[spectre] apres carte SD : %u Ko libres\n", ESP.getFreeHeap() / 1024);
  if (btMode){
    RN = 2048;                                      // 46 ms d'avance a 44,1 kHz
    while (RN >= 1024 && !(ring = (uint32_t*)malloc(RN * 4))) RN /= 2;
    if (!ring) return false;
  }
  mp3 = new MP3DecoderHelix(onPcm);
  if (!mp3 || !mp3->begin()) return false;
  Serial.printf("[spectre] apres decodeur : %u Ko libres\n", ESP.getFreeHeap() / 1024);
  return sd;
}

void playerStart(){
  if (!btMode){
    i2s_config_t cfg = {};
    cfg.mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_TX | I2S_MODE_DAC_BUILT_IN);
    cfg.sample_rate = rate;
    cfg.bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT;
    cfg.channel_format = I2S_CHANNEL_FMT_RIGHT_LEFT;
    cfg.communication_format = I2S_COMM_FORMAT_STAND_MSB;
    cfg.dma_buf_count = 8;
    cfg.dma_buf_len = 256;
    esp_err_t e = i2s_driver_install(I2S_NUM_0, &cfg, 0, nullptr);
    if (e == ESP_OK) e = i2s_set_dac_mode(I2S_DAC_CHANNEL_LEFT_EN);   // GPIO26 seulement
    i2sOk = e == ESP_OK;
    Serial.printf("[spectre] haut-parleur GPIO26 : %s\n", i2sOk ? "OK" : esp_err_to_name(e));
  }
  // coeur 1, priorite au-dessus de l'affichage : le decodage MP3 ne doit pas prendre de retard
  xTaskCreatePinnedToCore(playTask, "mp3", 6144, nullptr, 3, nullptr, 1);
}
