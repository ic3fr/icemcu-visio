# ICE-MCU-Visio — boot et applications pour la carte ESP32 NiceMCU-32S-DEV 2,8" IPS

**Installation en ligne : https://ic3fr.github.io/icemcu-visio/** (Chrome ou Edge, câble USB, Web Serial).

Collection de firmwares pour la carte **NiceMCU-32S-DEV 2,8" IPS** (ESP32-D0WD, écran **ST7789**
320×240 IPS, tactile capacitif **CST816D**, microSD, haut-parleur) :

- **ICE BOOT** : le programme de démarrage, avec un menu d'icônes ; il lance les applications rangées sur la carte microSD.
- **ASTRO** : horloge astronomique (météo, Soleil, Lune, planètes, ISS).
- **RADIO** : tableau de bord radioamateur (propagation HF/VHF, avions, ballons-sondes, ISS, activité solaire, alarmes).
- **AVIONS** : avions autour de chez soi en direct (ADS-B), alerte de proximité, suivi d'un vol.
- **SATELLITES** : satellites radioamateurs au-dessus de chez soi (ciel en direct, passages, Doppler).
- **AIS** : bateaux en direct (AISStream).
- **SCAN LAN** : appareils connectés au réseau local (ARP, noms mDNS/NetBIOS, ports ouverts).
- **FACETTE 3D** : formes 3D en facettes triangulaires (RGB, arc-en-ciel ou unie), éclairées en relief, avec morphing entre 12 formes.
- **VSISA** : identificateur de modes radio (78 signaux simulés : son, spectre et waterfall en direct, empreinte, fiche, son mystère), en 13 langues. Sons, spectres, textes et polices sont sur la carte SD, dossier `/vsisa` (voir plus bas).
- **MP3SP** : lecteur MP3 avec spectre (haut-parleur ou enceinte Bluetooth).
- **HORLOGE**, **SPECTRE**, **ANSPECTRE** (micro), **PIXEL 3D**, **VISAGE**, **WIFI BT**, **INFOSYS**.

Code : PlatformIO (Arduino ESP32), LVGL 8, TFT_eSPI. Chaque application est un environnement de
`platformio.ini` ; les firmwares publics sont produits par `scripts/make_public.py` dans `docs/firmwares/`.

---

## 1. Câblage (déjà intégré, pour info)

