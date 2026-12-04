// ============================================================================
//  mic.cpp
// ============================================================================
#include "mic.h"
#include <driver/i2s.h>
#include <driver/adc.h>

static const uint32_t SR = 16000;
static const int RING = 2048;
static int16_t ring[RING];
static volatile uint32_t wr = 0;
static volatile int gain = 1;
static volatile float levelDb = -120;
static volatile uint32_t flatCount = 0;           // blocs sans aucune variation
static bool analogMode = false;

uint32_t micRate(){ return SR; }
uint32_t micCount(){ return wr; }
void micSetGain(int g){ gain = g; }
float micLevelDb(){ return levelDb; }
bool micSilent(){ return flatCount > 30; }        // ~1 s sans signal

void micLatest(int16_t* out, int n){
  uint32_t w = wr;
  for (int i = 0; i < n; i++) out[i] = ring[(w - n + i) & (RING - 1)];
}

static inline int16_t clip(int32_t v){ return v > 32767 ? 32767 : v < -32768 ? -32768 : v; }

static void micTask(void*){
  static int32_t raw[256];
  float dc = 0;                                   // composante continue (le micro analogique est centre a ~1,6 V)
  for (;;){
    size_t got = 0;
    if (i2s_read(I2S_NUM_0, raw, sizeof(raw), &got, portMAX_DELAY) != ESP_OK || !got) continue;
    int n = got / (analogMode ? 2 : 4);
    int32_t mn = INT32_MAX, mx = INT32_MIN;
    double sq = 0;
    for (int i = 0; i < n; i++){
      float v;
      if (analogMode){
        uint16_t s = ((uint16_t*)raw)[i] & 0x0FFF;            // ADC 12 bits
        v = (float)s * 16.0f;                                  // -> 16 bits
      } else {
        v = (float)(raw[i] >> 14);                             // 24 bits utiles (bits 31..8) -> ~16 bits
      }
      dc += (v - dc) * 0.002f;                                 // filtre passe-haut tres bas (~5 Hz)
      int32_t s = (int32_t)((v - dc) * gain);
      int16_t c = clip(s);
      ring[wr & (RING - 1)] = c; wr = wr + 1;
      sq += (double)c * c;
      int32_t iv = (int32_t)v;
      if (iv < mn) mn = iv;
      if (iv > mx) mx = iv;
    }
    float rms = sqrt(sq / max(n, 1));
    levelDb = levelDb * 0.8f + 0.2f * (20 * log10f(rms / 32768.0f + 1e-7f));
    flatCount = (mx - mn) < 2 ? flatCount + 1 : 0;
  }
}

bool micBegin(bool analog){
  analogMode = analog;
  i2s_config_t cfg = {};
  cfg.sample_rate = SR;
  cfg.dma_buf_count = 6;
  cfg.dma_buf_len = 256;
  cfg.intr_alloc_flags = ESP_INTR_FLAG_LEVEL1;
  esp_err_t e;
  if (analog){
    // ADC interne lu par l'I2S (cadence materielle reguliere)
    cfg.mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_RX | I2S_MODE_ADC_BUILT_IN);
    cfg.bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT;
    cfg.channel_format = I2S_CHANNEL_FMT_ONLY_LEFT;
    cfg.communication_format = I2S_COMM_FORMAT_STAND_I2S;
    e = i2s_driver_install(I2S_NUM_0, &cfg, 0, nullptr);
    if (e == ESP_OK){
      adc1_config_width(ADC_WIDTH_BIT_12);
      adc1_config_channel_atten(ADC1_CHANNEL_7, ADC_ATTEN_DB_11);   // GPIO35, 0..3,3 V
      e = i2s_set_adc_mode(ADC_UNIT_1, ADC1_CHANNEL_7);
      if (e == ESP_OK) e = i2s_adc_enable(I2S_NUM_0);
    }
  } else {
    // INMP441 : I2S standard, 24 bits dans des mots de 32, canal gauche (L/R a GND)
    cfg.mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_RX);
    cfg.bits_per_sample = I2S_BITS_PER_SAMPLE_32BIT;
    cfg.channel_format = I2S_CHANNEL_FMT_ONLY_LEFT;
    cfg.communication_format = I2S_COMM_FORMAT_STAND_I2S;
    cfg.use_apll = false;
    e = i2s_driver_install(I2S_NUM_0, &cfg, 0, nullptr);
    if (e == ESP_OK){
      i2s_pin_config_t pins = {};
      pins.mck_io_num = I2S_PIN_NO_CHANGE;
      pins.bck_io_num = MIC_PIN_SCK;
      pins.ws_io_num = MIC_PIN_WS;
      pins.data_out_num = I2S_PIN_NO_CHANGE;
      pins.data_in_num = MIC_PIN_SD;
      e = i2s_set_pin(I2S_NUM_0, &pins);
    }
  }
  Serial.printf("[anspectre] micro %s : %s\n", analog ? "analogique (GPIO35)" : "INMP441 (GPIO22/21/34)",
                e == ESP_OK ? "OK" : esp_err_to_name(e));
  if (e != ESP_OK) return false;
  xTaskCreatePinnedToCore(micTask, "micro", 4096, nullptr, 3, nullptr, 0);
  return true;
}
