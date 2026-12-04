// ============================================================================
//  bootsel.cpp
// ============================================================================
#include "bootsel.h"
#include <Preferences.h>
#include <esp_ota_ops.h>
#include <esp_partition.h>

static const esp_partition_t* factoryPart(){
  return esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_FACTORY, NULL);
}
static const esp_partition_t* appPart(){
  return esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_OTA_0, NULL);
}

bool bootHasLauncher(){ return factoryPart() != nullptr; }

bool bootIsLauncher(){
  const esp_partition_t* run = esp_ota_get_running_partition();
  return run && run->subtype == ESP_PARTITION_SUBTYPE_APP_FACTORY;
}

void bootReturnToLauncherNext(){
  const esp_partition_t* f = factoryPart();
  if (!f || bootIsLauncher()) return;
  esp_err_t e = esp_ota_set_boot_partition(f);
  Serial.printf("[boot] prochain demarrage -> lanceur (%s)\n", e == ESP_OK ? "ok" : esp_err_to_name(e));
}

void bootOpenLauncherMenu(){
  Preferences p;
  p.begin("boot", false);
  p.putBool("menu", true);
  p.end();
  bootReturnToLauncherNext();
  delay(100);
  esp_restart();
}

bool bootConsumeMenuRequest(){
  Preferences p;
  p.begin("boot", false);
  bool m = p.getBool("menu", false);
  if (m) p.putBool("menu", false);
  p.end();
  return m;
}

bool bootAppAvailable(){
  const esp_partition_t* a = appPart();
  if (!a) return false;
  esp_app_desc_t d;
  return esp_ota_get_partition_description(a, &d) == ESP_OK;
}

void bootLaunchApp(){
  const esp_partition_t* a = appPart();
  if (!a) return;
  esp_err_t e = esp_ota_set_boot_partition(a);
  Serial.printf("[boot] lancement de l'application (%s)\n", e == ESP_OK ? "ok" : esp_err_to_name(e));
  if (e != ESP_OK) return;
  delay(100);
  esp_restart();
}

String bootInstalledName(){
  Preferences p;
  p.begin("boot", false);
  String n = p.getString("fw", "");
  p.end();
  return n;
}

void bootSetInstalledName(const char* name){
  Preferences p;
  p.begin("boot", false);
  p.putString("fw", name);
  p.end();
}

void bootClaimName(const char* base){
  if (!bootHasLauncher()) return;
  String n = bootInstalledName();
  String low = n; low.toLowerCase();
  String b = base; b.toLowerCase();
  if (low.indexOf(b) >= 0) return;
  bootSetInstalledName((String(base) + " (USB)").c_str());
}

void bootSetStartTab(int tab){
  Preferences p;
  p.begin("boot", false);
  p.putChar("tab", (int8_t)tab);
  p.end();
}

int bootTakeStartTab(){
  Preferences p;
  p.begin("boot", false);
  int t = p.getChar("tab", -1);
  if (t >= 0) p.putChar("tab", -1);
  p.end();
  return t;
}
