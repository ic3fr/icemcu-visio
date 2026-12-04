// ============================================================================
//  bell.cpp  —  ding de cabine par I2S vers le DAC interne (GPIO26 seulement)
//
//  Le pilote I2S n'est installe que pendant le son puis retire : pas de
//  souffle dans le haut-parleur le reste du temps, peu de memoire prise.
// ============================================================================
#include "bell.h"
#include <driver/i2s.h>

static const int SR = 32000;             // 32 000 /s : moins de « marches » audibles en sortie 8 bits
static volatile int sPending = 0;
static char sMorse[48];                  // texte en morse a jouer apres les dings
static volatile bool sMorseAsk = false;
static TaskHandle_t sTask = nullptr;
static const int DING_N = SR * 8 / 10;   // 0,8 s

// son propre : partiels harmoniques doux seulement (plus d'aigus qui grincent), extinction qui
// s'arrete avant de tomber dans le bruit du convertisseur 8 bits, petit bruit de lissage (dither)
static float sinTab[1024];
static float sEnv1, sEnv2, sEnv3, sPh;
static uint32_t sRng = 22222;
static void dingReset(){ sEnv1 = 1; sEnv2 = 0.30f; sEnv3 = 0.08f; sPh = 0; }
static inline float tsin(float ph){                       // ph en tours
  float x = (ph - floorf(ph)) * 1024; int i = (int)x; float f = x - i;
  return sinTab[i & 1023] + (sinTab[(i + 1) & 1023] - sinTab[i & 1023]) * f;
}
static int16_t dingNext(int i){
  const float f = 1046.5f / SR;                           // do6 : « bing » clair mais pas percant
  sPh += f; if (sPh >= 1) sPh -= 1;
  float att = i < SR / 200 ? (float)i / (SR / 200) : 1.0f;            // attaque 5 ms (pas de clic)
  float rel = i > DING_N - SR / 10 ? (float)(DING_N - i) / (SR / 10) : 1.0f;   // fin douce sur 100 ms
  float v = sEnv1 * tsin(sPh) + sEnv2 * tsin(2 * sPh) + sEnv3 * tsin(3 * sPh);
  sEnv1 *= 0.99990f; sEnv2 *= 0.99982f; sEnv3 *= 0.99970f;            // le grave dure, les harmoniques partent vite
  sRng = sRng * 1664525u + 1013904223u;
  float dither = (((int32_t)(sRng >> 16) & 255) - 127.5f) * 1.0f;    // +/- 1/2 pas du DAC 8 bits
  return (int16_t)constrain(v * att * rel * 0.62f * 32767 / 1.38f + dither, -32767.0f, 32767.0f);
}

