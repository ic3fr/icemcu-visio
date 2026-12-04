# Astro / Weather Clock — NiceMCU-32S-DEV 2.8IPS

Afficheur tactile **météo + astronomie** pour la carte **NiceMCU-32S-DEV 2.8IPS**
(ESP32-D0WD, écran **ST7789** 240×320 IPS, tactile capacitif **CST816D**).

Interface en paysage, thème **phosphore vert** (jour) / **rouge** (nuit), 5 onglets :

- 🌤️ **Météo** (Open-Meteo) : température, ressenti, point de rosée, min/max,
  humidité, vent, rafales, direction, pression, nuages, visibilité, pluie, cumul,
  probabilité de pluie
- ☀️ **Soleil** : lever, coucher, midi solaire, durée du jour, hauteur, azimut,
  hauteur max, déclinaison, aubes/crépuscules civil, nautique et astronomique,
  UV (actuel et max), rayonnement global/direct/diffus (W/m²), ensoleillement,
  énergie reçue
- 🌙 **Lune** : **compte à rebours de la pleine lune** (à la seconde), phase,
  illumination, âge, distance, hauteur, azimut, lever/coucher, prochaines
  nouvelle lune et quartiers
- 🪐 **Planètes** Mercure → Neptune : hauteur, direction, lever/coucher, visibilité
- 🛰️ **Espace** (NOAA SWPC) : éruptions (R), tempêtes de radiations solaires (S),
  tempêtes géomagnétiques (G), indice Kp, vent solaire, Bz/Bt, flux 10.7 cm,
  probabilités du jour, chances d'aurores
- ⭐ **Observations du soir** : fenêtre de nuit noire, fenêtre sans Lune et gêne
  lunaire, nuages prévus pendant la nuit (verdict), planètes observables ce soir
  (plage, hauteur max, direction, meilleure heure), étoiles filantes (essaims
  actifs, pic, Lune au pic, prochain essaim)
- Onglets à **icônes** dessinées (Terre, Soleil, Lune, Saturne, fusée, étoile) :
  `scripts/gen_icons.py` régénère `src/icons.c`
- 🌑 **Mode nuit** tactile (bouton 👁 en haut à droite) : tout passe en rouge et
  le rétroéclairage baisse, pour préserver la vision nocturne
- Astronomie **calculée sur l'ESP32** (algorithme de Paul Schlyter) → **aucun
  internet requis** pour Soleil / Lune / planètes ; seule la météo utilise le WiFi.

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

## 6. Sources

- Brochage : [NiceMCU-01/NiceMCU-32S-DEV_2.8IPS](https://github.com/NiceMCU-01/NiceMCU-32S-DEV_2.8IPS)
- Port vérifié de référence : [Zelray/ESP32Marauder-NiceMCU](https://github.com/Zelray/ESP32Marauder-NiceMCU)
- Algorithme astro : [Paul Schlyter — *How to compute planetary positions*](http://stjarnhimlen.se/comp/ppcomp.html)
- Météo : [Open-Meteo API](https://open-meteo.com/)
