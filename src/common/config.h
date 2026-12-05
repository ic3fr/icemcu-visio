// ============================================================================
//  config.h  —  Valeurs PAR DEFAUT et reglages de compilation
//
//  Le WiFi et le lieu se reglent maintenant depuis le lanceur (page web
//  http://astro.local ou reseau "Astro-Setup") et sont enregistres en NVS.
//  Les valeurs ci-dessous ne servent que si rien n'a encore ete enregistre.
// ============================================================================
#pragma once

// ---- WiFi par defaut ---------------------------------------------------------
#if __has_include("secrets.h") && !defined(PUBLIC_BUILD)   // PUBLIC_BUILD : firmwares publies (scripts/make_public.py)
#include "secrets.h"                     // reglages prives, non publies (modele : secrets.example.h)
#endif
#ifndef DEFAULT_WIFI_SSID
#define DEFAULT_WIFI_SSID      ""
#endif
#ifndef DEFAULT_WIFI_PASSWORD
#define DEFAULT_WIFI_PASSWORD  ""
#endif

// ---- Lieu par defaut ---------------------------------------------------------
#define DEFAULT_LATITUDE    48.8566      // Paris - Nord positif
#define DEFAULT_LONGITUDE   2.3522       // Est = positif
#define DEFAULT_CITY        "Paris"

// ---- Fuseau horaire par defaut (chaine POSIX, heure d'ete automatique) --------
#define DEFAULT_TZ_POSIX    "CET-1CEST,M3.5.0,M10.5.0/3"
#define NTP_SERVER          "pool.ntp.org"

// ---- Meteo (Open-Meteo, gratuit, sans cle) ---------------------------------
#define WEATHER_REFRESH_MINUTES   15     // frequence de rafraichissement meteo

// ---- Retroeclairage ----------------------------------------------------------
#define BACKLIGHT_DAY_PCT    100         // themes vert / ambre / kaki
#define BACKLIGHT_NIGHT_PCT   25         // theme rouge (vision nocturne)

// ---- Lanceur -------------------------------------------------------------------
#define AP_SSID             "Astro-Setup"   // reseau cree pour la 1re configuration
#define MDNS_NAME           "astro"         // -> http://astro.local
#define LAUNCH_COUNTDOWN_S  3               // delai avant de lancer l'application
