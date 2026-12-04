// ============================================================================
//  main.cpp  —  LANCEUR (partition "factory", toujours installe)
//
//  Au demarrage :
//   - une application est installee et aucun menu n'est demande
//       -> compte a rebours (touchez l'ecran pour le menu), puis lancement
//   - sinon -> accueil a icones : une icone installe (si besoin) et lance son
//     firmware ; l'engrenage ouvre les parametres (couleurs, lieu, firmwares)
//   - pas de WiFi : l'installation se fait depuis l'ordinateur par le cable USB
//     (page ICE INSTALLER, usblink.h)
// ============================================================================
#include <Arduino.h>
#include "config.h"
#include "version.h"
#include "display.h"
#include "led.h"
#include "appconfig.h"
#include "bootsel.h"
#include "sdfw.h"
#include "usblink.h"
#include "lui.h"
#include "state.h"
#include "splashfx.h"
#include "theme.h"
#include "apps.h"
#include <WiFi.h>

enum Mode { M_COUNTDOWN, M_MENU };
static Mode mode = M_MENU;
static uint32_t tStart = 0, tRefresh = 0;
static int lastShown = -1;

// WiFi en arriere-plan (sans page web) : heure par Internet et adresse IP pour la barre du haut
static void wifiStart(){
  static bool started = false;
  if (started || !cfgHasWifi() || usbSessionActive()) return;   // pas pendant une session USB
  started = true;
  WiFi.mode(WIFI_STA);
  WiFi.setTxPower(WIFI_POWER_11dBm);
  WiFi.begin(gCfg.ssid, gCfg.pass);                     // non bloquant
  configTzTime(gCfg.tz, NTP_SERVER, "time.nist.gov");   // heure des que le WiFi est la
  Serial.printf("[lanceur] WiFi : connexion a %s...\n", gCfg.ssid);
}

static void enterMenu(){
  mode = M_MENU;
  wifiStart();
  luiRefreshFiles();
  if (luiTakeParamsRequest()) luiShowMenu(); else luiShowHome();
  displayTick();
  luiRefreshStatus();
  tRefresh = millis();
}

static void doInstall(const String& name, bool launch = true){
  luiShowInstall(name);
  String err;
  bool ok = sdInstall(name, luiInstallProgress, err);
  if (ok && !launch){                  // Parametres : installe, on reste dans le lanceur
    bootSetInstalledName(name.c_str());
    luiInstallResult(true, "installe");
    delay(1000);
    luiShowMenu();
    luiMessage(name + " installe", false);
    return;
  }
  if (ok){
    bootSetInstalledName(name.c_str());
    luiInstallResult(true, "installe ! demarrage...");
    delay(800);
    bootLaunchApp();                 // ota_0 est deja selectionnee par l'installation
    esp_restart();
  }
  Serial.printf("[lanceur] echec installation : %s\n", err.c_str());
  luiInstallResult(false, "echec : " + err);
  delay(2500);
  bootSetStartTab(-1);
  luiShowHome();
  luiToast("echec : " + err, true);
}

// icone d'application : lance le firmware s'il est deja installe (meme fichier),
// sinon l'installe depuis la carte SD puis le lance
static void doApp(const String& key){
  const AppDef* a = appFind(key);
  if (!a) return;
  String file = sdFindApp(a->base);
  String inst = bootInstalledName(), low = inst;
  low.toLowerCase();
  bool same = bootAppAvailable() && (file.length() ? inst == file : low.startsWith(a->base));
  Serial.printf("[lanceur] icone %s : fichier '%s', installe '%s'\n", a->key, file.c_str(), inst.c_str());
  if (!same && !file.length()){
    luiToast(String(a->title) + "\nabsent de la carte SD", true);
    return;
  }
  bootSetStartTab(a->tab);
  if (same){
    luiToast(String("lancement\n") + a->title);
    displayTick();
    delay(300);
    bootLaunchApp();
    return;
  }
  doInstall(file);
}

