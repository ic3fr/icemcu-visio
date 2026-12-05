// ============================================================================
//  player.cpp (VSISA)
// ============================================================================
#include "player.h"
#include "board_config.h"
#include <SD.h>
#include <SPI.h>
#include <driver/i2s.h>
#include <SoundData.h>                   // struct Frame (ESP32-A2DP)

static SPIClass sdSPI(VSPI);
static bool btMode = false, i2sOk = false;
static volatile bool speaker = true, loopOn = false, playing = false;
static volatile float noiseLvl = 0.03f, volume = 0.75f;
static String wantPath;                   // son demande (lu par la tache)
static volatile bool wantNew = false, wantStop = false;
static SemaphoreHandle_t lock;
static volatile uint32_t posOut = 0, lenSmp = 0, playId = 0;

// file d'echantillons (Bluetooth) : 12 000 /s, mono
static int16_t* ring = nullptr;
static const int RN = 2048;
static volatile uint32_t wPos = 0, rPos = 0;

// ---- bruit : generateur rapide, loi presque normale (somme de 4 uniformes) ----------------------
static uint32_t rs = 0x9E3779B9;
static inline float urand(){ rs ^= rs << 13; rs ^= rs >> 17; rs ^= rs << 5; return (rs & 0xFFFFFF) / 16777216.0f; }
static inline float gauss(){ return (urand() + urand() + urand() + urand() - 2.0f) * 1.7320508f; }

static inline int16_t mix(int16_t s){
  float v = (s / 32767.0f + noiseLvl * gauss()) * volume;
  if (v > 1) v = 1; else if (v < -1) v = -1;
  return (int16_t)(v * 32767);
}

uint32_t playerPos(){ return posOut; }
uint32_t playerPlayId(){ return playId; }
uint32_t playerLength(){ return lenSmp; }
bool playerPlaying(){ return playing; }
void playerSetNoise(float l){ noiseLvl = l; }
void playerSetVolume(float v){ volume = v; }
void playerSetSpeaker(bool on){ speaker = on; }
void playerSetLoop(bool l){ loopOn = l; }

void playerPlay(const String& path, bool loop){
  xSemaphoreTake(lock, portMAX_DELAY);
  wantPath = path; loopOn = loop; wantNew = true; wantStop = false;
  xSemaphoreGive(lock);
}
void playerStop(){ wantStop = true; wantNew = false; }

// ---- Bluetooth : l'A2DP demande des trames a 44 100 /s ---------------------------------------------
void playerFrames(Frame* f, int n){
  static float frac = 0;
  const float step = VS_RATE / 44100.0f;
  for (int i = 0; i < n; i++){
    uint32_t avail = wPos - rPos;
    if (avail < 2){ f[i].channel1 = f[i].channel2 = 0; continue; }
    int16_t a = ring[rPos & (RN - 1)], b = ring[(rPos + 1) & (RN - 1)];
    int16_t v = (int16_t)(a + (b - a) * frac);                // interpolation lineaire
    f[i].channel1 = f[i].channel2 = v;
    frac += step;
    while (frac >= 1){ frac -= 1; rPos = rPos + 1; posOut = posOut + 1; }
  }
}

// ---- tache de lecture ---------------------------------------------------------------------------
static void out(const int16_t* s, int n){
  if (btMode){
    for (int i = 0; i < n; i++){
      while (wPos - rPos >= (uint32_t)RN - 2){ if (wantNew || wantStop) return; vTaskDelay(2); }
      ring[wPos & (RN - 1)] = mix(s[i]);
      wPos = wPos + 1;
    }
    return;
  }
  static uint16_t buf[256 * 2];
  for (int i = 0; i < n; i += 256){
    int k = min(256, n - i);
    for (int j = 0; j < k; j++){
      uint16_t d = speaker ? (uint16_t)(mix(s[i + j]) + 32768) : 32768;   // DAC 8 bits : octet haut
      buf[2 * j] = d; buf[2 * j + 1] = d;
    }
    size_t wr;
    if (i2sOk) i2s_write(I2S_NUM_0, buf, k * 4, &wr, portMAX_DELAY);
    else vTaskDelay(pdMS_TO_TICKS(k * 1000 / VS_RATE));
    posOut = posOut + k;
  }
}

