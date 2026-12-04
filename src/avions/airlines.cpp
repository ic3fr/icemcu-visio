// ============================================================================
//  airlines.cpp
// ============================================================================
#include "airlines.h"
#include <string.h>
#include <ctype.h>

const char* airlineOf(const char* cs){
  // indicatif de ligne : 3 lettres puis un chiffre (AFR1234, EZY45AB)
  if (!cs || strlen(cs) < 4) return nullptr;
  for (int i = 0; i < 3; i++) if (!isalpha((unsigned char)cs[i])) return nullptr;
  if (!isdigit((unsigned char)cs[3])) return nullptr;
  char k[4] = { (char)toupper(cs[0]), (char)toupper(cs[1]), (char)toupper(cs[2]), 0 };
  int lo = 0, hi = AIRLINE_N - 1;
  while (lo <= hi){
    int m = (lo + hi) / 2, c = strcmp(k, AIRLINES[m].code);
    if (c == 0) return AIRLINES[m].name;
    if (c < 0) hi = m - 1; else lo = m + 1;
  }
  return nullptr;
}
