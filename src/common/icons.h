// ============================================================================
//  icons.h  —  Icones des onglets (24x24, masques alpha 8 bits)
//  Generees par scripts/gen_icons.py ; couleur appliquee au dessin.
// ============================================================================
#pragma once
#include <lvgl.h>

#ifdef __cplusplus
extern "C" {
#endif

extern const lv_img_dsc_t icon_gear;
extern const lv_img_dsc_t icon_earth;
extern const lv_img_dsc_t icon_sun;
extern const lv_img_dsc_t icon_moon;
extern const lv_img_dsc_t icon_saturn;
extern const lv_img_dsc_t icon_rocket;
extern const lv_img_dsc_t icon_star;
extern const lv_img_dsc_t icon_eye;         // 16x16 : visible a l'oeil nu
extern const lv_img_dsc_t icon_telescope;   // 16x16 : au telescope
// meteo (24x24) ; ciel degage = icon_sun / icon_moon
extern const lv_img_dsc_t icon_wx_cloud;
extern const lv_img_dsc_t icon_wx_sun_cloud;
extern const lv_img_dsc_t icon_wx_moon_cloud;
extern const lv_img_dsc_t icon_wx_fog;
extern const lv_img_dsc_t icon_wx_rain;
extern const lv_img_dsc_t icon_wx_snow;
extern const lv_img_dsc_t icon_wx_storm;
// radio (24x24)
extern const lv_img_dsc_t icon_plane;
extern const lv_img_dsc_t icon_antenna;
extern const lv_img_dsc_t icon_balloon;

#ifdef __cplusplus
}
#endif
