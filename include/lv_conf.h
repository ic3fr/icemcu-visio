// ============================================================================
//  lv_conf.h  —  Config LVGL 8.3 (surcharges ; le reste prend les defauts)
// ============================================================================
#ifndef LV_CONF_H
#define LV_CONF_H
#include <stdint.h>

// ---- Couleur ---------------------------------------------------------------
#define LV_COLOR_DEPTH   16
// L'echange d'octets est fait par TFT_eSPI (pushColors(..., true)) -> 0 ici.
#define LV_COLOR_16_SWAP 0

// ---- Memoire ---------------------------------------------------------------
// Par defaut, LVGL alloue sur le tas de l'ESP32 (malloc). Une appli qui fait
// beaucoup de HTTPS (RADIO) peut lui donner sa propre reserve fixe
// (-D LV_MEM_CUSTOM=0 -D LV_MEM_SIZE=...) : les petits objets de l'ecran ne
// morcellent plus le tas, ou chaque connexion HTTPS a besoin d'un grand bloc.
#ifndef LV_MEM_CUSTOM
#define LV_MEM_CUSTOM 1
#endif
#if LV_MEM_CUSTOM == 0
// la reserve est prise par malloc au demarrage (lv_init), d'un seul tenant
#define LV_MEM_POOL_INCLUDE <stdlib.h>
#define LV_MEM_POOL_ALLOC   malloc
#endif

// ---- Tick : on appelle lv_tick_inc() nous-memes ----------------------------
#define LV_TICK_CUSTOM 0

// ---- DPI (ecran 2.8" 240x320) ----------------------------------------------
/* un doigt bouge un peu en touchant : il faut glisser 20 px avant qu'un toucher
 * devienne un defilement (defaut 10), sinon les petits boutons ne repondent pas */
#define LV_INDEV_DEF_SCROLL_LIMIT 20

#define LV_DPI_DEF 130

// ---- Polices ---------------------------------------------------------------
// Polices pixel sans lissage (texte) ; Montserrat sert de secours pour le
// degre et les symboles (WiFi, oeil).
#define LV_FONT_UNSCII_8      1
#define LV_FONT_UNSCII_16     1
#define LV_FONT_MONTSERRAT_12 1
#define LV_FONT_MONTSERRAT_16 1
// tailles supplementaires (galerie de polices ; non liees si inutilisees)
#define LV_FONT_MONTSERRAT_20 1
#define LV_FONT_MONTSERRAT_24 1
#define LV_FONT_MONTSERRAT_32 1
#define LV_FONT_MONTSERRAT_48 1
#define LV_FONT_DEFAULT &lv_font_montserrat_12

// ---- QR code (lanceur : rejoindre le reseau "Astro-Setup") --------------------
#define LV_USE_QRCODE 1

// ---- Themes / widgets : defauts LVGL (tabview, bar, btn, label actives) -----

#endif // LV_CONF_H