void setup(){
  Serial.setRxBufferSize(8192);        // un bloc de 4 Ko envoye par l'ordinateur tient en entier
  Serial.begin(USB_BAUD);
  delay(150);
  Serial.println("\n[lanceur] demarrage, LANCEUR v" APP_VERSION);
  displayInit();                       // paysage 320x240
  ledInit();
  cfgLoad();
  displaySetBacklight(PALS[themeLoad()].backlight);
  sdInit();

  bool menuAsked = bootConsumeMenuRequest();
  bool app = bootAppAvailable();

  // Pourquoi demarre-t-on ?
  //  - redemarrage logiciel (une appli relance la carte)  -> relancer l'appli
  //  - bouton Reset / mise sous tension                    -> image, puis MENU
  //  - plantage (panic, chien de garde, baisse de tension) -> MENU direct
  esp_reset_reason_t why = esp_reset_reason();
  bool crash = why == ESP_RST_PANIC || why == ESP_RST_INT_WDT || why == ESP_RST_TASK_WDT ||
               why == ESP_RST_WDT || why == ESP_RST_BROWNOUT;
  bool hard = why != ESP_RST_SW && !crash;
  Serial.printf("[lanceur] cause du demarrage : %d (%s)\n", (int)why,
                crash ? "plantage -> menu" : hard ? "reset -> menu" : "logiciel");
  if (crash) menuAsked = true;
  // ICE INSTALLER : ouvrir le port USB redemarre la carte (Reset) ; la page envoie
  // "ICE HELLO" pendant quelques secondes : on l'attend un instant, puis menu direct
  if (why != ESP_RST_SW && usbWaitHello(1500)){
    Serial.println("[lanceur] ICE INSTALLER connecte par USB");
    menuAsked = true;
  }

  // image de demarrage (paysage) : on attend un toucher, avant tout rendu LVGL
  if (!menuAsked && app && sdSplashExists() && splashShow(sdSplashRows) && splashPrepare(sdSplashRows)){
    Serial.println("[lanceur] image affichee, en attente d'un toucher");
    int x = 160, y = 120;
    if (splashWaitTouch(x, y) == SPLASH_TAP){
      splashExplode(x, y);
      if (!hard) bootLaunchApp();      // apres Reset : l'explosion mene au menu
    }
    splashRelease();                   // libere ~55 Ko
    Serial.println("[lanceur] -> menu");
    menuAsked = true;                  // pas de compte a rebours : menu direct
  }

  // interface du lanceur : PAYSAGE 320x240, comme les applications
  // (pas de capteur d'orientation sur la carte ; displaySetPortrait() reste pret)
  luiInit();

  if (!menuAsked && app && !hard){
    mode = M_COUNTDOWN;
    luiShowCountdown(bootInstalledName());
    tStart = millis();
  } else {
    enterMenu();
  }
}

void loop(){
  displayTick();

  if (mode == M_COUNTDOWN){
    int left = LAUNCH_COUNTDOWN_S - (int)((millis() - tStart) / 1000);
    if (left != lastShown){ lastShown = left; luiCountdown(left < 0 ? 0 : left); }
    if (luiCountdownTouched() || usbLoop()){ enterMenu(); return; }
    if (left <= 0) bootLaunchApp();
    delay(5);
    return;
  }

  // ---- menu ----
  usbLoop();
  wifiStart();                            // apres une session USB commencee au demarrage
  ActType act; String arg;
  if (actTake(act, arg)){
    switch (act){
      case ACT_INSTALL:  bootSetStartTab(-1); doInstall(arg); break;
      case ACT_INSTALL_ONLY: bootSetStartTab(-1); doInstall(arg, false); break;
      case ACT_APP:      doApp(arg); break;
      case ACT_LAUNCH:   luiMessage("lancement..."); displayTick(); bootLaunchApp(); break;
      case ACT_REFRESH:  if (!sdOk()) sdInit(); luiRefreshStatus(); luiRefreshFiles(); break;
      case ACT_RESTART:  luiMessage("redemarrage..."); displayTick(); delay(1200); ESP.restart(); break;
      default: break;
    }
  }
  if (millis() - tRefresh > 3000){        // etat
    tRefresh = millis();
    luiRefreshStatus();
    luiRefreshBar();
  }
  static uint32_t tSd = 0;                // carte SD inseree apres le demarrage
  if (!sdOk() && millis() - tSd > 5000){
    tSd = millis();
    if (sdInit()) luiRefreshFiles();
  }
  delay(2);
}
