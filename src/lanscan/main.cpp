// ============================================================================
//  SCAN LAN  —  le materiel connecte au reseau local (WiFi de la carte)
//
//  Liste deroulante (glisser le doigt) : adresse IP, icone du type d'appareil
//  probable, nom (mDNS / NetBIOS) et adresse MAC ; toucher une ligne : sa fiche, avec la recherche de ses ports
//  ouverts et le bouton $ (analyse de securite). SCAN : nouveau balayage.
//  ... (en haut a droite) : reglages. Appui long : retour au boot.
//  Rien n'est envoye sur Internet : tout se passe sur le reseau local.
// ============================================================================
#include <Arduino.h>
#include <TFT_eSPI.h>
#include <WiFi.h>
#include <Preferences.h>
#include "config.h"
#include "display.h"
#include "appconfig.h"
#include "theme.h"
#include "bootsel.h"
#include "gesture.h"
#include "version.h"
#include "dmenu.h"
#include "chime.h"
#include "lanscan.h"
#include "sdlog.h"

SET_LOOP_TASK_STACK_SIZE(16 * 1024);

static const int W = 320, H = 240, BH = 24, TOP_H = 24;
static const int LIST_Y0 = 48, ROW_H = 18;             // liste deroulante (glisser le doigt)

static TFT_eSPI* T;
static TFT_eSprite* spr;
static Palette P;
static uint8_t themeId;
static int oy = 0, scrollY = 0;
static bool menuOn = false, helpOn = false;
static bool autoOn = true, mdnsOn = true, nbOn = true, macOn = true, logOn = false;
static uint32_t selIp = 0;                              // fiche ouverte (0 : liste)

static LanHost all[LAN_MAX]; static int nAll = 0, nUp = 0;
static LanHost sel; static bool hasSel = false;
static bool auditOn = false; static LanAudit aud = {};   // page « securite » de la fiche
static int audScroll = 0, audMax = 0;
static char status[64] = "";
static int prog = -1;
static uint32_t gw = 0, self = 0, lastScan = 0;

static uint16_t c565(uint32_t h){ return T->color565((h >> 16) & 255, (h >> 8) & 255, h & 255); }
static bool col(){ return themeId == TH_COLOR; }
static bool present(const LanHost& h){ return !lastScan || h.lastSeen + 180000UL >= lastScan; }   // vu au dernier balayage
static int maxScroll(){ return max(0, nAll * ROW_H - (H - LIST_Y0)); }

static void text(const char* s, int x, int y, uint16_t c, int font = 1, uint8_t datum = TL_DATUM){
  if (y > oy + BH || y + 16 < oy) return;
  spr->setTextFont(font); spr->setTextSize(1); spr->setTextDatum(datum); spr->setTextColor(c, c);
  spr->drawString(s, x, y - oy);
}
static void box(int x, int y, int w, int h, uint16_t c){ spr->fillRect(x, y - oy, w, h, c); }
static void line(int x1, int y1, int x2, int y2, uint16_t c){ spr->drawLine(x1, y1 - oy, x2, y2 - oy, c); }
static void ipStr(uint32_t ip, char* b, size_t n){ IPAddress a(ip); snprintf(b, n, "%u.%u.%u.%u", a[0], a[1], a[2], a[3]); }
static void macStr(const uint8_t* m, char* b, size_t n){ snprintf(b, n, "%02x:%02x:%02x:%02x:%02x:%02x", m[0], m[1], m[2], m[3], m[4], m[5]); }

static uint16_t typeColor(LanType t){
  if (!col()) return c565(t == LT_ROUTER || t == LT_SELF ? P.accent : P.text);
  switch (t){
    case LT_SELF:    return c565(0x30D158);
    case LT_ROUTER:  return c565(0xFFD60A);
    case LT_PHONE:   return c565(0xFF9F0A);
    case LT_PC:      return c565(0xBF5AF2);
    case LT_CAMERA:  return c565(0xFF453A);
    case LT_SPEAKER: return c565(0x64D2FF);
    case LT_TV:      return c565(0x0A84FF);
    case LT_PRINTER: return c565(0xE5E5EA);
    case LT_HUB:     return c565(0x5AC8C8);
    case LT_IOT:     return c565(0x32D74B);
    default:         return c565(P.text);
  }
}

