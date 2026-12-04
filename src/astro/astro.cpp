// ============================================================================
//  astro.cpp  —  Implementation Schlyter
//  Ref : http://stjarnhimlen.se/comp/ppcomp.html
// ============================================================================
#include "astro.h"
#include <math.h>

SunData  gSun;
MoonData gMoon;
SkyBody  gPlanets[PLANET_COUNT];

static double sLat = 48.8566;   // deg
static double sLon = 2.3522;    // deg (Est +)
static double sTz  = 1.0;       // heures (local - UTC)

static const double D2R = M_PI / 180.0;
static const double EPOCH_UNIX = 946598400.0;   // d = 0  <=>  1999-12-31 00:00 UTC

// --- trigonometrie en degres ------------------------------------------------
static inline double rev(double x){ x = fmod(x, 360.0); if (x < 0) x += 360.0; return x; }
static inline double sind(double x){ return sin(x * D2R); }
static inline double cosd(double x){ return cos(x * D2R); }
static inline double tand(double x){ return tan(x * D2R); }
static inline double asind(double x){ return asin(x) / D2R; }
static inline double acosd(double x){ return acos(x) / D2R; }
static inline double atan2d(double y, double x){ return atan2(y, x) / D2R; }

void astroInit(double latDeg, double lonDeg){ sLat = latDeg; sLon = lonDeg; }
void astroSetTzOffset(double hours){ sTz = hours; }

// --- numero du jour depuis 2000 Jan 0.0 -------------------------------------
static double dayNumber(int y, int mo, int d, double utHours){
  long D = 367L*y - (7*(y + (mo+9)/12))/4 + (275*mo)/9 + d - 730530L;
  return (double)D + utHours/24.0;
}

// --- Soleil -----------------------------------------------------------------
static void computeSun(double d, double& ra, double& dec,
                       double& sunLon, double& Lsun,
                       double& xs, double& ys){
  double ecl = 23.4393 - 3.563E-7 * d;
  double w = 282.9404 + 4.70935E-5 * d;
  double e = 0.016709 - 1.151E-9 * d;
  double M = rev(356.0470 + 0.9856002585 * d);
  double E = M + e*(180.0/M_PI)*sind(M)*(1.0 + e*cosd(M));
  double xv = cosd(E) - e;
  double yv = sqrt(1.0 - e*e) * sind(E);
  double v = atan2d(yv, xv);
  double r = sqrt(xv*xv + yv*yv);
  sunLon = rev(v + w);
  Lsun   = rev(w + M);
  xs = r*cosd(sunLon);
  ys = r*sind(sunLon);
  double xe = xs;
  double ye = ys*cosd(ecl);
  double ze = ys*sind(ecl);
  ra  = rev(atan2d(ye, xe));
  dec = atan2d(ze, sqrt(xe*xe + ye*ye));
}

// --- Elements orbitaux planetaires (a0 + a1*d) ------------------------------
struct Elem { double N0,N1, i0,i1, w0,w1, a0,a1, e0,e1, M0,M1; };
static const Elem ELEM[PLANET_COUNT] = {
  /*Mercury*/{ 48.3313,3.24587E-5,  7.0047,5.00E-8,  29.1241,1.01444E-5, 0.387098,0,       0.205635,5.59E-10,  168.6562,4.0923344368 },
  /*Venus  */{ 76.6799,2.46590E-5,  3.3946,2.75E-8,  54.8910,1.38374E-5, 0.723330,0,       0.006773,-1.302E-9, 48.0052, 1.6021302244 },
  /*Mars   */{ 49.5574,2.11081E-5,  1.8497,-1.78E-8, 286.5016,2.92961E-5,1.523688,0,       0.093405,2.516E-9,  18.6021, 0.5240207766 },
  /*Jupiter*/{100.4542,2.76854E-5,  1.3030,-1.557E-7,273.8777,1.64505E-5,5.20256,0,        0.048498,4.469E-9,  19.8950, 0.0830853001 },
  /*Saturn */{113.6634,2.38980E-5,  2.4886,-1.081E-7,339.3939,2.97661E-5,9.55475,0,        0.055546,-9.499E-9, 316.9670,0.0334442282 },
  /*Uranus */{ 74.0005,1.3978E-5,   0.7733,1.9E-8,   96.6612,3.0565E-5,  19.18171,-1.55E-8,0.047318,7.45E-9,   142.5905,0.011725806 },
  /*Neptune*/{131.7806,3.0173E-5,   1.7700,-2.55E-7, 272.8461,-6.027E-6, 30.05826,3.313E-8,0.008606,2.15E-9,   260.2471,0.005995147 },
};

