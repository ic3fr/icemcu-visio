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
static volatile uint32_t sAuditIp = 0;
static LanAudit sAudit = {};
void lanAudit(uint32_t ip){ if (!sAudit.running){ sAuditIp = ip; } }
void lanAuditGet(LanAudit& o){ if (lanLock(200)){ o = sAudit; lanUnlock(); } }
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

LanType lanType(const LanHost& h, uint32_t gw, uint32_t self){
  if (h.ip == self) return LT_SELF;
  if (h.ip == gw) return LT_ROUTER;
  uint16_t s = h.svc;
  const char* mk = lanMaker(h.mac);
  if (s & SV_PRINT) return LT_PRINTER;
  if (s & SV_CAMERA) return LT_CAMERA;
  if (s & SV_CAST) return LT_TV;
  if (s & (SV_AUDIO | SV_AIRPLAY)) return LT_SPEAKER;
  if (s & SV_APPLE) return LT_PHONE;
  if (s & (SV_HOME | SV_MQTT)) return LT_HUB;
  if ((mk && !strcmp(mk, "Espressif")) || (s & SV_ESP)) return LT_IOT;
  if (mk || (s & (SV_SMB | SV_PC | SV_SSH))) return LT_PC;
  if (lanPrivateMac(h.mac)) return LT_PHONE;
  if (s & SV_WEB) return LT_IOT;
  return LT_OTHER;
}
const char* lanKind(const LanHost& h, uint32_t gw, uint32_t self){
  const char* mk = lanMaker(h.mac);
  switch (lanType(h, gw, self)){
    case LT_SELF: return "cette carte";
    case LT_ROUTER: return "box / routeur";
    case LT_PRINTER: return "imprimante";
    case LT_CAMERA: return "camera";
    case LT_TV: return "TV / Chromecast";
    case LT_SPEAKER: return (h.svc & SV_AUDIO) ? "enceinte" : "enceinte / AirPlay";
    case LT_PHONE: return (h.svc & SV_APPLE) ? "iPhone / iPad" : "telephone / tablette";
    case LT_HUB: return "hub domotique";
    case LT_IOT: return (mk && !strcmp(mk, "Espressif")) ? "objet connecte (ESP)" : "objet connecte";
    case LT_PC: return mk ? "Raspberry Pi" : (h.svc & SV_SSH) && !(h.svc & SV_SMB) ? "serveur / Linux" : "ordinateur";
    default: return "appareil";
  }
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
    {"raop", SV_AUDIO}, {"ipp", SV_PRINT}, {"printer", SV_PRINT}, {"pdl-datastream", SV_PRINT}, {"smb", SV_SMB},
    {"hap", SV_HOME}, {"homekit", SV_HOME}, {"esphomelib", SV_ESP}, {"arduino", SV_ESP}, {"ssh", SV_SSH},
    {"companion-link", SV_APPLE}, {"spotify-connect", SV_AUDIO}, {"sonos", SV_AUDIO}, {"rtsp", SV_CAMERA},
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

// ---- analyse de securite --------------------------------------------------------------------------
// Uniquement des verifications simples et sans danger : port ouvert ou non, et pour quelques
// services, s'ils repondent sans mot de passe. Rien n'est modifie sur l'appareil.
static void auditAdd(uint8_t lv, const char* t){
  lanLock(portMAX_DELAY);
  if (sAudit.n < AUDIT_MAX){ sAudit.it[sAudit.n].level = lv; strlcpy(sAudit.it[sAudit.n].txt, t, sizeof(sAudit.it[0].txt)); sAudit.n++; }
  lanUnlock();
}
static bool tcpOpen(uint32_t ip, uint16_t port){ WiFiClient c; bool ok = c.connect(IPAddress(ip), port, 300); c.stop(); return ok; }
// envoie 'req' puis lit le debut de la reponse
static int tcpAsk(uint32_t ip, uint16_t port, const uint8_t* req, size_t n, char* out, size_t cap){
  WiFiClient c;
  if (!c.connect(IPAddress(ip), port, 400)) return -1;
  if (n) c.write(req, n);
  uint32_t t0 = millis(); size_t k = 0;
  while (millis() - t0 < 1200 && k < cap - 1){
    if (c.available()){ int b = c.read(); if (b < 0) break; out[k++] = (char)b; }
    else if (!c.connected()) break;
    else delay(5);
  }
  out[k] = 0; c.stop();
  return (int)k;
}
// --- petites aides pour l'analyse ---
static char sWork[640];                               // tampon de travail (hors pile de la tache)
// recherche insensible a la casse (strcasestr n'existe pas partout)
static const char* ciStr(const char* hay, const char* needle){
  size_t n = strlen(needle);
  for (; *hay; hay++) if (!strncasecmp(hay, needle, n)) return hay;
  return nullptr;
}
// copie 'src' en retirant les caracteres de controle (pour afficher une banniere)
static void cleanInto(char* dst, size_t cap, const char* src, int n){
  size_t k = 0;
  for (int i = 0; i < n && k < cap - 1; i++){ char ch = src[i]; if (ch >= 32 && ch < 127) dst[k++] = ch; else if (k && dst[k-1] != ' ') dst[k++] = ' '; }
  while (k && dst[k-1] == ' ') k--;
  dst[k] = 0;
}
// banniere : octets envoyes par le service a la connexion (lecture seule)
static int tcpBanner(uint32_t ip, uint16_t port, char* out, size_t cap){ return tcpAsk(ip, port, nullptr, 0, out, cap); }
// base64 (pour l'en-tete HTTP Basic)
static void b64(const char* in, char* out, size_t cap){
  static const char* T = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  size_t n = strlen(in), o = 0;
  for (size_t i = 0; i < n && o + 4 < cap; i += 3){
    uint32_t v = (uint8_t)in[i] << 16; int r = 1;
    if (i + 1 < n){ v |= (uint8_t)in[i+1] << 8; r++; }
    if (i + 2 < n){ v |= (uint8_t)in[i+2]; r++; }
    out[o++] = T[(v>>18)&63]; out[o++] = T[(v>>12)&63];
    out[o++] = r > 1 ? T[(v>>6)&63] : '='; out[o++] = r > 2 ? T[v&63] : '=';
  }
  out[o] = 0;
}
// GET / sur le port web ; renvoie le code HTTP (ou -1), remplit server/title ; auth : "user:pass" ou nullptr
static int httpGet(uint32_t ip, uint16_t port, const char* auth, char* server, size_t scap, char* title, size_t tcap){
  if (server) server[0] = 0; if (title) title[0] = 0;
  char req[160], ab[80];
  int rl = snprintf(req, sizeof(req), "GET / HTTP/1.0\r\nHost: %s\r\nUser-Agent: ICE-ScanLAN\r\nConnection: close\r\n",
                    IPAddress(ip).toString().c_str());
  if (auth){ char enc[64]; b64(auth, enc, sizeof(enc)); rl += snprintf(req + rl, sizeof(req) - rl, "Authorization: Basic %s\r\n", enc); }
  rl += snprintf(req + rl, sizeof(req) - rl, "\r\n");
  int got = tcpAsk(ip, port, (const uint8_t*)req, rl, sWork, sizeof(sWork));
  if (got <= 0) return -1;
  int code = 0; if (!strncmp(sWork, "HTTP/", 5)){ const char* sp = strchr(sWork, ' '); if (sp) code = atoi(sp + 1); }
  if (server){ const char* s = ciStr(sWork, "\nServer:"); if (s){ s += 8; while (*s == ' ') s++; const char* e = strpbrk(s, "\r\n"); cleanInto(server, scap, s, e ? (int)(e - s) : (int)strlen(s)); } }
  if (title){ const char* t = ciStr(sWork, "<title>"); if (t){ t += 7; const char* e = ciStr(t, "</title>"); cleanInto(title, tcap, t, e ? (int)(e - t) : 40); } }
  return code;
}

static void runAudit(uint32_t ip){
  lanLock(portMAX_DELAY);
  memset(&sAudit, 0, sizeof(sAudit)); sAudit.ip = ip; sAudit.running = true;
  lanUnlock();
  char ips[16]; strlcpy(ips, IPAddress(ip).toString().c_str(), sizeof(ips));
  char line[88], ban[96], server[48], title[48];
  sAudit.steps = 24;
  #define STEP(msg) do { sAudit.step++; snprintf(sStatus, sizeof(sStatus), "securite de %s : " msg, ips); } while (0)

  // --- adresse web : on donne le lien a ouvrir ---
  STEP("web...");
  bool http80 = tcpOpen(ip, 80), http8080 = tcpOpen(ip, 8080), https = tcpOpen(ip, 443);
  if (https){ snprintf(line, sizeof(line), "Page securisee : https://%s/", ips); auditAdd(AL_INFO, line); }
  if (http80 || http8080){
    uint16_t wp = http80 ? 80 : 8080;
    int code = httpGet(ip, wp, nullptr, server, sizeof(server), title, sizeof(title));
    if (wp == 80) snprintf(line, sizeof(line), "Page web : http://%s/  (non chiffree)", ips);
    else snprintf(line, sizeof(line), "Page web : http://%s:8080/  (non chiffree)", ips);
    auditAdd(https ? AL_LOW : AL_MED, line);
    if (title[0]){ snprintf(line, sizeof(line), "   titre : %s", title); auditAdd(AL_INFO, line); }
    if (server[0]){ snprintf(line, sizeof(line), "   serveur : %s", server); auditAdd(AL_INFO, line); }
    if (code == 401){
      // mot de passe demande : on essaie quelques identifiants par defaut tres connus
      STEP("mots de passe par defaut...");
      static const char* CRED[] = { "admin:admin", "admin:password", "admin:1234", "admin:", "root:root",
                                    "user:user", "admin:admin1234", "root:admin" };
      bool found = false;
      for (auto cr : CRED){
        int c2 = httpGet(ip, wp, cr, nullptr, 0, nullptr, 0);
        if (c2 == 200 || c2 == 301 || c2 == 302){
          snprintf(line, sizeof(line), "Identifiant par defaut ACCEPTE : %s", cr); auditAdd(AL_HIGH, line); found = true; break;
        }
        delay(30);
      }
      if (!found) auditAdd(AL_LOW, "Page web protegee (mot de passe non devine)");
    } else if (code == 200){
      snprintf(line, sizeof(line), "Page web ouverte SANS mot de passe (code %d)", code); auditAdd(AL_MED, line);
    }
  }

  // --- Telnet : identifiants en clair, banniere visible ---
  STEP("Telnet...");
  for (uint16_t tp : { (uint16_t)23, (uint16_t)2323 }){
    if (!tcpOpen(ip, tp)) continue;
    int n = tcpBanner(ip, tp, ban, sizeof(ban));
    snprintf(line, sizeof(line), "Telnet (%u) ouvert : identifiants circulent EN CLAIR", tp); auditAdd(AL_HIGH, line);
    if (n > 0){ char b[70]; cleanInto(b, sizeof(b), ban, n); if (b[0]){ snprintf(line, sizeof(line), "   invite : %s", b); auditAdd(AL_INFO, line); } }
  }

  // --- FTP : banniere + connexion anonyme ---
  STEP("FTP...");
  if (tcpOpen(ip, 21)){
    int n = tcpBanner(ip, 21, ban, sizeof(ban));
    char b[60]; cleanInto(b, sizeof(b), ban, n > 0 ? n : 0);
    snprintf(line, sizeof(line), "FTP (21) : mot de passe en clair"); auditAdd(AL_MED, line);
    if (b[0]){ snprintf(line, sizeof(line), "   %s", b); auditAdd(AL_INFO, line); }
    int c = tcpAsk(ip, 21, (const uint8_t*)"USER anonymous\r\n", 16, sWork, 64);
    if (c > 0 && (strstr(sWork, "331") || strstr(sWork, "230"))) auditAdd(AL_HIGH, "FTP : connexion ANONYME possible (anonymous)");
  }

  // --- SSH : version du logiciel (chiffre, mais a tenir a jour) ---
  STEP("SSH...");
  if (tcpOpen(ip, 22)){
    int n = tcpBanner(ip, 22, ban, sizeof(ban));
    char b[60]; cleanInto(b, sizeof(b), ban, n > 0 ? n : 0);
    if (b[0]) snprintf(line, sizeof(line), "SSH (22) chiffre : %s", b); else snprintf(line, sizeof(line), "SSH (22) chiffre : mot de passe solide ?");
    auditAdd(AL_INFO, line);
  }

  // --- camera : flux video RTSP ---
  STEP("video...");
  if (tcpOpen(ip, 554)){
    int rl = snprintf(sWork, sizeof(sWork), "DESCRIBE rtsp://%s/ RTSP/1.0\r\nCSeq: 1\r\n\r\n", ips);
    int got = tcpAsk(ip, 554, (const uint8_t*)sWork, rl, sWork, 96);
    if (got > 0 && strstr(sWork, " 200")){ snprintf(line, sizeof(line), "Video SANS mot de passe : rtsp://%s/", ips); auditAdd(AL_HIGH, line); }
    else if (got > 0 && strstr(sWork, " 401")) auditAdd(AL_INFO, "Camera video (RTSP) protegee par mot de passe");
    else { snprintf(line, sizeof(line), "Camera video ouverte : rtsp://%s/", ips); auditAdd(AL_LOW, line); }
  }

  // --- partages, bureau a distance, acces a risque ---
  STEP("partages...");
  static const struct { uint16_t p; uint8_t lv; const char* t; } RISK[] = {
    {5555,  AL_HIGH, "Debogage Android (ADB, 5555) ouvert"},
    {5900,  AL_HIGH, "VNC (5900) : ecran pilotable a distance"},
    {445,   AL_MED,  "Partage Windows SMB (445) accessible"},
    {139,   AL_MED,  "NetBIOS (139) : ancien partage Windows"},
    {3389,  AL_MED,  "Bureau a distance RDP (3389) ouvert"},
    {7547,  AL_MED,  "Gestion a distance operateur (TR-069, 7547)"},
    {3306,  AL_MED,  "Base MySQL (3306) exposee sur le reseau"},
    {5432,  AL_MED,  "Base PostgreSQL (5432) exposee"},
    {27017, AL_MED,  "Base MongoDB (27017) exposee"},
    {11211, AL_MED,  "Memcached (11211) expose"},
    {9100,  AL_LOW,  "Impression brute (9100) sans controle"},
    {49152, AL_LOW,  "UPnP (49152) : ouverture de ports auto"},
  };
  for (auto& r : RISK) if (tcpOpen(ip, r.p)) auditAdd(r.lv, r.t);

  // --- MQTT anonyme ---
  STEP("MQTT...");
  static const uint8_t MQ[] = { 0x10, 0x14, 0x00, 0x04, 'M', 'Q', 'T', 'T', 0x04, 0x02, 0x00, 0x1E,
                                0x00, 0x08, 'i', 'c', 'e', 's', 'c', 'a', 'n', '1' };
  int got = tcpAsk(ip, 1883, MQ, sizeof(MQ), sWork, 8);
  if (got >= 4 && (uint8_t)sWork[0] == 0x20 && sWork[3] == 0) auditAdd(AL_HIGH, "MQTT (1883) accepte SANS mot de passe");
  else if (got >= 0) auditAdd(AL_LOW, "MQTT (1883) ouvert, non chiffre");

  // --- Redis sans mot de passe ---
  STEP("Redis...");
  got = tcpAsk(ip, 6379, (const uint8_t*)"PING\r\n", 6, sWork, 16);
  if (got > 0 && strstr(sWork, "+PONG")) auditAdd(AL_HIGH, "Redis (6379) repond SANS mot de passe");
  else if (got >= 0) auditAdd(AL_MED, "Redis (6379) expose sur le reseau");

  // --- SNMP communaute "public" ---
  STEP("SNMP...");
  {
    static const uint8_t SN[] = { 0x30, 0x26, 0x02, 0x01, 0x00, 0x04, 0x06, 'p', 'u', 'b', 'l', 'i', 'c', 0xA0, 0x19,
      0x02, 0x01, 0x01, 0x02, 0x01, 0x00, 0x02, 0x01, 0x00, 0x30, 0x0E, 0x30, 0x0C, 0x06, 0x08,
      0x2B, 0x06, 0x01, 0x02, 0x01, 0x01, 0x01, 0x00, 0x05, 0x00 };
    WiFiUDP u;
    if (u.begin(40161)){
      u.beginPacket(IPAddress(ip), 161); u.write(SN, sizeof(SN)); u.endPacket();
      uint32_t t0 = millis(); bool rep = false;
      while (millis() - t0 < 800){ if (u.parsePacket() && u.remoteIP() == IPAddress(ip)){ rep = true; break; } delay(10); }
      u.stop();
      if (rep) auditAdd(AL_MED, "SNMP lisible avec la communaute \"public\"");
    }
  }

  // --- adresse MAC privee (bon point) ---
  lanLock(portMAX_DELAY);
  int i = findHost(ip);
  bool priv = i >= 0 && lanPrivateMac(sHosts[i].mac);
  const char* mk = i >= 0 ? lanMaker(sHosts[i].mac) : nullptr;
  lanUnlock();
  if (priv) auditAdd(AL_INFO, "Adresse MAC privee (aleatoire) : bonne discretion");
  if (mk){ snprintf(line, sizeof(line), "Fabricant (MAC) : %s", mk); auditAdd(AL_INFO, line); }

  #undef STEP
  lanLock(portMAX_DELAY);
  sAudit.step = sAudit.steps; sAudit.running = false; sAudit.done = true;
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
    if (sAuditIp){ uint32_t ip = sAuditIp; sAuditIp = 0; runAudit(ip); continue; }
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
