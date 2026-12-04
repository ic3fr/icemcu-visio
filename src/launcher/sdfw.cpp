// ============================================================================
//  sdfw.cpp  —  Carte SD sur le bus VSPI (l'ecran est sur HSPI)
// ============================================================================
#include "sdfw.h"
#include "board_config.h"
#include <SD.h>
#include <SPI.h>
#include <Update.h>
#include "display.h"

#define FW_DIR "/firmware"

static SPIClass sdSPI(VSPI);
static bool sOk = false;
static File sUp;
static String sUpPath;
static bool sUpOk = false;

bool sdOk(){ return sOk; }

bool sdInit(){
  static bool spiStarted = false;
  if (!spiStarted){ sdSPI.begin(PIN_SD_SCK, PIN_SD_MISO, PIN_SD_MOSI, PIN_SD_CS); spiStarted = true; }
  SD.end();
  sOk = SD.begin(PIN_SD_CS, sdSPI, 20000000);
  if (!sOk) sOk = SD.begin(PIN_SD_CS, sdSPI, 4000000);   // 2e essai, plus lent (cartes capricieuses)
  if (sOk && !SD.exists(FW_DIR)) SD.mkdir(FW_DIR);
  if (sOk) Serial.printf("[sd] OK, type %d, %llu Mo, libre %llu Mo\n", (int)SD.cardType(),
                         SD.cardSize() / (1024ULL * 1024ULL), sdFreeBytes() / (1024ULL * 1024ULL));
  else     Serial.println("[sd] pas de carte (ou carte illisible : FAT32 requis)");
  return sOk;
}

uint64_t sdFreeBytes(){
  if (!sOk) return 0;
  return SD.totalBytes() - SD.usedBytes();
}

bool sdSanitize(const String& in, String& out){
  String n = in;
  int slash = n.lastIndexOf('/');
  if (slash >= 0) n = n.substring(slash + 1);
  out = "";
  for (size_t i = 0; i < n.length() && out.length() < 40; i++){
    char c = n[i];
    if (isalnum((unsigned char)c) || c == '.' || c == '_' || c == '-') out += c;
    else if (c == ' ') out += '_';
  }
  String low = out; low.toLowerCase();
  return out.length() > 4 && low.endsWith(".bin");
}

// ajoute les .bin d'un dossier a la liste
static void scanDir(const char* dir, FwFile* out, int& n, int maxOut){
  File d = SD.open(dir);
  if (!d || !d.isDirectory()) return;
  for (File f = d.openNextFile(); f && n < maxOut; f = d.openNextFile()){
    if (f.isDirectory()) continue;
    String name = f.name();
    int slash = name.lastIndexOf('/');
    if (slash >= 0) name = name.substring(slash + 1);
    String low = name; low.toLowerCase();
    if (!low.endsWith(".bin") || name.startsWith(".")) continue;   // ignore ._fichiers de macOS
    bool dup = false;                                               // meme nom deja vu : garde /firmware
    for (int i = 0; i < n; i++) if (out[i].name == name){ dup = true; break; }
    if (dup) continue;
    out[n].name = name;
    out[n].size = f.size();
    out[n].dir  = dir;
    n++;
  }
}

// tous les firmwares trouves : dossier /firmware puis racine de la carte
int sdList(FwFile* out, int maxOut){
  if (!sOk) return 0;
  int n = 0;
  scanDir(FW_DIR, out, n, maxOut);
  scanDir("/", out, n, maxOut);
  for (int i = 1; i < n; i++)                       // tri alphabetique
    for (int k = i; k > 0 && out[k].name.compareTo(out[k-1].name) < 0; k--){
      FwFile t = out[k]; out[k] = out[k-1]; out[k-1] = t;
    }
  return n;
}

String sdFindApp(const char* base){
  static FwFile files[24];
  int n = sdList(files, 24);
  String b = base, best;
  float bestV = -1;
  for (int i = 0; i < n; i++){
    String low = files[i].name; low.toLowerCase();
    if (!low.startsWith(b) || low.length() <= b.length()) continue;
    char c = low[b.length()];
    if (c != '-' && c != '_' && c != '.') continue;
    float v = (c == '.') ? 0 : atof(low.c_str() + b.length() + 1);
    if (v > bestV){ bestV = v; best = files[i].name; }
  }
  return best;
}

// chemin reel d'un firmware : /firmware/<nom>, sinon /<nom>
static String resolvePath(const String& clean){
  String p = String(FW_DIR) + "/" + clean;
  if (SD.exists(p)) return p;
  p = "/" + clean;
  return SD.exists(p) ? p : String();
}

bool sdRemove(const String& name){
  String clean;
  if (!sOk || !sdSanitize(name, clean)) return false;
  String p = resolvePath(clean);
  return p.length() && SD.remove(p);
}

