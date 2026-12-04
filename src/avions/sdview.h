// ============================================================================
//  sdview.h  —  Projection Web Mercator (echelle libre) et vue en cache sur la
//  carte SD : /avions/view.raw = la carte 320 x 240 deja dessinee, relue a
//  chaque image pour dessiner les avions par-dessus.
// ============================================================================
#pragma once
#include <Arduino.h>

bool sdviewInit();                        // carte SD (bus VSPI)
bool sdviewSdOk();

// projection : pixel global au zoom z (z peut etre fractionnaire)
double lonToPx(double lon, double z);
double latToPy(double lat, double z);
double metersPerPixel(double lat, double z);

bool sdviewRead(int y, int h, uint16_t* out);   // h lignes (320 px) a partir de y
void sdviewClose();                   // avant de reecrire /avions/view.raw
