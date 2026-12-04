// ============================================================================
//  INFOSYS  —  caracteristiques de la carte NiceMCU-32S-DEV 2.8IPS
//
//  6 pages : Puce, Memoire, Broches 1/2, Broches 2/2, Peripheriques, Reseau.
//  Ecrit /sys.txt a la racine de la carte SD (et l'imprime sur le port serie) :
//  toutes les infos + notes pour developper de nouveaux firmwares.
//
//  Toucher : gauche = page precedente, droite = page suivante,
//            centre (page Peripheriques) = changer la couleur de la LED,
//            double toucher = bandeau du haut, appui long (5 s) = revenir au lanceur.
// ============================================================================
#include <Arduino.h>
#include <TFT_eSPI.h>
#include <Wire.h>
#include <WiFi.h>
#include <SD.h>
#include <SPI.h>
#include <esp_chip_info.h>
#include <esp_ota_ops.h>
#include <esp_partition.h>
#include <esp_mac.h>
#include <esp_system.h>
#include <esp_arduino_version.h>
#include "board_config.h"
#include "theme.h"
#include "touch.h"
#include "bootsel.h"
#include "version.h"
#include "gesture.h"
#include "appconfig.h"
#include "led.h"
#include "chime.h"

static TFT_eSPI tft;
static SPIClass sdSPI(VSPI);
static bool sdOk = false;

static uint16_t cBg, cPanel, cText, cDim, cAcc, cAlert;
static uint16_t c565(uint32_t h){ return tft.color565((h >> 16) & 255, (h >> 8) & 255, h & 255); }

// ---- une ligne "cle : valeur" -------------------------------------------------------
struct Line { String k, v; bool title; };
static const int MAXL = 24;
static Line L[MAXL];
static int nL = 0;
static void add(const String& k, const String& v){ if (nL < MAXL){ L[nL].k = k; L[nL].v = v; L[nL].title = false; nL++; } }
static void head(const String& t){ if (nL < MAXL){ L[nL].k = t; L[nL].v = ""; L[nL].title = true; nL++; } }

static String hex32(uint32_t v){ char b[12]; snprintf(b, sizeof(b), "0x%06X", v); return b; }
static String ko(uint32_t v){ char b[20]; snprintf(b, sizeof(b), "%u Ko", v / 1024); return b; }
static String mo(uint64_t v){ char b[20]; snprintf(b, sizeof(b), "%.2f Mo", v / 1048576.0); return b; }
static String macStr(const uint8_t* m){ char b[20]; snprintf(b, sizeof(b), "%02X:%02X:%02X:%02X:%02X:%02X", m[0], m[1], m[2], m[3], m[4], m[5]); return b; }

// ---- informations collectees une fois -------------------------------------------------
static uint8_t touchChip = 0, touchProj = 0, touchFw = 0;
static String i2cFound;
static String netLines[12]; static int nNet = 0;
static bool netDone = false, sysWritten = false;
static uint32_t tWifiStart = 0;
static int ledState = 0;                               // 0 eteinte, 1 R, 2 V, 3 B, 4 blanc

static const char* resetReason(){
  switch (esp_reset_reason()){
    case ESP_RST_POWERON:  return "mise sous tension";
    case ESP_RST_SW:       return "logiciel (esp_restart)";
    case ESP_RST_PANIC:    return "plantage (panic)";
    case ESP_RST_INT_WDT:
    case ESP_RST_TASK_WDT:
    case ESP_RST_WDT:      return "chien de garde";
    case ESP_RST_BROWNOUT: return "baisse de tension";
    case ESP_RST_DEEPSLEEP:return "reveil de veille";
    case ESP_RST_EXT:      return "broche EN (reset)";
    default:               return "inconnue";
  }
}

static const char* flashMode(){
  switch (ESP.getFlashChipMode()){
    case FM_QIO: return "QIO"; case FM_QOUT: return "QOUT"; case FM_DIO: return "DIO";
    case FM_DOUT: return "DOUT"; case FM_FAST_READ: return "FAST_READ"; case FM_SLOW_READ: return "SLOW_READ";
    default: return "?";
  }
}

