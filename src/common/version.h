// ============================================================================
//  version.h  —  Version du firmware, definie par env dans platformio.ini :
//      build_flags = ${env.build_flags} -D APP_VERSION=\"1.0\"
//  Les fichiers distribues portent aussi la version : astro-1.0.bin, ...
// ============================================================================
#pragma once
#ifndef APP_VERSION
#define APP_VERSION "0.0"
#endif