// icone du type d'appareil, 16 x 12 points (s = 1) ou 32 x 24 (s = 2), coin haut-gauche (x, y)
static void drawIcon(LanType t, int x, int y, uint16_t c, int s = 1){
  if (y > oy + BH || y + 12 * s < oy) return;
  uint16_t bg = c565(P.bg);
  y -= oy;
  auto R  = [&](int a, int b, int w, int h){ spr->drawRect(x + a * s, y + b * s, w * s, h * s, c); };
  auto FB = [&](int a, int b, int w, int h){ spr->fillRect(x + a * s, y + b * s, w * s, h * s, c); };
  auto RR = [&](int a, int b, int w, int h, int r){ spr->drawRoundRect(x + a * s, y + b * s, w * s, h * s, r * s, c); };
  auto FR = [&](int a, int b, int w, int h, int r, uint16_t k){ spr->fillRoundRect(x + a * s, y + b * s, w * s, h * s, r * s, k); };
  auto L  = [&](int a, int b, int e, int f){ spr->drawLine(x + a * s, y + b * s, x + e * s, y + f * s, c);
                                             if (s > 1) spr->drawLine(x + a * s + 1, y + b * s, x + e * s + 1, y + f * s, c); };
  auto C  = [&](int a, int b, int r, uint16_t k, bool fill){ if (fill) spr->fillCircle(x + a * s, y + b * s, r * s, k);
                                                             else spr->drawCircle(x + a * s, y + b * s, r * s, k); };
  switch (t){
    case LT_ROUTER:                                     // boitier + 2 antennes + voyants
      FR(1, 6, 14, 6, 2, c); L(4, 6, 2, 0); L(12, 6, 14, 0);
      C(5, 9, 0, bg, true); C(8, 9, 0, bg, true); C(11, 9, 0, bg, true);
      if (s > 1){ C(5, 9, 1, bg, true); C(8, 9, 1, bg, true); C(11, 9, 1, bg, true); }
      break;
    case LT_PHONE:                                      // telephone
      RR(4, 0, 8, 12, 2); FB(6, 1, 4, 1); C(8, 10, 0, c, true); if (s > 1) C(8, 10, 1, c, true);
      break;
    case LT_PC:                                         // ecran + pied
      R(1, 0, 14, 9); FB(3, 2, 10, 5); L(8, 9, 8, 11); L(4, 11, 12, 11);
      break;
    case LT_CAMERA:                                     // camera video
      FR(0, 3, 11, 8, 2, c); C(5, 7, 2, bg, true); C(5, 7, 1, c, true);
      spr->fillTriangle(x + 11 * s, y + 7 * s, x + 15 * s, y + 3 * s, x + 15 * s, y + 11 * s, c);
      break;
    case LT_SPEAKER:                                    // enceinte : 2 haut-parleurs
      RR(3, 0, 10, 12, 2); C(8, 8, 2, c, false); C(8, 3, 1, c, true);
      break;
    case LT_TV:                                         // televiseur
      R(0, 0, 16, 10); FB(2, 2, 12, 6); L(4, 10, 3, 12); L(12, 10, 13, 12);
      break;
    case LT_PRINTER:                                    // imprimante
      R(4, 0, 8, 4); FR(1, 4, 14, 5, 1, c); R(4, 9, 8, 3); C(12, 6, 0, bg, true);
      break;
    case LT_HUB:                                        // centre + 3 branches
      L(8, 6, 2, 2); L(8, 6, 14, 2); L(8, 6, 8, 11);
      C(8, 6, 2, c, true); C(2, 2, 1, c, true); C(14, 2, 1, c, true); C(8, 11, 1, c, true);
      break;
    case LT_IOT:                                        // puce avec pattes
    case LT_SELF:
      if (t == LT_SELF) FB(4, 2, 8, 8); else R(4, 2, 8, 8);
      for (int k = 3; k <= 9; k += 3){ L(1, k, 3, k); L(12, k, 14, k); }
      L(6, 0, 6, 1); L(10, 0, 10, 1); L(6, 10, 6, 11); L(10, 10, 10, 11);
      break;
    default:                                            // inconnu
      C(8, 6, 4, c, false); C(8, 6, 1, c, true);
      break;
  }
}

