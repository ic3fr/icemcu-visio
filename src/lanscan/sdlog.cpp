// ============================================================================
//  sdlog.cpp  —  voir sdlog.h
// ============================================================================
#include "sdlog.h"
#include <SD.h>
#include <SPI.h>
#include <time.h>
#include "board_config.h"

static SPIClass sdSPI(VSPI);
static bool sMounted = false, sWant = false;
static const char* DIR = "/scanlan";
static char sCur[24] = "";

static bool mount(){
  if (sMounted) return true;
  sdSPI.begin(PIN_SD_SCK, PIN_SD_MISO, PIN_SD_MOSI, PIN_SD_CS);
  sMounted = SD.begin(PIN_SD_CS, sdSPI, 20000000);
  if (!sMounted) sMounted = SD.begin(PIN_SD_CS, sdSPI, 4000000);
  if (sMounted && !SD.exists(DIR)) SD.mkdir(DIR);
  return sMounted;
}

// roulement : scan4 efface, scan3->scan4, scan2->scan3, scan1->scan2, nouveau scan1
static void rotate(){
  char a[24], b[24];
  snprintf(a, sizeof(a), "%s/scan4.txt", DIR); if (SD.exists(a)) SD.remove(a);
  for (int i = 3; i >= 1; i--){
    snprintf(a, sizeof(a), "%s/scan%d.txt", DIR, i);
    snprintf(b, sizeof(b), "%s/scan%d.txt", DIR, i + 1);
    if (SD.exists(a)) SD.rename(a, b);
  }
  snprintf(sCur, sizeof(sCur), "%s/scan1.txt", DIR);
}

bool sdlogBegin(bool enabled){
  sWant = enabled;
  if (!enabled){ sCur[0] = 0; return false; }
  if (!mount()){ sCur[0] = 0; return false; }
  rotate();
  File f = SD.open(sCur, FILE_WRITE);         // cree le fichier de la generation courante
  if (!f){ sCur[0] = 0; return false; }
  f.println("=== SCAN LAN - journal reseau local ===");
  f.println("(Rien n'est envoye sur Internet. Fichier sur la carte SD.)");
  uint32_t t = time(nullptr);
  if (t > 1700000000){
    char ts[40]; time_t tt = t; struct tm* lt = localtime(&tt);
    strftime(ts, sizeof(ts), "demarrage : %Y-%m-%d %H:%M:%S", lt);
    f.println(ts);
  } else f.println("demarrage : heure inconnue (pas encore de NTP)");
  f.println();
  f.close();
  Serial.printf("[lan] journal SD actif : %s\n", sCur);
  return true;
}

bool sdlogReady(){ return sMounted; }
bool sdlogActive(){ return sWant && sMounted && sCur[0]; }
const char* sdlogPath(){ return sCur; }

static void stamp(File& f){
  uint32_t t = time(nullptr);
  if (t > 1700000000){ char ts[12]; time_t tt = t; strftime(ts, sizeof(ts), "%H:%M:%S ", localtime(&tt)); f.print(ts); }
  else { char ms[16]; snprintf(ms, sizeof(ms), "[%lus] ", (unsigned long)(millis() / 1000)); f.print(ms); }
}

void sdlogLine(const char* s){
  if (!sdlogActive()) return;
  File f = SD.open(sCur, FILE_APPEND);
  if (!f) return;
  stamp(f); f.println(s); f.close();
}

void sdlogRaw(const char* s){
  if (!sdlogActive()) return;
  File f = SD.open(sCur, FILE_APPEND);
  if (!f){ Serial.println("[lan] journal SD : ecriture impossible"); return; }
  f.println(s); f.close();
}
uint32_t sdlogSize(){
  if (!sdlogActive()) return 0;
  File f = SD.open(sCur, FILE_READ); if (!f) return 0;
  uint32_t n = f.size(); f.close(); return n;
}