static void computePlanet(int p, double d, double xs, double ys,
                          double& ra, double& dec){
  double ecl = 23.4393 - 3.563E-7 * d;
  const Elem& o = ELEM[p];
  double N = rev(o.N0 + o.N1*d);
  double i =      o.i0 + o.i1*d;
  double w = rev(o.w0 + o.w1*d);
  double a =      o.a0 + o.a1*d;
  double e =      o.e0 + o.e1*d;
  double M = rev(o.M0 + o.M1*d);
  double E = M + e*(180.0/M_PI)*sind(M)*(1.0 + e*cosd(M));
  E = E - (E - e*(180.0/M_PI)*sind(E) - M) / (1.0 - e*cosd(E));
  double xv = a*(cosd(E) - e);
  double yv = a*sqrt(1.0 - e*e)*sind(E);
  double v = atan2d(yv, xv);
  double r = sqrt(xv*xv + yv*yv);
  double xh = r*( cosd(N)*cosd(v+w) - sind(N)*sind(v+w)*cosd(i) );
  double yh = r*( sind(N)*cosd(v+w) + cosd(N)*sind(v+w)*cosd(i) );
  double zh = r*( sind(v+w)*sind(i) );
  double xg = xh + xs, yg = yh + ys, zg = zh;   // geocentrique
  double xe = xg;
  double ye = yg*cosd(ecl) - zg*sind(ecl);
  double ze = yg*sind(ecl) + zg*cosd(ecl);
  ra  = rev(atan2d(ye, xe));
  dec = atan2d(ze, sqrt(xe*xe + ye*ye));
}