// petit logo WiFi : 3 arcs + point, vert si connecte
static void wifiIcon(int cx, int cy, uint16_t c){
  spr->fillCircle(cx, cy - oy, 1, c);                   // point
  for (int r = 3; r <= 9; r += 3)                       // arcs vers le haut
    for (int d = 220; d <= 320; d += 6){
      float a = d * 3.14159f / 180.0f;
      spr->drawPixel(cx + (int)roundf(r * cosf(a)), cy - oy + (int)roundf(r * sinf(a)), c);
    }
}
static void drawHeader(){
  uint16_t pan = c565(P.panel), acc = c565(P.accent), dim = c565(P.dim);
  box(0, 0, W, TOP_H, pan);
  line(0, TOP_H, W, TOP_H, c565(P.line));
  if (hasSel) text("< RETOUR", 6, 12, acc, 2, ML_DATUM);
  else {
    bool wifi = WiFi.status() == WL_CONNECTED;
    wifiIcon(14, 15, wifi ? c565(col() ? 0x30D158 : P.accent) : dim);
    text("SCAN LAN", 28, 12, acc, 2, ML_DATUM);
    if (logOn && sdlogReady()){ spr->fillCircle(132, 12 - oy, 3, c565(col() ? 0xFF453A : P.alert)); text("REC", 138, 12, dim, 1, ML_DATUM); }
  }
  char b[24];
  if (prog >= 0){ snprintf(b, sizeof(b), "%d %%", min(100, prog)); text(b, 160, 12, dim, 2, MC_DATUM); }
  else { snprintf(b, sizeof(b), "%d appareils", nUp); text(b, 156, 12, dim, 1, MC_DATUM); }
  uint16_t btn = c565(P.line);
  if (!hasSel){                                         // SCAN (grise pendant un balayage)
    spr->fillRoundRect(206, 3 - oy, 58, 19, 4, btn);
    text("SCAN", 235, 12, prog >= 0 ? dim : acc, 2, MC_DATUM);
  }
  spr->fillRoundRect(272, 3 - oy, 44, 19, 4, btn);      // ... : reglages
  for (int k = -1; k <= 1; k++) spr->fillCircle(294 + k * 9, 12 - oy, 2, acc);
  if (prog >= 0) box(0, TOP_H - 2, W * prog / 100, 2, acc);
}

static void drawList(){
  uint16_t acc = c565(P.accent), dim = c565(P.dim), txt = c565(P.text), bg = c565(P.bg);
  char b[80], ip[16];
  // lignes visibles (celles qui debordent en haut sont recouvertes par l'en-tete)
  int first = max(0, scrollY / ROW_H), last = min(nAll - 1, (scrollY + H - LIST_Y0) / ROW_H);
  for (int i = first; i <= last; i++){
    const LanHost& h = all[i];
    int y = LIST_Y0 + i * ROW_H - scrollY;
    if (y > oy + BH || y + ROW_H < oy) continue;
    bool up = present(h);
    LanType t = lanType(h, gw, self);
    uint16_t tc = up ? typeColor(t) : dim;
    IPAddress a(h.ip);
    snprintf(b, sizeof(b), ".%u", a[3]); text(b, 3, y + 5, tc);
    drawIcon(t, 30, y + 3, tc);
    char nm[40];
    strlcpy(nm, h.name[0] ? h.name : lanKind(h, gw, self), macOn ? 23 : sizeof(nm));
    text(nm, 52, y + 5, up ? (h.name[0] ? txt : dim) : dim);
    if (macOn){ char m[20]; macStr(h.mac, m, sizeof(m)); text(m, 196, y + 5, dim); }
    if (i < nAll - 1) line(30, y + ROW_H - 1, 310, y + ROW_H - 1, c565(P.line));
  }
  if (!nAll) text(status, 4, LIST_Y0 + 4, dim);
  // en-tete fixe de la liste
  box(0, TOP_H + 1, W, LIST_Y0 - TOP_H - 1, bg);
  ipStr(self, ip, sizeof(ip));
  IPAddress g(gw);
  if (prog >= 0 || !nAll) strlcpy(b, status, sizeof(b));
  else snprintf(b, sizeof(b), "carte %s  -  box .%u  -  %s", ip, g[3], WiFi.SSID().c_str());
  text(b, 4, TOP_H + 6, dim);
  text(macOn ? "IP   type  nom                     adresse MAC" : "IP   type  nom", 3, TOP_H + 19, acc);
  line(0, LIST_Y0 - 2, W, LIST_Y0 - 2, c565(P.line));
  // ascenseur
  int ms = maxScroll();
  if (ms > 0){
    int track = H - LIST_Y0 - 4, th = max(14, track * (H - LIST_Y0) / (nAll * ROW_H));
    int ty = LIST_Y0 + 2 + (track - th) * scrollY / ms;
    box(W - 3, ty, 3, th, acc);
  }
}