Broches confirmées depuis le fichier officiel
[`board_config.h`](https://github.com/NiceMCU-01/NiceMCU-32S-DEV_2.8IPS) du constructeur.
Si écran et tactile sont **soudés sur la carte**, tu n'as rien à câbler.

| Écran ST7789 | GPIO | | Tactile CST816D | GPIO |
|---|---|---|---|---|
| MOSI (SDA) | 13 | | SDA | 33 |
| SCLK | 14 | | SCL | 32 |
| CS | 15 | | INT | 36 |
| DC | 12 | | RST | 2 (partagé écran) |
| RST | 2 | | Adresse I²C | `0x15` |
| Rétroéclairage | 25 (actif-haut, vérifié) | | | |
| LED RVB (LED1) | R 4 / V 16 / B 17 (actif-bas, vérifié) | | | |
| microSD (SPI) | CS 5 / SCK 18 / MISO 19 / MOSI 23 (vérifié) | | | |

---

## 2. Configuration

Le WiFi et le lieu se règlent depuis le lanceur (réseau « Astro-Setup », page
http://astro.local) ou avec la page **ICE-MCU-Visio** (https://ic3fr.github.io/icemcu-visio/, fichier `docs/index.html`, dans Chrome).

Pour compiler avec un WiFi par défaut, copie **`src/common/secrets.example.h`**
en **`src/common/secrets.h`** et remplis-le (ce fichier n'est jamais publié) :

```c
#define DEFAULT_WIFI_SSID      "MON_RESEAU"
#define DEFAULT_WIFI_PASSWORD  "MON_MOT_DE_PASSE"
```

Lieu par défaut : Paris (`src/common/config.h`), remplacé par celui réglé dans le lanceur.

---

## 3. Compilation & flash

Avec **PlatformIO** (VS Code ou CLI) :

```bash
cd astro-weather-clock
pio run -t upload        # compile et flashe via USB
pio device monitor       # console série (115200)
```

PlatformIO télécharge tout seul TFT_eSPI, LVGL et ArduinoJson. La config de
l'écran est passée par `platformio.ini` (pas besoin de toucher `User_Setup.h`).

---

## 4. Réglages à ajuster si besoin

Ces valeurs dépendent du lot exact de ton panneau — à corriger dans
`platformio.ini` si l'affichage n'est pas bon :

| Symptôme | Correctif |
|---|---|
| Couleurs **délavées / inversées en luminosité** | passer `TFT_INVERSION_ON` → `TFT_INVERSION_OFF` |
| **Rouge et bleu permutés** | `TFT_RGB_ORDER=TFT_BGR` → `TFT_RGB` |
| Image **à l'envers / miroir** | changer `tft.setRotation(0)` dans `src/display.cpp` (essayer 0,1,2,3) |
| **Tactile décalé / axes inversés** | adapter le mapping dans `touch_cb()` (`src/display.cpp`) selon la rotation choisie |

> ⚠️ Le tactile et l'écran **partagent le reset (GPIO2)**. L'ordre d'init est géré
> pour ne pas effacer l'écran. Si le tactile ne répond pas, voir le commentaire
> dans `displayInit()`.

> ⚠️ `ledcSetup/ledcAttachPin` (rétroéclairage) = API **arduino-esp32 core 2.x**
> (celle de PlatformIO par défaut). Sur le core 3.x, remplacer par `ledcAttach()`.

---

## 5. Architecture du code

```
platformio.ini        config carte + libs + pins écran (TFT_eSPI)
include/lv_conf.h      config LVGL (couleur 16 bits, polices)
src/
  config.h             TES réglages (WiFi, lieu, fuseau)
  board_config.h       brochage NiceMCU-32S (confirmé)
  main.cpp             WiFi, NTP, orchestration (boucle)
  display.{h,cpp}      TFT_eSPI + LVGL + tactile CST816D + backlight PWM
  astro.{h,cpp}        éphémérides Schlyter (Soleil, Lune, planètes)
  weather.{h,cpp}      requête Open-Meteo + parsing JSON
  ui.{h,cpp}           interface LVGL : 3 onglets + barre + mode nuit
```

**Précision astro** : quelques minutes d'arc — parfait pour un afficheur.
Les heures de lever/coucher sont trouvées par balayage sur 24 h (pas de 10 min).

---

## 5 bis. VSISA : fichiers de la carte SD

L'application VSISA (`src/vsisa/`) ne contient que le programme : tout le reste est dans le
dossier **`/vsisa`** de la carte microSD (environ 60 Mo, 1 500 fichiers), produit par le dépôt
[ic3fr/VSISA](https://github.com/ic3fr/VSISA) avec les mêmes générateurs que la page web :

```bash
python3 src/mcu/build_sd.py          # dans le dépôt VSISA -> dist/sd/vsisa
```

Copier `dist/sd/vsisa` à la racine de la carte SD (lecteur de carte sur l'ordinateur), avec
`vsisa-1.0.bin` dans `/firmware`. Ou par le câble USB, avec le boot 2.4 ou plus (environ 17 min pour
60 Mo ; relancer la commande reprend où elle s'est arrêtée) :

```bash
python tools/ice-vsisa.py COM5 ../VSISA/dist/sd/vsisa docs/firmwares/vsisa-1.0.bin
```

| Dossier | Contenu |
|---|---|
| `sig/` | sons WAV (12 000 éch./s, 3 variantes par signal), empreinte et waterfall calculés d'avance (`.spc`), `index.json` |
| `lang/<langue>/` | interface, noms des signaux et fiches, dans les 13 langues |
| `font/` | polices lissées TFT_eSPI (latin, cyrillique, chinois, japonais) avec seulement les caractères utilisés |
| `web/` | la page complète |

Sur la carte : liste des signaux par groupe, écoute avec spectre et waterfall en direct (glisser
gauche/droite : empreinte), fiche, son mystère avec score, réglages (langue, haut-parleur,
Bluetooth, boucle, bruit ajouté, volume, mode nuit). Appui de 5 s : lanceur.

## 6. Sources

- Brochage : [NiceMCU-01/NiceMCU-32S-DEV_2.8IPS](https://github.com/NiceMCU-01/NiceMCU-32S-DEV_2.8IPS)
- Port vérifié de référence : [Zelray/ESP32Marauder-NiceMCU](https://github.com/Zelray/ESP32Marauder-NiceMCU)
- Algorithme astro : [Paul Schlyter — *How to compute planetary positions*](http://stjarnhimlen.se/comp/ppcomp.html)
- Météo : [Open-Meteo API](https://open-meteo.com/)