// --- Lune (avec perturbations principales) ----------------------------------
// dist : distance geocentrique en rayons terrestres
static void computeMoon(double d, double sunLon, double Lsun, double sunM,
                        double& ra, double& dec, double& mLon, double& mLat,
                        double& dist){
  (void)sunLon;
  double ecl = 23.4393 - 3.563E-7 * d;
  double N = rev(125.1228 - 0.0529538083 * d);
  double i = 5.1454;
  double w = rev(318.0634 + 0.1643573223 * d);
  double a = 60.2666;
  double e = 0.054900;
  double M = rev(115.3654 + 13.0649929509 * d);
  double E = M + e*(180.0/M_PI)*sind(M)*(1.0 + e*cosd(M));
  E = E - (E - e*(180.0/M_PI)*sind(E) - M) / (1.0 - e*cosd(E));
  double xv = a*(cosd(E) - e);
  double yv = a*sqrt(1.0 - e*e)*sind(E);
  double v = atan2d(yv, xv);
  double r = sqrt(xv*xv + yv*yv);
  double xh = r*( cosd(N)*cosd(v+w) - sind(N)*sind(v+w)*cosd(i) );
  double yh = r*( sind(N)*cosd(v+w) + cosd(N)*sind(v+w)*cosd(i) );
  double zh = r*( sind(v+w)*sind(i) );
  double lon = atan2d(yh, xh);
  double lat = atan2d(zh, sqrt(xh*xh + yh*yh));

  double Ls = Lsun;
  double Lm = rev(N + w + M);
  double Dm = rev(Lm - Ls);
  double F  = rev(Lm - N);
  double Mm = M;
  double Ms = sunM;
  lon += -1.274*sind(Mm - 2*Dm)
       +  0.658*sind(2*Dm)
       -  0.186*sind(Ms)
       -  0.059*sind(2*Mm - 2*Dm)
       -  0.057*sind(Mm - 2*Dm + Ms)
       +  0.053*sind(Mm + 2*Dm)
       +  0.046*sind(2*Dm - Ms)
       +  0.041*sind(Mm - Ms)
       -  0.035*sind(Dm)
       -  0.031*sind(Mm + Ms)
       -  0.015*sind(2*F - 2*Dm)
       +  0.011*sind(Mm - 4*Dm);
  lat += -0.173*sind(F - 2*Dm)
       -  0.055*sind(Mm - F - 2*Dm)
       -  0.046*sind(Mm + F - 2*Dm)
       +  0.033*sind(F + 2*Dm)
       +  0.017*sind(2*Mm + F);
  r   += -0.58*cosd(Mm - 2*Dm) - 0.46*cosd(2*Dm);

  mLon = rev(lon);
  mLat = lat;
  dist = r;
  double xg = r*cosd(lon)*cosd(lat);
  double yg = r*sind(lon)*cosd(lat);
  double zg = r*sind(lat);
  double xe = xg;
  double ye = yg*cosd(ecl) - zg*sind(ecl);
  double ze = yg*sind(ecl) + zg*cosd(ecl);
  ra  = rev(atan2d(ye, xe));
  dec = atan2d(ze, sqrt(xe*xe + ye*ye));
}

// --- altitude/azimut ----------------------------------------------------------
static void altAz(double ra, double dec, double Lsun, double utHours,
                  double& alt, double& az){
  double gmst0 = rev(Lsun + 180.0) / 15.0;
  double lst = fmod(gmst0 + utHours + sLon/15.0, 24.0);
  if (lst < 0) lst += 24.0;
  double ha = rev(lst*15.0 - ra);
  if (ha > 180.0) ha -= 360.0;
  alt = asind( sind(sLat)*sind(dec) + cosd(sLat)*cosd(dec)*cosd(ha) );
  az  = rev( atan2d( sind(ha), cosd(ha)*sind(sLat) - tand(dec)*cosd(sLat) ) + 180.0 );
}

// altitude d'un corps a une heure UT donnee (kind 0=Soleil 1=Lune 2=planete)
static double altOf(int kind, int planetIdx, int y, int mo, int day, double ut){
  double d = dayNumber(y, mo, day, ut);
  double sunRa, sunDec, sunLon, Lsun, xs, ys;
  computeSun(d, sunRa, sunDec, sunLon, Lsun, xs, ys);
  double ra, dec, alt, az;
  if (kind == 0)      { ra = sunRa; dec = sunDec; }
  else if (kind == 1) {
    double sunM = rev(356.0470 + 0.9856002585 * d);
    double mLon, mLat, dist;
    computeMoon(d, sunLon, Lsun, sunM, ra, dec, mLon, mLat, dist);
  } else {
    computePlanet(planetIdx, d, xs, ys, ra, dec);
  }
  altAz(ra, dec, Lsun, ut, alt, az);
  return alt;
}

// scan sur 24 h UT (pas de 10 min) : premier passage montant / descendant
static void riseSet(int kind, int planetIdx, int y, int mo, int day,
                    double h0, double& riseL, double& setL){
  const double STEP = 1.0/6.0;
  riseL = -1; setL = -1;
  double prev = altOf(kind, planetIdx, y, mo, day, 0.0) - h0;
  for (double ut = STEP; ut <= 24.0001; ut += STEP) {
    double cur = altOf(kind, planetIdx, y, mo, day, ut) - h0;
    if (prev < 0 && cur >= 0 && riseL < 0) {
      double frac = prev / (prev - cur);
      riseL = fmod((ut - STEP) + frac*STEP + sTz + 24.0, 24.0);
    }
    if (prev >= 0 && cur < 0 && setL < 0) {
      double frac = prev / (prev - cur);
      setL = fmod((ut - STEP) + frac*STEP + sTz + 24.0, 24.0);
    }
    prev = cur;
  }
}