static uint8_t touchReg(uint8_t r){
  Wire.beginTransmission(TOUCH_ADDR);
  Wire.write(r);
  if (Wire.endTransmission(false) != 0) return 0;
  if (Wire.requestFrom(TOUCH_ADDR, 1) < 1) return 0;
  return Wire.read();
}

static void probeHardware(){
  touchChip = touchReg(0xA7); touchProj = touchReg(0xA8); touchFw = touchReg(0xA9);
  i2cFound = "";
  for (uint8_t a = 1; a < 127; a++){
    Wire.beginTransmission(a);
    if (Wire.endTransmission() == 0){ char b[8]; snprintf(b, sizeof(b), "0x%02X ", a); i2cFound += b; }
  }
  if (!i2cFound.length()) i2cFound = "aucun";
  sdSPI.begin(PIN_SD_SCK, PIN_SD_MISO, PIN_SD_MOSI, PIN_SD_CS);
  sdOk = SD.begin(PIN_SD_CS, sdSPI, 20000000);
}

// ---- les pages ---------------------------------------------------------------------------
static const int NPAGE = 6;
static const char* PAGE_NAME[NPAGE] = {"PUCE", "MEMOIRE", "BROCHES 1/2", "BROCHES 2/2", "PERIPHERIQUES", "RESEAU"};

static void pagePuce(){
  esp_chip_info_t ci; esp_chip_info(&ci);
  add("Modele", String(ESP.getChipModel()) + " rev " + ESP.getChipRevision());
  add("Coeurs / CPU", String(ci.cores) + " x Xtensa LX6, " + getCpuFrequencyMhz() + " MHz");
  String f = "";
  if (ci.features & CHIP_FEATURE_WIFI_BGN) f += "WiFi 2.4GHz b/g/n ";
  if (ci.features & CHIP_FEATURE_BT) f += "BT ";
  if (ci.features & CHIP_FEATURE_BLE) f += "BLE";
  add("Radio", f);
  add("Flash integree", (ci.features & CHIP_FEATURE_EMB_FLASH) ? "oui" : "non (externe)");
  uint8_t m[6];
  esp_read_mac(m, ESP_MAC_WIFI_STA); add("MAC WiFi", macStr(m));
  esp_read_mac(m, ESP_MAC_BT);       add("MAC Bluetooth", macStr(m));
  char b[24]; snprintf(b, sizeof(b), "%012llX", ESP.getEfuseMac()); add("ID (eFuse)", b);
  add("ESP-IDF", esp_get_idf_version());
  snprintf(b, sizeof(b), "%d.%d.%d", ESP_ARDUINO_VERSION_MAJOR, ESP_ARDUINO_VERSION_MINOR, ESP_ARDUINO_VERSION_PATCH);
  add("Arduino-ESP32", b);
  add("Dernier reset", resetReason());
  uint32_t s = millis() / 1000;
  snprintf(b, sizeof(b), "%luh %02lum %02lus", (unsigned long)(s / 3600), (unsigned long)(s / 60 % 60), (unsigned long)(s % 60));
  add("Fonctionne depuis", b);
  snprintf(b, sizeof(b), "%.1f C (peu fiable)", temperatureRead());
  add("Temp. interne", b);
}

static void pageMemoire(){
  add("Flash", mo(ESP.getFlashChipSize()) + ", " + (ESP.getFlashChipSpeed() / 1000000) + " MHz, " + flashMode());
  add("PSRAM", ESP.getPsramSize() ? mo(ESP.getPsramSize()) : String("aucune"));
  add("RAM (tas) totale", ko(ESP.getHeapSize()));
  add("RAM libre", ko(ESP.getFreeHeap()));
  add("RAM libre minimum", ko(ESP.getMinFreeHeap()));
  add("Plus grand bloc", ko(ESP.getMaxAllocHeap()));
  add("Ce firmware", ko(ESP.getSketchSize()));
  head("PARTITIONS  (nom type adresse taille)");
  const esp_partition_t* run = esp_ota_get_running_partition();
  for (int pass = 0; pass < 2; pass++){
    esp_partition_iterator_t it = esp_partition_find(pass ? ESP_PARTITION_TYPE_DATA : ESP_PARTITION_TYPE_APP,
                                                     ESP_PARTITION_SUBTYPE_ANY, NULL);
    for (; it; it = esp_partition_next(it)){
      const esp_partition_t* p = esp_partition_get(it);
      char b[48];
      snprintf(b, sizeof(b), "%s 0x%06X %s%s", pass ? "data" : "app ", (unsigned)p->address,
               mo(p->size).c_str(), p == run ? "  <- en cours" : "");
      add(p->label, b);
    }
    esp_partition_iterator_release(it);
  }
}

