// ============================================================================
//  airlines.h  —  Compagnie d'un vol d'apres son indicatif (AFR1234 -> Air
//  France). Donnees : airlinedata.c (scripts/make_airlines.py, OpenFlights).
// ============================================================================
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

typedef struct { char code[4]; const char* name; } Airline;
extern const Airline AIRLINES[];
extern const int AIRLINE_N;

#ifdef __cplusplus
}
// nom de la compagnie, ou nullptr (vol prive, militaire, inconnu)
const char* airlineOf(const char* callsign);
#endif
