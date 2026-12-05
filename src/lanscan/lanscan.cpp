// ============================================================================
//  lanscan.cpp  —  voir lanscan.h
// ============================================================================
#include "lanscan.h"
#include <WiFi.h>
#include <WiFiUdp.h>
#include <ESPmDNS.h>
#include "lwip/etharp.h"
#include "lwip/tcpip.h"
#include "esp_netif.h"
#include "esp_netif_net_stack.h"

static SemaphoreHandle_t sLock;
static LanHost sHosts[LAN_MAX];
static int sN = 0;
static char sStatus[64] = "demarrage...";
static volatile int sProg = -1;
static volatile bool sWantScan = true;
static volatile uint32_t sProbeIp = 0;
static volatile bool sAuto = true, sMdns = true, sNetbios = true;
static uint32_t sGw = 0, sSelf = 0, sLast = 0;

bool lanLock(uint32_t waitMs){ return sLock && xSemaphoreTake(sLock, pdMS_TO_TICKS(waitMs)) == pdTRUE; }
void lanUnlock(){ xSemaphoreGive(sLock); }
int  lanCount(){ return sN; }
LanHost* lanList(){ return sHosts; }
const char* lanStatus(){ return sStatus; }
int  lanProgress(){ return sProg; }
uint32_t lanGateway(){ return sGw; }
uint32_t lanSelf(){ return sSelf; }
uint32_t lanLastScan(){ return sLast; }
void lanRescan(){ sWantScan = true; }
void lanProbePorts(uint32_t ip){ sProbeIp = ip; }
void lanSetOptions(bool a, bool m, bool n){ sAuto = a; sMdns = m; sNetbios = n; }

static uint32_t hostOrder(uint32_t netIp){ return lwip_ntohl(netIp); }
static uint32_t netOrder(uint32_t hostIp){ return lwip_htonl(hostIp); }

// ---- fabricants : quelques prefixes MAC bien connus --------------------------------------------
static const struct { uint8_t p[3]; const char* name; } MAKERS[] = {
  {{0x24,0x0A,0xC4},"Espressif"},{{0x30,0xAE,0xA4},"Espressif"},{{0x24,0x6F,0x28},"Espressif"},{{0xA4,0xCF,0x12},"Espressif"},
  {{0x3C,0x71,0xBF},"Espressif"},{{0x84,0xCC,0xA8},"Espressif"},{{0x8C,0xAA,0xB5},"Espressif"},{{0x7C,0x9E,0xBD},"Espressif"},
  {{0xC8,0xC9,0xA3},"Espressif"},{{0xEC,0xFA,0xBC},"Espressif"},{{0x98,0xF4,0xAB},"Espressif"},{{0x08,0x3A,0xF2},"Espressif"},
  {{0x10,0x52,0x1C},"Espressif"},{{0x94,0xB9,0x7E},"Espressif"},{{0x34,0x86,0x5D},"Espressif"},{{0x40,0xF5,0x20},"Espressif"},
  {{0x58,0xBF,0x25},"Espressif"},{{0x78,0xE3,0x6D},"Espressif"},{{0x30,0xC6,0xF7},"Espressif"},{{0xAC,0x67,0xB2},"Espressif"},
  {{0xE8,0xDB,0x84},"Espressif"},{{0xBC,0xDD,0xC2},"Espressif"},{{0x84,0xF3,0xEB},"Espressif"},{{0x5C,0xCF,0x7F},"Espressif"},
  {{0x60,0x01,0x94},"Espressif"},{{0x2C,0xF4,0x32},"Espressif"},{{0x48,0x3F,0xDA},"Espressif"},{{0xCC,0x50,0xE3},"Espressif"},
  {{0xDC,0x4F,0x22},"Espressif"},{{0x18,0xFE,0x34},"Espressif"},{{0xA0,0x20,0xA6},"Espressif"},{{0xB4,0xE6,0x2D},"Espressif"},
  {{0xB8,0x27,0xEB},"Raspberry Pi"},{{0xDC,0xA6,0x32},"Raspberry Pi"},{{0xE4,0x5F,0x01},"Raspberry Pi"},
  {{0xD8,0x3A,0xDD},"Raspberry Pi"},{{0x28,0xCD,0xC1},"Raspberry Pi"},{{0x2C,0xCF,0x67},"Raspberry Pi"},
};
const char* lanMaker(const uint8_t* m){
  for (auto& k : MAKERS) if (!memcmp(k.p, m, 3)) return k.name;
  return nullptr;
}
bool lanPrivateMac(const uint8_t* m){ return m[0] & 0x02; }   // bit « administree localement »