// prochain passage a la hauteur h0 apres ut0 (montant ou descendant), sur 24 h.
// Pas de 20 min + interpolation lineaire. Renvoie un instant UTC unix (0 si aucun).
static time_t nextCrossing(int kind, int planetIdx, int y, int mo, int day,
                           double ut0, double h0, bool rising){
  const double STEP = 1.0/3.0;
  double prev = altOf(kind, planetIdx, y, mo, day, ut0) - h0;
  for (int k = 1; k <= 72; k++){
    double ut  = ut0 + k*STEP;
    double cur = altOf(kind, planetIdx, y, mo, day, ut) - h0;
    bool hit = rising ? (prev < 0 && cur >= 0) : (prev >= 0 && cur < 0);
    if (hit){
      double utc = ut - STEP + STEP * prev / (prev - cur);
      return (time_t)(EPOCH_UNIX + dayNumber(y, mo, day, utc) * 86400.0);
    }
    prev = cur;
  }
  return 0;
}

static const char* moonPhaseFR(double age){
  if (age < 1.85)  return "Nouvelle lune";
  if (age < 5.54)  return "Premier croissant";
  if (age < 9.23)  return "Premier quartier";
  if (age < 12.92) return "Gibbeuse croissante";
  if (age < 16.61) return "Pleine lune";
  if (age < 20.30) return "Gibbeuse decroissante";
  if (age < 23.99) return "Dernier quartier";
  if (age < 27.68) return "Dernier croissant";
  return "Nouvelle lune";
}

// --- prochaines phases lunaires -------------------------------------------------
// angle de phase = longitude Lune - longitude Soleil (0 nouvelle, 180 pleine)
static double phaseAngle(double d){
  double sRa, sDec, sLon, Ls, xs, ys;
  computeSun(d, sRa, sDec, sLon, Ls, xs, ys);
  double sM = rev(356.0470 + 0.9856002585 * d);
  double ra, dec, mLon, mLat, dist;
  computeMoon(d, sLon, Ls, sM, ra, dec, mLon, mLat, dist);
  return rev(mLon - sLon);
}

static double phaseErr(double d, double target){      // dans (-180, 180]
  double a = phaseAngle(d) - target;
  return fmod(a + 540.0, 360.0) - 180.0;
}

// premier instant > d0 ou l'angle de phase atteint target (pas 6 h + dichotomie)
static time_t nextPhase(double d0, double target){
  const double STEP = 0.25;
  double prevD = d0, prev = phaseErr(d0, target);
  for (int k = 1; k <= 140; k++){                      // 35 jours max
    double d = d0 + k*STEP;
    double cur = phaseErr(d, target);
    if (prev < 0 && cur >= 0 && (cur - prev) < 90.0){
      double lo = prevD, hi = d;
      for (int n = 0; n < 20; n++){
        double mid = 0.5*(lo + hi);
        if (phaseErr(mid, target) < 0) lo = mid; else hi = mid;
      }
      return (time_t)(EPOCH_UNIX + hi*86400.0);
    }
    prev = cur; prevD = d;
  }
  return 0;
}