// ---- morse : bip doux 700 Hz, ~18 mots/min (point 66 ms) --------------------------------------
static const char* morseOf(char c){
  switch (c){
    case 'A': return ".-";   case 'B': return "-..."; case 'C': return "-.-."; case 'D': return "-..";
    case 'E': return ".";    case 'F': return "..-."; case 'G': return "--.";  case 'H': return "....";
    case 'I': return "..";   case 'J': return ".---"; case 'K': return "-.-";  case 'L': return ".-..";
    case 'M': return "--";   case 'N': return "-.";   case 'O': return "---";  case 'P': return ".--.";
    case 'Q': return "--.-"; case 'R': return ".-.";  case 'S': return "...";  case 'T': return "-";
    case 'U': return "..-";  case 'V': return "...-"; case 'W': return ".--";  case 'X': return "-..-";
    case 'Y': return "-.--"; case 'Z': return "--..";
    case '0': return "-----"; case '1': return ".----"; case '2': return "..---"; case '3': return "...--";
    case '4': return "....-"; case '5': return "....."; case '6': return "-...."; case '7': return "--...";
    case '8': return "---.."; case '9': return "----.";
    default: return nullptr;
  }
}
static uint16_t sOut[256 * 2];
static int sOutN = 0;
static void outPush(int16_t v){
  uint16_t d = (uint16_t)(v + 32768);
  sOut[2 * sOutN] = d; sOut[2 * sOutN + 1] = d;
  if (++sOutN == 256){ size_t wr; i2s_write(I2S_NUM_0, sOut, sizeof(sOut), &wr, portMAX_DELAY); sOutN = 0; }
}
static void tone(int ms, bool on){
  const int n = SR * ms / 1000, ramp = SR / 200;          // fronts de 5 ms (pas de clic)
  const float inc = 700.0f / SR;
  static float ph = 0;
  for (int i = 0; i < n; i++){
    float v = 0;
    if (on){
      float env = i < ramp ? (float)i / ramp : i > n - ramp ? (float)(n - i) / ramp : 1.0f;
      ph += inc; if (ph >= 1) ph -= 1;
      v = tsin(ph) * env * 0.50f * 32767;
    }
    outPush((int16_t)v);
  }
}
static void playMorse(const char* txt){
  const int DIT = 66;
  for (const char* c = txt; *c; c++){
    if (*c == ' '){ tone(DIT * 4, false); continue; }    // espace entre mots (7 points en tout)
    const char* m = morseOf(toupper(*c));
    if (!m) continue;
    for (const char* k = m; *k; k++){
      tone(*k == '-' ? DIT * 3 : DIT, true);
      tone(DIT, false);
    }
    tone(DIT * 2, false);                                 // fin de lettre (3 points en tout)
  }
  while (sOutN) outPush(0);                               // vide le dernier bloc
}

static void bellTask(void*){
  static uint16_t buf[256 * 2];
  for (;;){
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    if (sinTab[256] == 0) for (int i = 0; i < 1024; i++) sinTab[i] = sinf(2 * PI * i / 1024);
    i2s_config_t cfg = {};
    cfg.mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_TX | I2S_MODE_DAC_BUILT_IN);
    cfg.sample_rate = SR;
    cfg.bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT;
    cfg.channel_format = I2S_CHANNEL_FMT_RIGHT_LEFT;
    cfg.communication_format = I2S_COMM_FORMAT_STAND_MSB;
    cfg.dma_buf_count = 6;
    cfg.dma_buf_len = 256;
    if (i2s_driver_install(I2S_NUM_0, &cfg, 0, nullptr) != ESP_OK){ sPending = 0; continue; }
    i2s_set_dac_mode(I2S_DAC_CHANNEL_LEFT_EN);            // GPIO26 (GPIO25 = retroeclairage)
    while (sPending > 0){
      sPending--;
      dingReset();
      int total = DING_N + (sPending > 0 ? SR / 20 : SR / 10);   // petit silence entre deux dings
      for (int pos = 0; pos < total; pos += 256){
        for (int i = 0; i < 256; i++){
          int k = pos + i;
          int16_t s = k < DING_N ? dingNext(k) : 0;
          uint16_t d = (uint16_t)(s + 32768);
          buf[2 * i] = d; buf[2 * i + 1] = d;
        }
        size_t wr; i2s_write(I2S_NUM_0, buf, sizeof(buf), &wr, portMAX_DELAY);
      }
    }
    if (sMorseAsk){ sMorseAsk = false; playMorse(sMorse); }
    i2s_zero_dma_buffer(I2S_NUM_0);
    vTaskDelay(pdMS_TO_TICKS(60));
    i2s_driver_uninstall(I2S_NUM_0);
  }
}

void bellMorse(const char* text){
  strlcpy(sMorse, text, sizeof(sMorse));
  sMorseAsk = true;
  if (!sTask) xTaskCreatePinnedToCore(bellTask, "bell", 3072, nullptr, 2, &sTask, 1);
  xTaskNotifyGive(sTask);
}

void bellRing(int times){
  if (times <= 0) return;
  if (!sTask) xTaskCreatePinnedToCore(bellTask, "bell", 3072, nullptr, 2, &sTask, 1);
  sPending = min(sPending + times, 10);
  xTaskNotifyGive(sTask);
}