const char* lanKind(const LanHost& h, uint32_t gw, uint32_t self){
  if (h.ip == self) return "cette carte";
  if (h.ip == gw) return "box / routeur";
  uint16_t s = h.svc;
  if (s & SV_PRINT) return "imprimante";
  if (s & SV_CAST) return "TV / Chromecast";
  if (s & SV_AIRPLAY) return "AirPlay (Apple TV, enceinte)";
  if (s & SV_CAMERA) return "camera";
  if (s & SV_APPLE) return "iPhone / iPad";
  if (s & SV_HOME) return "domotique";
  const char* mk = lanMaker(h.mac);
  if (mk && !strcmp(mk, "Espressif")) return "module ESP (objet connecte)";
  if (mk) return "Raspberry Pi";
  if (s & SV_SMB) return "ordinateur / NAS";
  if (s & SV_PC) return "ordinateur";
  if (s & SV_SSH) return "serveur / Linux";
  if (s & SV_WEB) return "appareil avec page web";
  if (lanPrivateMac(h.mac)) return "telephone / tablette probable";
  return "appareil";
}

// ---- ARP : requetes et lecture de la table, dans la tache de la pile reseau -------------------
static const int BATCH = 8;                       // la table ARP de lwIP a 10 places
struct ArpJob {
  struct netif* nif; uint32_t ip[BATCH]; int n; bool find;
  uint8_t mac[BATCH][6]; bool ok[BATCH]; SemaphoreHandle_t done;
};
static void arpCb(void* p){
  ArpJob* j = (ArpJob*)p;
  for (int i = 0; i < j->n; i++){
    ip4_addr_t a; a.addr = j->ip[i];
    if (!j->find){ etharp_request(j->nif, &a); continue; }
    struct eth_addr* e = nullptr; const ip4_addr_t* r = nullptr;
    if (etharp_find_addr(j->nif, &a, &e, &r) >= 0 && e){ memcpy(j->mac[i], e->addr, 6); j->ok[i] = true; }
  }
  xSemaphoreGive(j->done);
}
static bool arpRun(ArpJob& j){
  if (tcpip_callback(arpCb, &j) != ERR_OK) return false;
  return xSemaphoreTake(j.done, pdMS_TO_TICKS(1000)) == pdTRUE;
}

static int findHost(uint32_t ip){ for (int i = 0; i < sN; i++) if (sHosts[i].ip == ip) return i; return -1; }
static void addHost(uint32_t ip, const uint8_t* mac){
  lanLock(portMAX_DELAY);
  int i = findHost(ip);
  if (i < 0 && sN < LAN_MAX){
    i = sN++;
    memset(&sHosts[i], 0, sizeof(LanHost));
    sHosts[i].ip = ip; sHosts[i].firstSeen = millis();
  }
  if (i >= 0){ memcpy(sHosts[i].mac, mac, 6); sHosts[i].lastSeen = millis(); }
  for (int a = 1; a < sN; a++){                    // tri par adresse
    LanHost t = sHosts[a]; int b = a;
    while (b > 0 && hostOrder(sHosts[b - 1].ip) > hostOrder(t.ip)){ sHosts[b] = sHosts[b - 1]; b--; }
    sHosts[b] = t;
  }
  lanUnlock();
}