bool sdUploadBegin(const String& name){
  String clean;
  sUpOk = false;
  if (!sOk || !sdSanitize(name, clean)) return false;
  sUpPath = String(FW_DIR) + "/" + clean;
  if (SD.exists(sUpPath)) SD.remove(sUpPath);
  sUp = SD.open(sUpPath, FILE_WRITE);
  sUpOk = (bool)sUp;
  Serial.printf("[sd] reception de %s : %s\n", sUpPath.c_str(), sUpOk ? "ok" : "ECHEC");
  return sUpOk;
}

bool sdUploadWrite(const uint8_t* data, size_t len){
  if (!sUpOk) return false;
  if (sUp.write(data, len) != len){ sUpOk = false; }
  return sUpOk;
}

bool sdUploadEnd(){
  if (sUp) sUp.close();
  if (!sUpOk && sUpPath.length()) SD.remove(sUpPath);
  Serial.printf("[sd] reception terminee : %s\n", sUpOk ? "ok" : "ECHEC");
  return sUpOk;
}

void sdUploadAbort(){
  sUpOk = false;
  sdUploadEnd();
}

bool sdInstall(const String& name, ProgressFn cb, String& err){
  String clean;
  if (!sOk){ err = "pas de carte SD"; return false; }
  if (!sdSanitize(name, clean)){ err = "nom de fichier invalide"; return false; }
  String path = resolvePath(clean);
  File f = path.length() ? SD.open(path) : File();
  if (!f){ err = "fichier introuvable"; return false; }
  uint32_t size = f.size();
  if (size < 1024 || f.peek() != 0xE9){ f.close(); err = "ce n'est pas un firmware ESP32"; return false; }

  // ecrit dans la partition d'application suivante : ota_0
  if (!Update.begin(size, U_FLASH)){ f.close(); err = Update.errorString(); return false; }
  static uint8_t buf[4096];
  uint32_t done = 0;
  while (done < size){
    size_t n = f.read(buf, sizeof(buf));
    if (n == 0){ err = "lecture SD interrompue"; break; }
    if (Update.write(buf, n) != n){ err = Update.errorString(); break; }
    done += n;
    if (cb) cb(done, size);
  }
  f.close();
  if (done != size){ Update.abort(); return false; }
  if (!Update.end(true)){ err = Update.errorString(); return false; }   // verifie + selectionne ota_0
  Serial.printf("[sd] %s installe (%u octets)\n", clean.c_str(), size);
  return true;
}

// ---- image de demarrage ------------------------------------------------------------
#define SPLASH_PATH "/splash.raw"
static File sSp;
static uint32_t sSpBytes = 0;
static bool sSpOk = false;

bool sdSplashExists(){
  if (!sOk || !SD.exists(SPLASH_PATH)) return false;
  File f = SD.open(SPLASH_PATH);
  bool ok = f && f.size() == SPLASH_BYTES;
  if (f) f.close();
  return ok;
}

bool sdSplashShow(){
  if (!sdSplashExists()) return false;
  File f = SD.open(SPLASH_PATH);
  if (!f) return false;
  static uint16_t line[320 * 8];                     // 8 lignes a la fois (5 Ko)
  for (int y = 0; y < 240; y += 8){
    size_t want = sizeof(line);
    if (f.read((uint8_t*)line, want) != want){ f.close(); return false; }
    displayPushRgb565(0, y, 320, 8, line);
  }
  f.close();
  return true;
}

bool sdSplashBegin(){
  sSpOk = false; sSpBytes = 0;
  if (!sOk) return false;
  if (SD.exists(SPLASH_PATH)) SD.remove(SPLASH_PATH);
  sSp = SD.open(SPLASH_PATH, FILE_WRITE);
  sSpOk = (bool)sSp;
  return sSpOk;
}

bool sdSplashWrite(const uint8_t* data, size_t len){
  if (!sSpOk) return false;
  if (sSpBytes + len > SPLASH_BYTES || sSp.write(data, len) != len) sSpOk = false;
  sSpBytes += len;
  return sSpOk;
}

bool sdSplashEnd(){
  if (sSp) sSp.close();
  bool ok = sSpOk && sSpBytes == SPLASH_BYTES;
  if (!ok && sOk) SD.remove(SPLASH_PATH);
  Serial.printf("[sd] image de demarrage : %s (%u octets)\n", ok ? "ok" : "REFUSEE", sSpBytes);
  return ok;
}

bool sdSplashRemove(){
  return sOk && SD.exists(SPLASH_PATH) && SD.remove(SPLASH_PATH);
}

// lecture sequentielle de /splash.raw par paquets de lignes (pour splashfx)
bool sdSplashRows(int y, uint16_t* rows, int nrows){
  static File f;
  if (y == 0){
    if (f) f.close();
    if (!sdSplashExists()) return false;
    f = SD.open(SPLASH_PATH);
  }
  if (!f) return false;
  size_t want = (size_t)nrows * 320 * 2;
  bool ok = f.read((uint8_t*)rows, want) == want;
  if (!ok || y + nrows >= 240) f.close();
  return ok;
}