static void silence(){                    // haut-parleur au repos : milieu du DAC (pas de clic)
  if (btMode || !i2sOk){ vTaskDelay(pdMS_TO_TICKS(20)); return; }
  static uint16_t mid[128 * 2];
  if (mid[0] != 32768) for (int i = 0; i < 256; i++) mid[i] = 32768;
  size_t wr;
  i2s_write(I2S_NUM_0, mid, sizeof(mid), &wr, portMAX_DELAY);
}

static void playTask(void*){
  static int16_t smp[256];
  File f;
  for (;;){
    if (wantStop){ wantStop = false; if (f) f.close(); playing = false; rPos = wPos; silence(); }
    if (wantNew){
      xSemaphoreTake(lock, portMAX_DELAY);
      String p = wantPath; wantNew = false;
      xSemaphoreGive(lock);
      if (f) f.close();
      rPos = wPos;                                            // on oublie la fin du son precedent
      f = SD.open(p);
      if (!f || f.size() <= 44){ Serial.printf("[vsisa] son introuvable : %s\n", p.c_str()); playing = false; if (f) f.close(); continue; }
      lenSmp = (f.size() - 44) / 2;
      f.seek(44);
      posOut = 0; playing = true; playId = playId + 1;
    }
    if (!playing || !f){ silence(); continue; }
    int n = f.read((uint8_t*)smp, sizeof(smp)) / 2;
    if (n <= 0){
      if (loopOn){ f.seek(44); continue; }
      f.close(); playing = false; silence(); continue;
    }
    out(smp, n);
  }
}

bool playerBegin(bool bluetooth){
  btMode = bluetooth;
  lock = xSemaphoreCreateMutex();
  sdSPI.begin(PIN_SD_SCK, PIN_SD_MISO, PIN_SD_MOSI, PIN_SD_CS);
  // fichiers ouverts en meme temps : son, spectres, police (+1)
  bool sd = SD.begin(PIN_SD_CS, sdSPI, 20000000, "/sd", 4) || SD.begin(PIN_SD_CS, sdSPI, 4000000, "/sd", 4);
  Serial.printf("[vsisa] carte SD %s, %u Ko libres\n", sd ? "OK" : "ABSENTE", ESP.getFreeHeap() / 1024);
  if (btMode && !(ring = (int16_t*)malloc(RN * 2))) return false;
  return sd;
}

void playerStart(){
  if (!btMode){
    i2s_config_t cfg = {};
    cfg.mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_TX | I2S_MODE_DAC_BUILT_IN);
    cfg.sample_rate = VS_RATE;
    cfg.bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT;
    cfg.channel_format = I2S_CHANNEL_FMT_RIGHT_LEFT;
    cfg.communication_format = I2S_COMM_FORMAT_STAND_MSB;
    cfg.dma_buf_count = 4;                                    // ~40 ms d'avance : image et son restent ensemble
    cfg.dma_buf_len = 128;
    esp_err_t e = i2s_driver_install(I2S_NUM_0, &cfg, 0, nullptr);
    if (e == ESP_OK) e = i2s_set_dac_mode(I2S_DAC_CHANNEL_LEFT_EN);   // GPIO26 seulement
    i2sOk = e == ESP_OK;
    Serial.printf("[vsisa] haut-parleur GPIO26 : %s\n", i2sOk ? "OK" : esp_err_to_name(e));
  }
  xTaskCreatePinnedToCore(playTask, "vsisa", 4096, nullptr, 3, nullptr, 1);
}