static void arpSweep(struct netif* nif, uint32_t first, uint32_t last, int pass, int passes){
  static ArpJob j;
  if (!j.done) j.done = xSemaphoreCreateBinary();
  j.nif = nif;
  uint32_t total = last - first + 1;
  for (uint32_t h = first; h <= last; h += BATCH){
    j.n = 0;
    for (uint32_t k = h; k <= last && j.n < BATCH; k++){
      uint32_t ip = netOrder(k);
      if (ip == sSelf) continue;
      j.ip[j.n++] = ip;
    }
    if (!j.n) continue;
    j.find = false; arpRun(j);
    vTaskDelay(pdMS_TO_TICKS(pass ? 500 : 350));
    j.find = true; memset(j.ok, 0, sizeof(j.ok)); arpRun(j);
    for (int i = 0; i < j.n; i++) if (j.ok[i]) addHost(j.ip[i], j.mac[i]);
    sProg = (int)(((pass * total) + (h - first + BATCH)) * 70 / (total * passes));
    snprintf(sStatus, sizeof(sStatus), "balayage ARP %d %%  (%d trouves)", sProg * 100 / 70, sN);
  }
}

// ---- noms : mDNS (Bonjour) -----------------------------------------------------------------------
static void setName(uint32_t ip, const String& nm, uint8_t src, uint16_t svc){
  lanLock(portMAX_DELAY);
  int i = findHost(ip);
  if (i >= 0){
    if (nm.length() && (!sHosts[i].name[0] || src < sHosts[i].nameSrc || !sHosts[i].nameSrc)){
      String n = nm; if (n.endsWith(".local")) n.remove(n.length() - 6);
      strlcpy(sHosts[i].name, n.c_str(), sizeof(sHosts[i].name)); sHosts[i].nameSrc = src;
    }
    sHosts[i].svc |= svc;
  }
  lanUnlock();
}
static void mdnsNames(){
  static const struct { const char* s; uint16_t f; } SV[] = {
    {"workstation", SV_PC}, {"device-info", 0}, {"http", SV_WEB}, {"googlecast", SV_CAST}, {"airplay", SV_AIRPLAY},
    {"raop", SV_AIRPLAY}, {"ipp", SV_PRINT}, {"printer", SV_PRINT}, {"pdl-datastream", SV_PRINT}, {"smb", SV_SMB},
    {"hap", SV_HOME}, {"homekit", SV_HOME}, {"esphomelib", SV_ESP}, {"arduino", SV_ESP}, {"ssh", SV_SSH},
    {"companion-link", SV_APPLE}, {"spotify-connect", 0}, {"rtsp", SV_CAMERA},
  };
  int n = sizeof(SV) / sizeof(SV[0]);
  for (int k = 0; k < n; k++){
    sProg = 70 + k * 20 / n;
    snprintf(sStatus, sizeof(sStatus), "noms mDNS : %s...", SV[k].s);
    int r = MDNS.queryService(SV[k].s, "tcp");
    for (int i = 0; i < r; i++) setName((uint32_t)MDNS.IP(i), MDNS.hostname(i), 1, SV[k].f);
    if (sWantScan) return;
  }
}

// ---- noms : NetBIOS (PC Windows, NAS, Samba) ----------------------------------------------------
static void netbiosNames(){
  static const uint8_t Q[50] = {
    0x13, 0x37, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x20, 'C','K','A','A','A','A','A','A','A','A','A','A','A','A','A','A','A','A','A','A','A','A','A','A','A','A','A','A','A','A','A','A',
    0x00, 0x00, 0x21, 0x00, 0x01 };
  WiFiUDP u;
  if (!u.begin(13700)) return;
  lanLock(portMAX_DELAY);
  uint32_t ips[LAN_MAX]; int n = 0;
  for (int i = 0; i < sN; i++) if (!sHosts[i].name[0] && sHosts[i].ip != sSelf) ips[n++] = sHosts[i].ip;
  lanUnlock();
  for (int k = 0; k < n; k++){
    sProg = 90 + k * 10 / max(1, n);
    snprintf(sStatus, sizeof(sStatus), "noms NetBIOS %d / %d", k + 1, n);
    u.beginPacket(IPAddress(ips[k]), 137); u.write(Q, sizeof(Q)); u.endPacket();
    uint32_t t0 = millis();
    while (millis() - t0 < 250){
      int len = u.parsePacket();
      if (len <= 0){ delay(5); continue; }
      uint8_t b[300]; len = u.read(b, sizeof(b));
      if (len > 57 && b[56] > 0 && len >= 57 + 18){
        char nm[16]; memcpy(nm, b + 57, 15); nm[15] = 0;
        for (int c = 14; c >= 0 && nm[c] == ' '; c--) nm[c] = 0;
        setName((uint32_t)u.remoteIP(), String(nm), 2, SV_SMB);
      }
      break;
    }
    if (sWantScan) break;
  }
  u.stop();
}