static void drawDetail(){
  uint16_t acc = c565(P.accent), dim = c565(P.dim), txt = c565(P.text);
  const LanHost& h = sel;
  LanType t = lanType(h, gw, self);
  char b[80], v[24];
  int y = TOP_H + 8;
  drawIcon(t, W - 44, y, typeColor(t), 2);
  text(h.name[0] ? h.name : "(sans nom)", 8, y + 2, acc, 2); y += 24;
  auto row = [&](const char* k, const char* val, uint16_t c){ text(k, 8, y, dim); text(val, 110, y, c); y += 14; };
  ipStr(h.ip, v, sizeof(v)); row("adresse IP", v, txt);
  macStr(h.mac, v, sizeof(v)); row("adresse MAC", v, txt);
  row("type probable", lanKind(h, gw, self), typeColor(t));
  const char* mk = lanMaker(h.mac);
  row("fabricant", mk ? mk : lanPrivateMac(h.mac) ? "adresse privee (aleatoire)" : "inconnu", txt);
  row("nom trouve par", h.nameSrc == 1 ? "mDNS / Bonjour" : h.nameSrc == 2 ? "NetBIOS (Windows)" : "-", txt);
  uint32_t ago = (millis() - h.lastSeen) / 1000;
  if (ago < 120) snprintf(b, sizeof(b), "il y a %lu s", (unsigned long)ago); else snprintf(b, sizeof(b), "il y a %lu min", (unsigned long)ago / 60);
  row("vu", b, present(h) ? txt : dim);
  y += 6;
  text("SERVICES / PORTS OUVERTS", 8, y, acc); y += 14;
  static const struct { uint16_t f; const char* n; } S[] = {
    {SV_WEB, "page web"}, {SV_SSH, "SSH"}, {SV_SMB, "partage de fichiers"}, {SV_PRINT, "impression"},
    {SV_CAST, "Chromecast"}, {SV_AIRPLAY, "AirPlay"}, {SV_CAMERA, "video (RTSP)"}, {SV_HOME, "domotique"},
    {SV_MQTT, "MQTT"}, {SV_APPLE, "Apple (iPhone/iPad)"}, {SV_ESP, "ESPHome / Arduino"}, {SV_PC, "bureau a distance / poste"},
    {SV_AUDIO, "audio (Spotify, Sonos...)"} };
  String s;
  for (auto& k : S) if (h.svc & k.f){ if (s.length()) s += ", "; s += k.n; }
  if (!s.length()) s = h.portsDone ? "aucun port courant ouvert" : "pas encore cherche";
  int p = 0;
  while (p < (int)s.length() && y < H - 34){
    int k = min((int)s.length() - p, 50);
    if (p + k < (int)s.length()){ int sp = s.lastIndexOf(' ', p + k); if (sp > p) k = sp - p; }
    text(s.substring(p, p + k).c_str(), 8, y, txt); y += 12; p += k; while (p < (int)s.length() && s[p] == ' ') p++;
  }
  bool busy = strstr(status, "ports de");
  if (busy) text(status, 8, H - 42, dim);
  spr->fillRoundRect(8, H - 30 - oy, 170, 24, 5, c565(P.line));
  text(busy ? "recherche..." : "CHERCHER LES PORTS", 93, H - 18, acc, 1, MC_DATUM);
  spr->fillRoundRect(W - 64, H - 30 - oy, 56, 24, 5, c565(P.line));     // $ : analyse de securite
  if (H - 30 < oy + BH && H - 6 > oy){                                    // « $ » en police 2, double taille
    spr->setTextFont(2); spr->setTextSize(2); spr->setTextDatum(MC_DATUM);
    uint16_t dc = c565(col() ? 0x30D158 : P.accent); spr->setTextColor(dc, dc);
    spr->drawString("$", W - 36, H - 17 - oy); spr->setTextSize(1);
  }
}

