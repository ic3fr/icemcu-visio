// ============================================================================
//  state.cpp
// ============================================================================
#include "state.h"

static ActType sType = ACT_NONE;
static String  sArg;

void actPost(ActType t, const String& arg){
  // une installation ou un lancement en attente n'est pas ecrase par un simple rafraichissement
  if (t == ACT_REFRESH && sType != ACT_NONE) return;
  sType = t;
  sArg = arg;
}

bool actTake(ActType& t, String& arg){
  if (sType == ACT_NONE) return false;
  t = sType; arg = sArg;
  sType = ACT_NONE; sArg = "";
  return true;
}