static void pageBroches1(){
  head("ECRAN ST7789 240x320  (bus HSPI, verifie)");
  add("MOSI / SCLK", "GPIO13 / GPIO14");
  add("CS / DC", "GPIO15 / GPIO12");
  add("RST", "GPIO2 (partage avec le tactile)");
  add("Retroeclairage", "GPIO25, PWM, actif-HAUT (verifie)");
  head("TACTILE CST816D  (I2C 0x15, verifie)");
  add("SDA / SCL", "GPIO33 / GPIO32, 400 kHz");
  add("INT", "GPIO36 (entree seule)");
  head("CARTE microSD  (bus VSPI, verifie)");
  add("CS", "GPIO5  (pas IO27 du connecteur SPI)");
  add("SCK / MISO / MOSI", "GPIO18 / GPIO19 / GPIO23");
  head("LED RVB  LED1  (actif-BAS, verifie)");
  add("Rouge / Vert / Bleu", "GPIO4 / GPIO16 / GPIO17");
}

static void pageBroches2(){
  head("BOUTONS ET SERIE");
  add("BOOT", "GPIO0 (bouton, broche de demarrage)");
  add("RST", "broche EN (bouton)");
  add("UART0 TX / RX", "GPIO1 / GPIO3 (USB-serie, connecteur UART)");
  head("CONNECTEURS (serigraphie, non testes)");
  add("SPI ext.", "IO27(CS) IO18(SCK) IO19(MISO) IO23(MOSI)");
  add("I/O", "3V3, IO39, GND  (IO39 = entree seule)");
  add("SPEAKER", "ampli integre, broche inconnue (GPIO26 ?)");
  head("BROCHES A PRIORI LIBRES");
  add("GPIO21, 22, 26, 27", "E/S (a verifier avant usage)");
  add("GPIO34, 35, 39", "entree seule, sans pull-up");
  head("A EVITER / PRUDENCE");
  add("GPIO0, 2, 5, 12, 15", "broches de demarrage (strapping)");
  add("GPIO6 a 11", "reservees a la flash");
}

static void pagePeriph(){
  head("ECRAN");
  add("Pilote", "ST7789 IPS, inversion ON, ordre BGR");
  add("Liaison", "SPI 24 MHz (HSPI), rotation 1 = paysage");
  head("TACTILE");
  char b[48];
  snprintf(b, sizeof(b), "0x%02X (B6 = CST816D)  projet 0x%02X  fw 0x%02X", touchChip, touchProj, touchFw);
  add("Puce", b);
  add("Bus I2C (33/32)", i2cFound);
  head("CARTE SD");
  if (sdOk){
    const char* t = SD.cardType() == CARD_SDHC ? "SDHC" : SD.cardType() == CARD_SD ? "SD" : SD.cardType() == CARD_MMC ? "MMC" : "?";
    add("Type / taille", String(t) + ", " + mo(SD.cardSize()));
    add("Utilise / libre", mo(SD.usedBytes()) + " / " + mo(SD.totalBytes() - SD.usedBytes()));
  } else add("Etat", "absente ou illisible");
  head("EN DIRECT");
  add("Bouton BOOT", digitalRead(0) == LOW ? "APPUYE" : "relache");
  static const char* LEDN[5] = {"eteinte", "ROUGE", "VERTE", "BLEUE", "BLANCHE"};
  add("LED (toucher centre)", LEDN[ledState]);
}