static uint16_t levelColor(uint8_t lv){
  if (!col()) return c565(lv >= AL_MED ? P.alert : lv == AL_LOW ? P.text : P.dim);
  return c565(lv == AL_HIGH ? 0xFF453A : lv == AL_MED ? 0xFF9F0A : lv == AL_LOW ? 0xFFD60A : 0x8E8E93);
}
static void drawAudit(){
  uint16_t acc = c565(P.accent), dim = c565(P.dim), txt = c565(P.text);
  const LanHost& h = sel;
  char b[64], v[16];
  ipStr(h.ip, v, sizeof(v));
  snprintf(b, sizeof(b), "$ SECURITE  %s", v);
  int y = TOP_H + 8;
  text(b, 8, y, acc, 2); y += 18;
  text(h.name[0] ? h.name : lanKind(h, gw, self), 8, y, dim); y += 14;
  bool mine = aud.ip == h.ip;
  if (!mine || aud.running || !aud.done){
    int pc = mine && aud.steps ? aud.step * 100 / aud.steps : 0;
    snprintf(b, sizeof(b), "analyse en cours... %d %%", pc);
    text(b, 8, y + 6, txt, 2);
    box(8, y + 28, (W - 16) * pc / 100, 4, acc);
    if (prog >= 0) text("(apres la fin du balayage)", 8, y + 40, dim);
    else if (strstr(status, "securite")) text(status, 8, y + 40, dim);
  } else {
    uint8_t w = aud.worst();
    const char* verdict = w == AL_HIGH ? "RISQUE : a corriger" : w == AL_MED ? "A SURVEILLER" :
                          w == AL_LOW ? "CORRECT, petits defauts" : "AUCUN PROBLEME EVIDENT";
    uint16_t vc = w <= AL_INFO ? c565(col() ? 0x30D158 : P.accent) : levelColor(w);
    spr->fillRoundRect(8, y - oy, W - 16, 22, 4, c565(P.line));
    text(verdict, W / 2, y + 11, vc, 2, MC_DATUM); y += 28;
    const int clipTop = y, clipBot = H - 46;             // zone defilante des constats
    int yy = clipTop - audScroll;
    if (!aud.n){
      if (yy >= clipTop - 12 && yy <= clipBot){ text("Aucun port a risque ni acces sans", 8, yy, txt); }
      yy += 12;
      if (yy >= clipTop - 12 && yy <= clipBot){ text("mot de passe trouve. Bon point.", 8, yy, txt); }
      yy += 12;
    }
    for (int i = 0; i < aud.n; i++){
      const char* ss = aud.it[i].txt; bool sub = ss[0] == ' ';
      uint16_t c = aud.it[i].level >= AL_LOW ? txt : dim;
      int pp = 0, len = strlen(ss); bool firstLine = true;
      while (pp < len){
        int k = min(len - pp, 44);
        if (pp + k < len){ int sp = k; while (sp > 12 && ss[pp + sp - 1] != ' ') sp--; if (sp > 12) k = sp; }
        if (yy >= clipTop - 12 && yy <= clipBot){
          if (firstLine && !sub) spr->fillCircle(13, yy + 3 - oy, 3, levelColor(aud.it[i].level));
          char ln[48]; int kk = 0; while (kk < k && ss[pp + kk]) { ln[kk] = ss[pp + kk]; kk++; } ln[kk] = 0;
          text(ln, sub ? 22 : 22, yy, c);
        }
        yy += 13; pp += k; while (pp < len && ss[pp] == ' ') pp++; firstLine = false;
      }
      yy += 2;
    }
    audMax = max(0, (yy + audScroll) - clipBot);          // de combien on peut encore descendre
    if (audMax > 0){                                      // mini-ascenseur
      int th = max(12, (clipBot - clipTop) * (clipBot - clipTop) / ((clipBot - clipTop) + audMax));
      int ty = clipTop + (clipBot - clipTop - th) * audScroll / audMax;
      box(W - 3, ty, 3, th, acc);
    }
  }
  text("Analyse simple et locale : elle ne remplace", 8, H - 40, dim);
  text("pas un audit complet.", 8, H - 30, dim);
  spr->fillRoundRect(W - 108, H - 30 - oy, 100, 24, 5, c565(P.line));
  text("RELANCER", W - 58, H - 18, acc, 1, MC_DATUM);
}