// ---- ports ouverts d'un appareil -----------------------------------------------------------------
static void probePorts(uint32_t ip){
  static const struct { uint16_t p; uint16_t f; } P[] = {
    {80, SV_WEB}, {443, SV_WEB}, {8080, SV_WEB}, {22, SV_SSH}, {445, SV_SMB}, {139, SV_SMB}, {631, SV_PRINT},
    {9100, SV_PRINT}, {554, SV_CAMERA}, {8009, SV_CAST}, {7000, SV_AIRPLAY}, {62078, SV_APPLE}, {1883, SV_MQTT},
    {3389, SV_PC}, {5000, SV_WEB},
  };
  uint16_t found = 0;
  int n = sizeof(P) / sizeof(P[0]);
  for (int k = 0; k < n; k++){
    snprintf(sStatus, sizeof(sStatus), "ports de %s : %u...", IPAddress(ip).toString().c_str(), P[k].p);
    WiFiClient c;
    if (c.connect(IPAddress(ip), P[k].p, 250)){ found |= P[k].f; c.stop(); }
  }
  lanLock(portMAX_DELAY);
  int i = findHost(ip);
  if (i >= 0){ sHosts[i].svc |= found; sHosts[i].portsDone = true; }
  lanUnlock();
  snprintf(sStatus, sizeof(sStatus), "%d appareils", sN);
}

// ---- tache ----------------------------------------------------------------------------------------
static void task(void*){
  bool mdnsOk = false;
  for (;;){
    if (WiFi.status() != WL_CONNECTED){ snprintf(sStatus, sizeof(sStatus), "pas de WiFi"); vTaskDelay(pdMS_TO_TICKS(1000)); continue; }
    if (!mdnsOk) mdnsOk = MDNS.begin("ice-scanlan");
    if (sProbeIp){ uint32_t ip = sProbeIp; sProbeIp = 0; probePorts(ip); continue; }
    if (sAuto && sLast && millis() - sLast > 5UL * 60 * 1000) sWantScan = true;
    if (!sWantScan){ vTaskDelay(pdMS_TO_TICKS(200)); continue; }
    sWantScan = false;
    esp_netif_t* en = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    struct netif* nif = en ? (struct netif*)esp_netif_get_netif_impl(en) : nullptr;
    if (!nif){ snprintf(sStatus, sizeof(sStatus), "interface WiFi introuvable"); continue; }
    sSelf = (uint32_t)WiFi.localIP(); sGw = (uint32_t)WiFi.gatewayIP();
    uint32_t mask = hostOrder((uint32_t)WiFi.subnetMask());
    if (mask < 0xFFFFFF00) mask = 0xFFFFFF00;     // grand reseau : on balaie le /24 de la carte
    uint32_t net = hostOrder(sSelf) & mask, bc = net | ~mask;
    uint32_t t0 = millis();
    uint8_t me[6]; WiFi.macAddress(me); addHost(sSelf, me);
    for (int pass = 0; pass < 2 && !sWantScan; pass++) arpSweep(nif, net + 1, bc - 1, pass, 2);
    if (sMdns && mdnsOk && !sWantScan) mdnsNames();
    if (sNetbios && !sWantScan) netbiosNames();
    sProg = -1; sLast = millis();
    snprintf(sStatus, sizeof(sStatus), "%d appareils", sN);
    Serial.printf("[lan] balayage : %d appareils en %lu s, %u Ko libres\n", sN, (millis() - t0) / 1000, ESP.getFreeHeap() / 1024);
  }
}

void lanBegin(){
  sLock = xSemaphoreCreateMutex();
  xTaskCreatePinnedToCore(task, "lan", 8192, nullptr, 1, nullptr, 0);
}