static void pageReseau(){
  add("WiFi configure", gCfg.ssid);
  if (WiFi.status() == WL_CONNECTED){
    add("Etat", "connecte");
    add("IP / masque", WiFi.localIP().toString() + " / " + WiFi.subnetMask().toString());
    add("Passerelle", WiFi.gatewayIP().toString());
    add("DNS", WiFi.dnsIP().toString());
    add("Signal / canal", String(WiFi.RSSI()) + " dBm / " + WiFi.channel());
    add("Nom d'hote", WiFi.getHostname());
  } else add("Etat", netDone ? "non connecte" : "connexion...");
  if (nNet){
    head("RESEAUX VISIBLES");
    for (int i = 0; i < nNet; i++) add("", netLines[i]);
  }
}

static void buildPage(int p){
  nL = 0;
  switch (p){
    case 0: pagePuce(); break;
    case 1: pageMemoire(); break;
    case 2: pageBroches1(); break;
    case 3: pageBroches2(); break;
    case 4: pagePeriph(); break;
    case 5: pageReseau(); break;
  }
}

// ---- affichage ----------------------------------------------------------------------------
static int page = 0;

static bool panelOn = true;                 // bandeau du haut (double toucher)
static void drawHeader(){
  if (!panelOn){ tft.fillRect(0, 0, 320, 23, cBg); return; }
  tft.fillRect(0, 0, 320, 22, cPanel);
  tft.setTextDatum(TL_DATUM);
  tft.setTextColor(cAcc, cPanel);
  tft.drawString(String("INFOSYS v" APP_VERSION "  ") + PAGE_NAME[page], 6, 3, 2);
  tft.setTextDatum(TR_DATUM);
  tft.setTextColor(cDim, cPanel);
  tft.drawString(String("<  ") + (page + 1) + "/" + NPAGE + "  >", 314, 7, 1);
  tft.drawFastHLine(0, 22, 320, cDim);
}

static void drawBody(bool full){
  if (full) tft.fillRect(0, 23, 320, 205, cBg);
  buildPage(page);
  int y = 28;
  tft.setTextDatum(TL_DATUM);
  for (int i = 0; i < nL && y < 222; i++){
    if (L[i].title){
      tft.setTextColor(cAcc, cBg); tft.setTextPadding(0);
      tft.drawString(L[i].k, 4, y + 2, 1);
      y += 12;
      continue;
    }
    tft.setTextPadding(0);
    tft.setTextColor(cDim, cBg);
    if (L[i].k.length()) tft.drawString(L[i].k, 4, y, 1);
    tft.setTextColor(cText, cBg);
    tft.setTextPadding(320 - 116);                         // efface l'ancienne valeur
    tft.drawString(L[i].v, L[i].k.length() ? 116 : 10, y, 1);
    y += 10;
  }
  tft.setTextPadding(0);
}

static void drawFooter(const String& msg){
  tft.fillRect(0, 228, 320, 12, cBg);
  tft.setTextDatum(TL_DATUM);
  tft.setTextColor(cDim, cBg);
  tft.drawString(msg, 4, 230, 1);
}

// ---- sys.txt --------------------------------------------------------------------------------
static const char* DEV_NOTES = R"TXT(
==== NOTES POUR DEVELOPPER UN NOUVEAU FIRMWARE ====

Projet PlatformIO : astro-weather-clock/
  src/common/   code partage (ecran, config, lanceur, themes, effets)
  src/launcher/ le lanceur (partition "factory")
  src/<app>/    une application (astro, chute, sphere, infosys...)

Nouveau firmware "monapp" :
  1. creer src/monapp/main.cpp
  2. dans platformio.ini :
       [env:monapp]
       build_src_filter = +<common/> +<monapp/>
       board_upload.offset_address = 0x1A0000
       board_upload.maximum_size = 2424832
  3. dans setup() :  bootReturnToLauncherNext();  bootClaimName("monapp");
     (un redemarrage repasse par le lanceur ; nom affiche dans le menu)
  4. retour au lanceur depuis l'appli : bootOpenLauncherMenu();
     gestes communs (common/gesture.h) : double toucher = barre des menus,
     appui de 5 s = menu du lanceur (displayEnableGestures() pour LVGL)
  5. pio run -e monapp  -> .pio/build/monapp/firmware.bin
     a envoyer sur la SD (/firmware) via http://astro.local, puis "Installer".
     ou par USB : pio run -e monapp -t upload (ecrit directement dans ota_0)