static void render(){
  uint16_t bg = c565(P.bg);
  for (oy = 0; oy < H; oy += BH){
    spr->fillSprite(bg);
    if (hasSel && auditOn) drawAudit(); else if (hasSel) drawDetail(); else drawList();
    drawHeader();
    spr->pushSprite(0, oy);
  }
}

// ---- journal sur carte SD ----
static void logScan(){
  if (!sdlogActive()) return;
  char b[100], ip[16], m[20];
  sdlogRaw("");
  snprintf(b, sizeof(b), "=== BALAYAGE : %d appareils presents (%d connus) ===", nUp, nAll); sdlogLine(b);
  for (int i = 0; i < nAll; i++){
    const LanHost& h = all[i]; ipStr(h.ip, ip, sizeof(ip)); macStr(h.mac, m, sizeof(m));
    snprintf(b, sizeof(b), "%-15s %-17s %-10s %s%s", ip, macOn ? m : "(MAC masquee)",
             lanKind(h, gw, self), h.name[0] ? h.name : "", present(h) ? "" : "  [absent]");
    sdlogRaw(b);
  }
}
static void logAuditResult(){
  if (!sdlogActive()) return;
  char b[110], ip[16]; ipStr(aud.ip, ip, sizeof(ip));
  const char* nm = sel.name[0] ? sel.name : lanKind(sel, gw, self);
  sdlogRaw("");
  snprintf(b, sizeof(b), "=== SECURITE %s (%s) ===", ip, nm); sdlogLine(b);
  static const char* LV[] = { "info  ", "faible", "MOYEN ", "ELEVE " };
  for (int i = 0; i < aud.n; i++){ snprintf(b, sizeof(b), "[%s] %s", LV[aud.it[i].level], aud.it[i].txt); sdlogRaw(b); }
  if (!aud.n) sdlogRaw("Aucun probleme evident.");
  Serial.printf("[lan] journal SD : analyse enregistree (%lu octets)\n", (unsigned long)sdlogSize());
}
static void maybeLog(){
  static uint32_t loggedScan = 0; static bool prevDone = false;
  if (sdlogActive() && prog < 0 && lastScan && lastScan != loggedScan){
    logScan(); loggedScan = lastScan;
    Serial.printf("[lan] journal SD : balayage enregistre (%lu octets)\n", (unsigned long)sdlogSize());
  }
  if (auditOn){ if (aud.done && !prevDone) logAuditResult(); prevDone = aud.done; } else prevDone = false;
}

static void gather(){
  if (!lanLock(200)) return;
  LanHost* L = lanList();
  nAll = min(lanCount(), LAN_MAX); nUp = 0; hasSel = false;
  gw = lanGateway(); self = lanSelf(); lastScan = lanLastScan();
  for (int i = 0; i < nAll; i++){
    all[i] = L[i];
    if (present(L[i])) nUp++;
    if (selIp && L[i].ip == selIp){ sel = L[i]; hasSel = true; }
  }
  strlcpy(status, lanStatus(), sizeof(status));
  prog = lanProgress();
  lanUnlock();
  if (selIp && !hasSel){ selIp = 0; auditOn = false; }
  if (auditOn) lanAuditGet(aud);
  scrollY = constrain(scrollY, 0, maxScroll());
}

// ---- reglages -------------------------------------------------------------------------------------
static DMenu menu = { "SCAN LAN v" APP_VERSION, 5,
                      { "Scan auto", "Noms mDNS", "Noms Windows", "Adresse MAC", "Journal SD" },
                      { true, true, true, true, false },
                      nullptr, 0, {}, 0, true };