void astroCompute(int y, int mo, int day, double utHours, bool daily){
  double d = dayNumber(y, mo, day, utHours);
  double sunRa, sunDec, sunLon, Lsun, xs, ys;
  computeSun(d, sunRa, sunDec, sunLon, Lsun, xs, ys);
  double sunM = rev(356.0470 + 0.9856002585 * d);

  // ---- Soleil ----
  gSun.dec = sunDec;
  altAz(sunRa, sunDec, Lsun, utHours, gSun.alt, gSun.az);
  if (daily){
    riseSet(0, 0, y, mo, day, -0.833, gSun.riseLocal, gSun.setLocal);
    riseSet(0, 0, y, mo, day,  -6.0,  gSun.civDawn,  gSun.civDusk);
    riseSet(0, 0, y, mo, day, -12.0,  gSun.nauDawn,  gSun.nauDusk);
    riseSet(0, 0, y, mo, day, -18.0,  gSun.astDawn,  gSun.astDusk);
    if (gSun.riseLocal >= 0 && gSun.setLocal >= 0){
      double len = gSun.setLocal - gSun.riseLocal;
      if (len < 0) len += 24.0;
      gSun.dayLenH   = len;
      gSun.noonLocal = fmod(gSun.riseLocal + len/2.0, 24.0);
    } else {
      gSun.dayLenH = -1; gSun.noonLocal = -1;
    }
    gSun.maxAlt = 90.0 - fabs(sLat - sunDec);
    gSun.nextDawnT = nextCrossing(0, 0, y, mo, day, utHours, -6.0, true);
  }
  bool darkSky = gSun.alt < -6.0;   // apres le crepuscule civil

  // ---- Lune ----
  double mRa, mDec, mLon, mLat, mDist;
  computeMoon(d, sunLon, Lsun, sunM, mRa, mDec, mLon, mLat, mDist);
  altAz(mRa, mDec, Lsun, utHours, gMoon.alt, gMoon.az);
  double elong = acosd( cosd(sunLon - mLon) * cosd(mLat) );
  double FV = 180.0 - elong;
  gMoon.illumination = (1.0 + cosd(FV)) / 2.0;
  gMoon.ageDays = rev(mLon - sunLon) / 360.0 * 29.53059;
  gMoon.phaseFR = moonPhaseFR(gMoon.ageDays);
  gMoon.distanceKm = mDist * 6378.14;
  gMoon.aboveHorizon = gMoon.alt > 0.0;
  if (daily){
    riseSet(1, 0, y, mo, day, 0.125, gMoon.riseLocal, gMoon.setLocal);
    gMoon.nextNew    = nextPhase(d,   0.0);
    gMoon.nextFirstQ = nextPhase(d,  90.0);
    gMoon.nextFull   = nextPhase(d, 180.0);
    gMoon.nextLastQ  = nextPhase(d, 270.0);
  }

  // ---- Planetes ----
  static const char* NAMES[PLANET_COUNT] =
    {"Mercure","Venus","Mars","Jupiter","Saturne","Uranus","Neptune"};
  for (int p = 0; p < PLANET_COUNT; p++){
    SkyBody& b = gPlanets[p];
    computePlanet(p, d, xs, ys, b.ra, b.dec);
    altAz(b.ra, b.dec, Lsun, utHours, b.alt, b.az);
    b.name = NAMES[p];
    b.aboveHorizon = b.alt > 0.0;
    b.visibleNight = (b.alt > 3.0) && darkSky;
    if (daily){
      riseSet(2, p, y, mo, day, 0.0, b.riseLocal, b.setLocal);
      b.nextSetT = nextCrossing(2, p, y, mo, day, utHours, 0.0, false);
    }
  }
}

// ============================================================================
//  Nuit en cours / a venir : fenetres d'obscurite, sans Lune, planetes
// ============================================================================
NightData gNight;