Ecran (TFT_eSPI, reglages par build_flags dans platformio.ini) :
  ST7789 240x320, TFT_INVERSION_ON, TFT_RGB_ORDER=TFT_BGR, SPI 24 MHz, USE_HSPI_PORT
  tft.setRotation(1) = paysage 320x240 (USB a droite) ; 0 = portrait 240x320
  pushColors(buf, n, true) : pixels RGB565 natifs (uint16 little-endian)
  Retroeclairage : ledcSetup(0, 5000, 8); ledcAttachPin(25, 0); ledcWrite(0, 0..255)  (actif-HAUT)
  Avec LVGL : displayInit() / displayTick() (common/display.h), polices unscii 8/16.

Tactile CST816D (I2C 0x15, Wire.begin(33, 32, 400000)) :
  lire 5 octets a partir du registre 0x02 : doigts, XH, XL, YH, YL (12 bits)
  coordonnees natives en portrait (x 0..239, y 0..319)
  paysage (rotation 1) : x_ecran = y_brut ; y_ecran = 239 - x_brut
  le reset (GPIO2) est partage avec l'ecran : ne pas le piloter apres tft.init()

Carte SD : SPIClass sd(VSPI); sd.begin(18, 19, 23, 5); SD.begin(5, sd, 20000000)
  FAT32, 32 Go max. Firmwares dans /firmware, image de demarrage /splash.raw
  (320x240 RGB565 little-endian, 153600 octets).

LED RVB : GPIO4 / 16 / 17, allumee au niveau BAS (common/led.h : ledSet(r, g, b)).

Memoire non volatile (Preferences / NVS), namespaces utilises :
  cfg    : ssid, pass, city, lat, lon, tz (POSIX), geoPend   (common/appconfig.h)
  astro  : theme (0 vert, 1 ambre, 2 rouge, 3 kaki)         (common/theme.h)
  boot   : fw (nom installe), menu (ouvrir le menu)         (common/bootsel.h)
  chute  : best (record)

Effets communs (common/splashfx.h) :
  splashShow(lecture) ; splashPrepare(lecture) ; splashExplode(x, y) ; splashRelease()
  la fonction de lecture fournit 8 lignes de 320 px RGB565 a la fois.

API web du lanceur (http://astro.local, menu du lanceur ouvert) :
  GET  /api/status            etat + liste des firmwares
  POST /api/upload            (multipart "file") firmware .bin -> /firmware
  POST /api/install name=x    installe x depuis la SD
  POST /api/delete  name=x    supprime x
  POST /api/launch            lance l'application installee
  POST /api/splash            (multipart) image de demarrage 153600 octets
  POST /api/wifi ssid= pass=  ;  POST /api/location city= lat= lon= tz=
  GET  /api/geocode?q=ville   recherche de ville (Open-Meteo)

Prudence materielle :
  GPIO0/2/5/12/15 = broches de demarrage : pas de pull-up/pull-down externe fort.
  GPIO34-39 = entree seule. GPIO6-11 = flash, ne jamais utiliser.
  Pas de PSRAM : eviter les tampons > ~100 Ko (plus grand bloc libre limite).
)TXT";

static String buildSysTxt(){
  String s;
  s.reserve(9000);
  s += "INFOSYS v" APP_VERSION " - carte NiceMCU-32S-DEV 2.8IPS (module XH-32S, ESP32-D0WD-V3)\n";
  s += "Genere par le firmware INFOSYS. Mention (verifie) = teste sur cette carte.\n";
  int keep = page;
  for (int p = 0; p < NPAGE; p++){
    page = p;
    buildPage(p);
    s += "\n==== "; s += PAGE_NAME[p]; s += " ====\n";
    for (int i = 0; i < nL; i++){
      if (L[i].title){ s += "\n-- "; s += L[i].k; s += " --\n"; continue; }
      char b[160];
      snprintf(b, sizeof(b), "  %-22s %s\n", L[i].k.c_str(), L[i].v.c_str());
      s += b;
    }
  }
  page = keep;
  s += DEV_NOTES;
  return s;
}

