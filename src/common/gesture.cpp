// ============================================================================
//  gesture.cpp
// ============================================================================
#include "gesture.h"
#include <Preferences.h>

static const uint32_t TAP_MAX_MS = 500;      // duree max d'un toucher (ecran parfois lent a lire)
static const uint32_t GAP_MS     = 400;      // delai max entre les deux touchers
static const int      MOVE_PX    = 14;       // au-dela : glisser, pas toucher
static const int      NEAR_PX    = 50;       // les deux touchers au meme endroit

GestEvt Gesture::feed(bool down, int x, int y){
  uint32_t now = millis();
  if (down && !_down){                         // debut d'appui
    _down = true; _moved = false; _long = false;
    _t0 = now; _sx = x; _sy = y;
    return GE_NONE;
  }
  if (down){                                   // maintien
    if (abs(x - _sx) + abs(y - _sy) > MOVE_PX) _moved = true;
    if (!_moved && !_long && now - _t0 >= GESTURE_LONG_MS){ _long = true; _pending = false; return GE_LONG; }
    return GE_NONE;
  }
  if (_down){                                  // relachement
    _down = false;
    if (_long || _moved || now - _t0 > TAP_MAX_MS){ _pending = false; return GE_NONE; }
    if (_pending && now - _tRel < GAP_MS + TAP_MAX_MS &&
        abs(_sx - _px) + abs(_sy - _py) < NEAR_PX){
      _pending = false;
      tapX = _sx; tapY = _sy;
      return GE_DOUBLE;
    }
    _pending = true; _tRel = now; _px = _sx; _py = _sy;
    if (!delayTap){ tapX = _sx; tapY = _sy; return GE_TAP; }
    return GE_NONE;
  }
  if (_pending && now - _tRel > GAP_MS){       // pas de second toucher
    _pending = false;
    if (delayTap){ tapX = _px; tapY = _py; return GE_TAP; }
  }
  return GE_NONE;
}

bool panelLoad(){
  Preferences p;
  p.begin("ui", true);
  bool v = p.getBool("bar", false);
  p.end();
  return v;
}

void panelSave(bool visible){
  Preferences p;
  p.begin("ui", false);
  p.putBool("bar", visible);
  p.end();
}