void astroComputeNight(int y, int mo, int day, double utNow){
  const double STEP = 1.0/6.0;     // 10 min
  const int    NSTEP = 145;        // 24 h

  // minuit local "aujourd'hui" exprime en heures UT relatives a la date UT donnee
  double localMidUt = -sTz;
  if (utNow + sTz >= 24.0) localMidUt += 24.0;
  if (utNow + sTz <  0.0)  localMidUt -= 24.0;
  double localNowRel = utNow - localMidUt;
  // apres midi : la nuit qui vient ; avant midi : la nuit qui se termine
  double utStart = localMidUt + (localNowRel >= 12.0 ? 12.0 : -12.0);

  // 1) la nuit astronomique (soleil < -18) a-t-elle lieu ?
  double minSun = 90.0;
  for (int k = 0; k < NSTEP; k++){
    double ut = utStart + k*STEP;
    double d = dayNumber(y, mo, day, ut);
    double ra, dec, sl, Ls, xs, ys, alt, az;
    computeSun(d, ra, dec, sl, Ls, xs, ys);
    altAz(ra, dec, Ls, ut, alt, az);
    if (alt < minSun) minSun = alt;
  }
  NightData n;
  n.astroNight = minSun < -18.0;
  const double thr = n.astroNight ? -18.0 : -12.0;

  // 2) balayage complet
  bool   haveDark = false;
  int    darkCount = 0;
  int    mfRun = 0, mfBestRun = 0;
  double mfRunStart = 0, mfBestStart = 0;
  double fromRel[PLANET_COUNT], toRel[PLANET_COUNT], bestRel[PLANET_COUNT];

  for (int k = 0; k < NSTEP; k++){
    double ut  = utStart + k*STEP;
    double rel = ut - localMidUt;
    double d = dayNumber(y, mo, day, ut);
    double sRa, sDec, sl, Ls, xs, ys, sAlt, sAz;
    computeSun(d, sRa, sDec, sl, Ls, xs, ys);
    altAz(sRa, sDec, Ls, ut, sAlt, sAz);
    double sM = rev(356.0470 + 0.9856002585 * d);
    double mRa, mDec, mLon, mLat, mDist, mAlt, mAz;
    computeMoon(d, sl, Ls, sM, mRa, mDec, mLon, mLat, mDist);
    altAz(mRa, mDec, Ls, ut, mAlt, mAz);

    bool dark = sAlt < thr;
    if (dark){
      if (!haveDark){ n.darkStartRel = rel; haveDark = true; }
      n.darkEndRel = rel;
      darkCount++;
    }
    if (dark && mAlt < 0.0){
      if (mfRun == 0) mfRunStart = rel;
      mfRun++;
      if (mfRun > mfBestRun){ mfBestRun = mfRun; mfBestStart = mfRunStart; }
    } else mfRun = 0;

    if (sAlt < -6.0){                          // ciel assez sombre pour les planetes
      for (int p = 0; p < PLANET_COUNT; p++){
        double ra, dec, alt, az;
        computePlanet(p, d, xs, ys, ra, dec);
        altAz(ra, dec, Ls, ut, alt, az);
        if (alt <= 10.0) continue;
        PlanetNight& pn = n.planet[p];
        if (!pn.observable){ pn.observable = true; fromRel[p] = rel; }
        toRel[p] = rel;
        if (alt > pn.bestAlt){ pn.bestAlt = alt; pn.bestAz = az; bestRel[p] = rel; }
      }
    }
  }

  auto L = [](double rel){ return fmod(rel + 48.0, 24.0); };
  if (haveDark){
    n.darkStartL = L(n.darkStartRel);
    n.darkEndL   = L(n.darkEndRel);
    n.darkHours  = darkCount * STEP;
  }
  if (mfBestRun > 0){
    n.moonFreeStartL = L(mfBestStart);
    n.moonFreeEndL   = L(mfBestStart + (mfBestRun - 1) * STEP);
    n.moonFreeHours  = mfBestRun * STEP;
  }
  for (int p = 0; p < PLANET_COUNT; p++){
    PlanetNight& pn = n.planet[p];
    if (!pn.observable) continue;
    pn.fromL = L(fromRel[p]);
    pn.toL   = L(toRel[p]);
    pn.bestL = L(bestRel[p]);
  }
  n.valid = true;
  gNight = n;
}
