// ============================================================================
//  mirror.cpp
// ============================================================================
#include "mirror.h"
#include <TFT_eSPI.h>

static bool sOn = false, sExt = false;
static void (*sRedraw)() = nullptr;
static volatile bool sTouchDown = false;
static volatile int sTx = 0, sTy = 0;
static volatile uint32_t sTouchT = 0;
static String sLine;

// ---- paquets ----------------------------------------------------------------------------------
// tampons pris seulement pendant la copie (8 Ko) : rien n'est garde quand elle est arretee
static const int CHUNK = 1024;                 // pixels par paquet
static uint8_t *pkt = nullptr, *rle = nullptr, *raw = nullptr;

static void send(uint8_t type, const uint8_t* d, uint16_t n){
  pkt[0] = 0xA5; pkt[1] = 0x5A; pkt[2] = type; pkt[3] = n & 255; pkt[4] = n >> 8;
  memcpy(pkt + 5, d, n);
  Serial.write(pkt, 5 + n);                 // un seul appel : pas melange avec le journal
}

static void onWin(int32_t x0, int32_t y0, int32_t x1, int32_t y1){
  int16_t b[4] = { (int16_t)x0, (int16_t)y0, (int16_t)x1, (int16_t)y1 };
  send('W', (const uint8_t*)b, 8);
}

static void onFill(uint16_t c, uint32_t n){
  uint8_t b[6] = { (uint8_t)(c & 255), (uint8_t)(c >> 8), (uint8_t)n, (uint8_t)(n >> 8), (uint8_t)(n >> 16), (uint8_t)(n >> 24) };
  send('F', b, 6);
}

static void onPx(const uint16_t* d, uint32_t n, bool swapped){
  if (!pkt) return;
  while (n){
    uint32_t k = n > CHUNK ? CHUNK : n;
    // RLE : [n][couleur] ; envoye si plus court que les pixels bruts
    uint16_t r = 0, w = 0;
    uint32_t i = 0;
    while (i < k){
      uint16_t c = swapped ? (uint16_t)(d[i] >> 8 | d[i] << 8) : d[i];
      uint8_t run = 1;
      while (i + run < k && run < 255){
        uint16_t c2 = swapped ? (uint16_t)(d[i + run] >> 8 | d[i + run] << 8) : d[i + run];
        if (c2 != c) break;
        run++;
      }
      if (r + 3 <= 3 * CHUNK){ rle[r++] = run; rle[r++] = c & 255; rle[r++] = c >> 8; }
      for (uint8_t j = 0; j < run; j++){ raw[w++] = c & 255; raw[w++] = c >> 8; }
      i += run;
    }
    if (r < w) send('R', rle, r); else send('P', raw, w);
    d += k; n -= k;
  }
}

// ---- commandes ----------------------------------------------------------------------------------
void mirrorSetRedraw(void (*fn)()){ sRedraw = fn; }
bool mirrorEnabled(){ return sOn; }

void mirrorEnable(bool on){
  if (on == sOn) { if (on && sRedraw) sRedraw(); return; }
  if (on){
    pkt = (uint8_t*)malloc(5 + 3 * CHUNK); rle = (uint8_t*)malloc(3 * CHUNK); raw = (uint8_t*)malloc(2 * CHUNK);
    if (!pkt || !rle || !raw){
      free(pkt); free(rle); free(raw); pkt = rle = raw = nullptr;
      Serial.println("[ecran] copie impossible : memoire insuffisante");
      return;
    }
  }
  sOn = on;
  tft_mirror_win  = on ? onWin  : nullptr;
  tft_mirror_fill = on ? onFill : nullptr;
  tft_mirror_px   = on ? onPx   : nullptr;
  if (!on){ delay(5); free(pkt); free(rle); free(raw); pkt = rle = raw = nullptr; }
  Serial.printf("[ecran] copie %s\n", on ? "active" : "arretee");
  if (on && sRedraw) sRedraw();
}

bool mirrorHandleLine(const String& l){
  if (l.startsWith("ICE SCREEN ")){ mirrorEnable(l.substring(11).toInt() != 0); return true; }
  if (l.startsWith("ICE TOUCH ")){
    int x = 0, y = 0, d = 0;
    if (sscanf(l.c_str() + 10, "%d %d %d", &x, &y, &d) == 3){
      sTx = constrain(x, 0, 319); sTy = constrain(y, 0, 239);
      sTouchDown = d != 0; sTouchT = millis();
    }
    return true;
  }
  return false;
}

void mirrorSetExternalReader(bool ext){ sExt = ext; }

void mirrorPoll(){
  if (sExt) return;
  while (Serial.available()){
    char c = Serial.read();
    if (c == '\r') continue;
    if (c == '\n'){ mirrorHandleLine(sLine); sLine = ""; continue; }
    if (sLine.length() < 64) sLine += c;
  }
}

bool mirrorTouch(int& x, int& y){
  if (sTouchDown && millis() - sTouchT > 4000) sTouchDown = false;   // page fermee doigt pose
  if (!sTouchDown) return false;
  x = sTx; y = sTy;
  return true;
}