static void writeSysTxt(){
  String s = buildSysTxt();
  Serial.println("\n----- DEBUT sys.txt -----");
  Serial.print(s);
  Serial.println("----- FIN sys.txt -----");
  if (sdOk){
    File f = SD.open("/sys.txt", FILE_WRITE);
    if (f){ f.print(s); f.close(); drawFooter("sys.txt ecrit sur la carte SD (" + String(s.length()) + " octets)"); return; }
  }
  drawFooter(sdOk ? "echec d'ecriture de sys.txt" : "pas de carte SD : sys.txt non ecrit");
}

// ---- tactile --------------------------------------------------------------------------------

static void setLed(){
  static const bool C[5][3] = {{0,0,0},{1,0,0},{0,1,0},{0,0,1},{1,1,1}};
  ledSet(C[ledState][0], C[ledState][1], C[ledState][2]);
}

void setup(){
  Serial.begin(921600);                 // meme vitesse que le lanceur : ICE INSTALLER reste connecte (ecran deporte)
  bootReturnToLauncherNext();
  bootClaimName("infosys");
  chimePlay();                               // petites notes de demarrage (haut-parleur)
  cfgLoad();
  pinMode(0, INPUT_PULLUP);
  ledInit();

  directInit(tft);                             // ecran, tactile, retroeclairage (touch.cpp)
  const Palette& P = PALS[themeLoad()];
  cBg = c565(P.bg); cPanel = c565(P.panel); cText = c565(P.text);
  cDim = c565(P.dim); cAcc = c565(P.accent); cAlert = c565(P.alert);
  tft.fillScreen(cBg);

  probeHardware();
  panelOn = panelLoad();
  drawHeader();
  drawBody(true);
  drawFooter("connexion WiFi... (sys.txt ensuite)");

  WiFi.mode(WIFI_STA);
  WiFi.setTxPower(WIFI_POWER_11dBm);
  WiFi.begin(gCfg.ssid, gCfg.pass);
  tWifiStart = millis();
}

void loop(){
  static uint32_t tRefresh = 0;

  // WiFi : attente puis scan, puis ecriture de sys.txt
  if (!netDone && (WiFi.status() == WL_CONNECTED || millis() - tWifiStart > 12000)){
    netDone = true;
    drawFooter("recherche des reseaux WiFi...");
    int n = WiFi.scanNetworks();
    nNet = 0;
    for (int i = 0; i < n && nNet < 8; i++){
      char b[60];
      snprintf(b, sizeof(b), "%-20.20s %4d dBm  c%-2d %s", WiFi.SSID(i).c_str(), WiFi.RSSI(i), WiFi.channel(i),
               WiFi.encryptionType(i) == WIFI_AUTH_OPEN ? "ouvert" : "");
      netLines[nNet++] = b;
    }
    WiFi.scanDelete();
    if (page == 5) drawBody(true);
    writeSysTxt();
    sysWritten = true;
  }

  // tactile : gauche/droite = pages, double toucher = bandeau, appui 5 s = lanceur
  static Gesture g;
  int x = 0, y = 0;
  bool now = touchReadLandscape(x, y);
  switch (g.feed(now, x, y)){
    case GE_TAP:
      if (g.tapX < 100)      { page = (page + NPAGE - 1) % NPAGE; drawHeader(); drawBody(true); }
      else if (g.tapX > 220) { page = (page + 1) % NPAGE;         drawHeader(); drawBody(true); }
      else if (page == 4){ ledState = (ledState + 1) % 5; setLed(); drawBody(false); }
      break;
    case GE_DOUBLE: panelOn = !panelOn; panelSave(panelOn); drawHeader(); break;
    case GE_LONG:   bootOpenLauncherMenu(); break;
    default: break;
  }

  // valeurs en direct (temps, RAM, bouton, signal)
  if (millis() - tRefresh > 1000){ tRefresh = millis(); drawBody(false); }
  delay(15);
}