static void savePrefs(){
  Preferences p; p.begin("lanscan", false);
  p.putBool("auto", autoOn); p.putBool("mdns", mdnsOn); p.putBool("nb", nbOn);
  p.putBool("mac", macOn); p.putBool("log", logOn); p.end();
  lanSetOptions(autoOn, mdnsOn, nbOn);
}
static void drawMenu(){
  menu.optOn[0] = autoOn; menu.optOn[1] = mdnsOn; menu.optOn[2] = nbOn; menu.optOn[3] = macOn; menu.optOn[4] = logOn;
  dmenuDraw(*T, menu);
}
static void drawHelp(){
  uint16_t bg = c565(P.bg), pan = c565(P.panel), txt = c565(P.text), dim = c565(P.dim), acc = c565(P.accent), ln = c565(P.line);
  T->fillScreen(bg);
  T->fillRect(0, 0, W, 30, pan); T->drawFastHLine(0, 30, W, ln);
  T->setTextDatum(ML_DATUM); T->setTextColor(acc, pan); T->drawString("AIDE", 8, 15, 2);
  T->fillRoundRect(252, 4, 62, 23, 4, ln); T->drawRoundRect(252, 4, 62, 23, 4, acc);
  T->setTextDatum(MC_DATUM); T->setTextColor(acc, ln); T->drawString("OK", 283, 16, 2);
  T->setTextDatum(TL_DATUM);
  static const char* L[] = {
    "La carte interroge chaque adresse de ton reseau WiFi",
    "(requetes ARP) : tout appareil allume repond, meme",
    "s'il ignore le ping. Rien ne sort sur Internet.",
    "",
    "Noms : annonces mDNS / Bonjour (AirPlay, Chromecast,",
    "imprimantes, Mac...) et NetBIOS (PC Windows, NAS).",
    "Adresse privee : telephone ou tablette qui change",
    "d'adresse MAC par discretion (iPhone, Android).",
    "",
    "Toucher une ligne : la fiche. CHERCHER LES PORTS :",
    "services ouverts ; $ : analyse de securite (liens,",
    "mots de passe par defaut, flux ouverts...).",
    "Glisser le doigt : defiler. ... en haut : reglages.",
    "Adresse MAC : affiche ou masque la colonne MAC.",
    "Journal SD : enregistre balayages et analyses dans",
    "/scanlan sur la carte (roulement sur 4 fichiers).",
  };
  for (int i = 0; i < (int)(sizeof(L) / sizeof(L[0])); i++){ T->setTextColor(L[i][0] ? txt : dim, bg); T->drawString(L[i], 6, 38 + i * 15, 1); }
}
static void openMenu(){ menuOn = true; drawMenu(); }
static void closeMenu(){ menuOn = false; themeId = themeLoad(); P = PALS[themeId]; displaySetBacklight(P.backlight); gather(); render(); }
static void menuTap(int x, int y){
  if (helpOn){ if (y < 34 && x >= 240){ helpOn = false; drawMenu(); } return; }
  int r = dmenuTap(menu, x, y);
  switch (r){
    case DM_CLOSE: closeMenu(); return;
    case DM_HELP:  helpOn = true; drawHelp(); return;
    case DM_NONE: return;
    default: {
      bool wasLog = logOn;
      autoOn = menu.optOn[0]; mdnsOn = menu.optOn[1]; nbOn = menu.optOn[2]; macOn = menu.optOn[3]; logOn = menu.optOn[4];
      savePrefs();
      if (logOn && !wasLog) sdlogBegin(true);            // active le journal (monte la SD, roulement)
    }
  }
  drawMenu();
}

static void tap(int x, int y){
  if (menuOn){ menuTap(x, y); return; }
  if (y < TOP_H + 4){
    if (x >= 268){ openMenu(); return; }
    if (!hasSel && x >= 200){ if (prog < 0) lanRescan(); }
    else if (hasSel && x < 110){ if (auditOn) auditOn = false; else selIp = 0; }
    gather(); render(); return;
  }
  if (hasSel && auditOn){
    if (y >= H - 34 && x >= W - 112){ lanAudit(selIp); audScroll = 0; delay(20); }
    gather(); render(); return;
  }
  if (hasSel){
    if (y >= H - 34 && x < 190 && prog < 0) lanProbePorts(selIp);
    else if (y >= H - 34 && x >= W - 70){
      lanAuditGet(aud);
      if (aud.ip != selIp || !aud.done) lanAudit(selIp);
      auditOn = true; audScroll = 0;
    }
    gather(); render(); return;
  }
  if (y < LIST_Y0) return;
  int i = (y - LIST_Y0 + scrollY) / ROW_H;
  if (i >= 0 && i < nAll){ selIp = all[i].ip; gather(); render(); }
}

