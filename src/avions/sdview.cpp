// ============================================================================
//  sdview.cpp
// ============================================================================
#include "sdview.h"
#include "board_config.h"
#include <SD.h>
#include <SPI.h>

static const int VW = 320;
static SPIClass sdSPI(VSPI);
static bool sOk = false;
static File sView;

bool sdviewSdOk(){ return sOk; }

// efface un dossier et son contenu (anciens caches de tuiles)
static void rmTree(const String& d){
  File dir = SD.open(d);
  if (!dir) return;
  for (File f = dir.openNextFile(); f; f = dir.openNextFile()){
    String n = d + "/" + String(f.name()).substring(String(f.name()).lastIndexOf('/') + 1);
    bool isDir = f.isDirectory();
    f.close();
    if (isDir) rmTree(n); else SD.remove(n);
  }
  dir.close();
  SD.rmdir(d);
}

bool sdviewInit(){
  sdSPI.begin(PIN_SD_SCK, PIN_SD_MISO, PIN_SD_MOSI, PIN_SD_CS);
  sOk = SD.begin(PIN_SD_CS, sdSPI, 20000000);
  if (!sOk) sOk = SD.begin(PIN_SD_CS, sdSPI, 4000000);
  if (sOk && !SD.exists("/avions")) SD.mkdir("/avions");
  for (const char* old : {"/avions/s0", "/avions/osm", "/avions/esri"})   // caches des versions a tuiles
    if (sOk && SD.exists(old)) rmTree(old);
  Serial.printf("[avions] carte SD %s\n", sOk ? "OK" : "absente");
  return sOk;
}

double lonToPx(double lon, double z){ return (lon + 180.0) / 360.0 * 256.0 * pow(2.0, z); }
double latToPy(double lat, double z){
  double r = lat * PI / 180.0;
  return (1.0 - log(tan(r) + 1.0 / cos(r)) / PI) / 2.0 * 256.0 * pow(2.0, z);
}
double metersPerPixel(double lat, double z){ return 156543.03 * cos(lat * PI / 180.0) / pow(2.0, z); }

void sdviewClose(){ if (sView) sView.close(); }

bool sdviewRead(int y, int h, uint16_t* out){
  if (!sOk) return false;
  if (!sView) sView = SD.open("/avions/view.raw", FILE_READ);
  if (!sView) return false;
  if (!sView.seek((uint32_t)y * VW * 2)){ sView.close(); return false; }
  size_t n = (size_t)VW * h * 2;
  if (sView.read((uint8_t*)out, n) != n){ sView.close(); return false; }
  return true;
}