void setup(){
  Serial.begin(921600);
  bootReturnToLauncherNext();
  bootClaimName("lanscan");
  chimePlay();
  cfgLoad();
  displayInit();
  T = &displayTft();
  themeId = themeLoad();
  P = PALS[themeId];
  displaySetBacklight(P.backlight);
  { Preferences p; p.begin("lanscan", true);
    autoOn = p.getBool("auto", true); mdnsOn = p.getBool("mdns", true); nbOn = p.getBool("nb", true);
    macOn = p.getBool("mac", true); logOn = p.getBool("log", false); p.end(); }
  spr = new TFT_eSprite(T);
  spr->setColorDepth(16);
  spr->createSprite(W, BH);
  T->fillScreen(c565(P.bg));
  T->setTextDatum(MC_DATUM);
  T->setTextColor(c565(P.accent), c565(P.bg));
  T->drawString("SCAN LAN v" APP_VERSION, W / 2, H / 2 - 14, 4);
  T->setTextColor(c565(P.dim), c565(P.bg));
  T->drawString("connexion WiFi...", W / 2, H / 2 + 14, 2);
  WiFi.mode(WIFI_STA);
  WiFi.begin(gCfg.ssid, gCfg.pass);
  uint32_t t0 = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - t0 < 12000) delay(50);
  WiFi.setSleep(false);
  lanSetOptions(autoOn, mdnsOn, nbOn);
  if (logOn) sdlogBegin(true);
  lanBegin();
  gather(); render();
  Serial.printf("[lan] SCAN LAN v" APP_VERSION " pret, WiFi %s, %u Ko libres\n",
                WiFi.status() == WL_CONNECTED ? "OK" : "absent", ESP.getFreeHeap() / 1024);
}

void loop(){
  static Gesture g;
  static uint32_t tDraw = 0, tWifi = 0;
  int x = 0, y = 0;
  bool down = displayTouchRead(x, y);
  g.delayTap = false;                                   // pas de double toucher : menu par le bouton ...
  // glisser le doigt sur la liste : defilement
  static int dragY0 = -1, off0 = 0; static bool dragging = false; static uint32_t tMove = 0;
  bool listDrag = down && !menuOn && !hasSel;
  bool audDrag  = down && !menuOn && hasSel && auditOn;
  if (listDrag || audDrag){
    if (dragY0 < 0){ dragY0 = y; off0 = audDrag ? audScroll : scrollY; dragging = false; }
    else if (!dragging && abs(y - dragY0) > 8 && dragY0 >= TOP_H + 4) dragging = true;
    if (dragging){
      if (audDrag){ int ns = constrain(off0 + (dragY0 - y), 0, audMax); if (ns != audScroll && millis() - tMove > 30){ audScroll = ns; render(); tMove = millis(); } }
      else { int ns = constrain(off0 + (dragY0 - y), 0, maxScroll()); if (ns != scrollY && millis() - tMove > 30){ scrollY = ns; render(); tMove = millis(); } }
    }
  } else if (!down){ dragY0 = -1; dragging = false; }
  switch (g.feed(down, x, y)){
    case GE_TAP:    tap(g.tapX, g.tapY); break;
    case GE_DOUBLE: tap(g.tapX, g.tapY); break;
    case GE_LONG:   bootOpenLauncherMenu(); break;
    default: break;
  }
  if (!dragging && millis() - tDraw > (prog >= 0 || (auditOn && !aud.done) ? 700u : 2000u)){
    tDraw = millis();
    gather();
    maybeLog();
    if (!menuOn) render();
  }
  if (WiFi.status() != WL_CONNECTED && millis() - tWifi > 15000){ tWifi = millis(); WiFi.reconnect(); }
  delay(15);
}
