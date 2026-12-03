#include "c_includ.h"
/*
 * c_auto.c
 *
 * The game playing itself (CBZONE_DEMO in the environment): in place of the
 * stick and the fire button, a player that knows the rules. Every frame it
 * tries a handful of settings of the stick, each held for a second or two
 * of the game, against what is known:
 *
 *  - a salvo flies straight, 40 a frame, for 50 frames, and hits a tank
 *    it comes within the tank's size of; blocks stop salvos and tanks;
 *  - a tank fires only when it reckons a salvo fired now would hit where
 *    the player will be if he keeps speed and turn as they are, and it has
 *    one salvo at a time: so the way to live is to be moving across its
 *    line when it fires and to do something else at once, and the time to
 *    turn the gun on it is while its salvo is in the air;
 *  - missiles and copters come at the player and must be shot (they can be
 *    hit only when low); landers do no harm and are worth the most.
 *
 * The weights below were settled by playing some hundreds of games without
 * the screen (CBZONE_FB=file, -delay 0, CBZONE_SEED=n, CBZONE_STATS=1).
 */

#define HORIZON 45
#define MAXSPEED 10.0
#define MAXROT 0.030

static float wrap(a)
     float a;
{
  while (a > PI) a -= PI2;
  while (a < -PI) a += PI2;
  return a;
}

static float envf(name, def)
     char* name;
     float def;
{
  char* s = getenv(name);
  return s != NULL ? atof(s) : def;
}

/* would a salvo from (x, y) along azm hit g (moving as it is) before it dies or meets a block? */
static Bool wouldhit(o, x, y, azm, g, frames)
     Genericp o, g;
     float x, y, azm;
     int *frames;
{
  Genericp b;
  float sa = sin(azm), ca = cos(azm), gx = g->x, gy = g->y, gazm = g->azm;
  float gca, gsa, dx, dy, shrink = 0.8;
  int i;

  for (i=1; i<=50; i++) {
    x -= sa * 40.0;
    y += ca * 40.0;
    if (!(g->attr & IS_BLOCKED))
      gazm += g->rotate;
    gca = cos(gazm);
    gsa = sin(gazm);
    gx -= gsa * g->speed;
    gy += gca * g->speed;
    for (b=o+opt->bstart; b<o+opt->mobjects; b++)
      if (b->attr & IS_ALIVE && fabs(b->x - x) < b->criticalx &&
          fabs(b->y - y) < b->criticaly)
        return False;
    dx = x - gx;
    dy = y - gy;
    if (g->type & IS_LANDER) {
      if (dx*dx + dy*dy < g->criticalx * shrink) {
        *frames = i;
        return True;
      }
    }
    else if (fabs( dx * gca + dy * gsa) < g->criticalx * shrink &&
             fabs(-dx * gsa + dy * gca) < g->criticaly * shrink) {
      *frames = i;
      return g->type & (IS_MISSILE | IS_COPTER) ? g->z - 25.0 * i < 80.0 ||
        g->z < 80.0 : True;
    }
  }
  return False;
}

/* is this enemy one whose gun matters now: alive, no salvo of its own in the air */
static Bool armed(g)
     Genericp g;
{
  if (!(g->attr & IS_ALIVE) || !(g->type & (IS_TANK | IS_SUPER | IS_COPTER)))
    return False;
  return !(g->salvo->attr & STILL_THERE);
}

/* frames until this enemy could have a salvo on its way to us, at the earliest */
static float tfire(g, pl)
     Genericp g, pl;
{
  float t = 0, u, ge;

  if (g->salvo->attr & IS_ALIVE)
    t = 51 - g->salvo->ecount;
  else if (g->salvo->attr & STILL_THERE)
    t = 4;
  if (g->type & (IS_TANK | IS_SUPER)) {
    u = 51 - g->ecount;                 /* not at once when it is new */
    if (u > t) t = u;
    if (g->type & IS_SUPER) {
      u = 11 - g->fcount;
      if (u > t) t = u;
    }
    ge = fabs(wrap(atan2(-(pl->x - g->x), pl->y - g->y) - g->azm));
    u = (ge - 0.2) / 0.045;             /* its gun has to come round */
    if (u > t) t = u;
  }
  return t;
}

Bool autopilot(o, position, key)
     Genericp o;
     int* position;
     char* key;
{
  static Bool init = True, pressed = False;
  static float w_lat, w_aim, w_block, w_margin, w_far, w_keep, w_run, w_slack, w_off, w_near, w_mfire;
  static int lastbest = -1, seen = 0;
  static Bool wasalive = False, lastblocked = False;
  static Genericp lastowner = NULL;
  static float lastrange = 0;
  static float cs[11][2] = {
    {0, 0}, {1, 0}, {-1, 0}, {0, 1}, {0, -1},
    {0.7071, 0.7071}, {0.7071, -0.7071}, {-0.7071, 0.7071}, {-0.7071, -0.7071},
    {0, 0}, {0, 0}};                    /* the last two: turn onto the target, driving or backing */
  Genericp pl = o, g, target = NULL, s;
  float best = -1e30, score, x, y, azm, ca, sa, sp, rot, dx, dy, d, e, tb;
  float px, py, lat, gx, gy, mind, m, aim, r;
  int c, t, nc = 9, bestc = 0, frames, threat = 0;
  Bool fire = False, anyarmed = False, attack = True;
  Genericp gun = NULL;
  float tkill, off;

  if (init) {
    init = False;
    w_lat = envf("CBZ_LAT", 3.0);
    w_aim = envf("CBZ_AIM", 60.0);
    w_block = envf("CBZ_BLOCK", 200.0);
    w_margin = envf("CBZ_MARGIN", 30.0);
    w_far = envf("CBZ_FAR", 0.02);
    w_keep = envf("CBZ_KEEP", 5.0);
    w_run = envf("CBZ_RUN", 1.0);
    w_slack = envf("CBZ_SLACK", 3.0);
    w_off = envf("CBZ_OFF", 0.65);
    w_near = envf("CBZ_NEAR", 900.0);
    w_mfire = envf("CBZ_MFIRE", 1.0);
  }
  if (pressed) {                        /* let the button go */
    pressed = False;
    *key = 'A';
    return True;
  }
  if (!(pl->attr & IS_ALIVE)) {
    if (wasalive && getenv("CBZ_LOG")) {        /* what was it? */
      char* why = "?";
      for (g=o+opt->estart; g<o+opt->lstart; g++)
        if (g->type & IS_MISSILE && g->range < 250) why = "missile";
        else if (g->type & IS_COPTER && g->range < 250) why = "copter rammed";
      if (why[0] == '?')
        for (g=o+opt->estart; g<o+opt->lstart; g++)
          if (g->attr & (IS_ALIVE | IS_EXPLODING) && g->salvo != NULL && !(g->salvo->attr & IS_ALIVE) && lastowner == g)
            why = g->type & IS_COPTER ? "copter salvo" : g->type & IS_SUPER ? "super salvo" : "tank salvo";
      fprintf(stderr, "died: %s%s, salvo seen %d frames, last choice %d, range of owner %.0f\n", why,
              lastblocked ? " (blocked)" : "", seen, lastbest, lastrange);
    }
    wasalive = False;
    return False;
  }
  wasalive = True;
  lastblocked = (pl->attr & IS_BLOCKED) != 0;
  {
    Bool any = False;
    for (g=o+opt->sstart; g<o+opt->bstart; g++)
      if (g->attr & IS_ALIVE && g->salvo != pl) {
        any = True;
        lastowner = g->salvo;
        lastrange = g->salvo->range;
      }
    seen = any ? seen + 1 : 0;
  }

  /* whom to shoot: what flies at us first, then the nearest tank, then a lander */
  tb = 1e30;
  for (g=o+opt->estart; g<o+opt->sstart; g++)
    if (g->attr & IS_ALIVE) {
      d = g->range;
      if (g->type & (IS_MISSILE | IS_COPTER)) d -= 100000.0;
      else if (g->type & IS_LANDER) d += 3000.0;
      if (d < tb) {
        tb = d;
        target = g;
      }
      if (armed(g) && g->range < 2100.0)
        anyarmed = True;
    }

  /* fire when it would hit */
  s = NULL;
  for (c=0; c<opt->msalvos; c++)
    if (!(pl->salvo[c].attr & STILL_THERE)) {
      s = pl->salvo+c;
      break;
    }
  if (s != NULL)
    for (g=o+opt->estart; g<o+opt->sstart && !fire; g++)
      if (g->attr & IS_ALIVE && wouldhit(o, pl->x, pl->y, pl->azm, g, &frames))
        fire = True;

  if (target != NULL) {                 /* the two that turn onto the target */
    e = wrap(atan2(-(target->x - pl->x), target->y - pl->y) - pl->azm);
    /* lead it by its own motion over the salvo's flight */
    t = target->range / 40.0 + 1;
    gx = target->x - sin(target->azm) * target->speed * t;
    gy = target->y + cos(target->azm) * target->speed * t;
    e = wrap(atan2(-(gx - pl->x), gy - pl->y) - pl->azm);
    r = e / MAXROT;
    if (r > 1) r = 1;
    if (r < -1) r = -1;
    cs[9][1] = cs[10][1] = r;
    cs[9][0] = sqrt(1 - r*r);
    cs[10][0] = -sqrt(1 - r*r);
    nc = 11;
  }

  for (c=0; c<nc; c++) {
    sp = cs[c][0] * MAXSPEED;
    rot = cs[c][1] * MAXROT;
    x = pl->x; y = pl->y; azm = pl->azm;
    score = 0;
    mind = 1e30;
    for (t=1; t<=HORIZON; t++) {
      azm += rot;
      ca = cos(azm);
      sa = sin(azm);
      x -= sa * sp;
      y += ca * sp;
      /* salvos in the air */
      for (g=o+opt->sstart; g<o+opt->bstart; g++)
        if (g->attr & IS_ALIVE && g->salvo != pl && g->ecount + t <= 51) {
          gx = g->x - sin(g->azm) * g->speed * t;
          gy = g->y + cos(g->azm) * g->speed * t;
          dx = gx - x;
          dy = gy - y;
          m = w_margin;
          if (dx*dx + dy*dy < (100 + m) * (100 + m) &&
              fabs(dx * ca + dy * sa) < 45 + m &&
              fabs(-dx * sa + dy * ca) < 70 + m)
            score -= 100000.0 - 1000.0 * t;
        }
      /* what rams */
      for (g=o+opt->estart; g<o+opt->lstart; g++)
        if (g->attr & IS_ALIVE && g->type & (IS_MISSILE | IS_COPTER)) {
          gx = g->x - sin(g->azm) * g->speed * t;
          gy = g->y + cos(g->azm) * g->speed * t;
          dx = gx - x;
          dy = gy - y;
          if (dx*dx + dy*dy < 150.0 * 150.0 && g->type & IS_MISSILE)
            score -= 20000.0 - 300.0 * t;
        }
      /* blocks and tanks in the way (a blocked tank cannot turn) */
      if (t <= 20) {
        for (g=o+opt->bstart; g<o+opt->mobjects; g++)
          if (g->attr & IS_ALIVE) {
            dx = g->x - x;
            dy = g->y - y;
            if (dx*dx + dy*dy < 140.0 * 140.0)
              score -= w_block;
          }
        for (g=o+opt->estart; g<o+opt->lstart; g++)
          if (g->attr & IS_ALIVE && g->type & (IS_TANK | IS_SUPER)) {
            dx = g->x - x;
            dy = g->y - y;
            if (dx*dx + dy*dy < 160.0 * 160.0)
              score -= w_block;
          }
      }
    }
    /* guns that may fire: be moving across their line, and not near */
    for (g=o+opt->estart; g<o+opt->lstart; g++)
      if (armed(g) && g->range < 2100.0) {
        dx = pl->x - g->x;
        dy = pl->y - g->y;
        d = sqrt(dx*dx + dy*dy) + 1;
        /* our velocity across the line from it to us, at the start of this choice */
        px = -sin(pl->azm + rot) * sp;
        py = cos(pl->azm + rot) * sp;
        lat = fabs(px * dy - py * dx) / d;
        score += w_lat * lat * 10;
        score += w_far * (sqrt((x - g->x)*(x - g->x) + (y - g->y)*(y - g->y)) - d) * w_run;
        threat++;
      }
    /* nothing can fire at us: bring the gun round */
    if (target != NULL) {
      /* where the gun points after a third of the horizon of this choice */
      azm = pl->azm + rot * 15;
      x = pl->x - sin(pl->azm) * sp * 15;
      y = pl->y + cos(pl->azm) * sp * 15;
      e = wrap(atan2(-(target->x - x), target->y - y) - azm);
      aim = -fabs(e) * w_aim;
      if (anyarmed && !(target->type & (IS_MISSILE | IS_COPTER)))
        aim *= 0.15;
      score += aim;
    }
    if (c == lastbest)
      score += w_keep;
    if (score > best) {
      best = score;
      bestc = c;
    }
  }
  lastbest = bestc;
  sp = cs[bestc][0] * MAXSPEED;
  rot = cs[bestc][1] * MAXROT;
  position[1] = 355 - (int) (sp / 0.03);        /* as joystick() reads them, low sensitivity */
  position[0] = 500 - (int) (rot / 0.000065);
  if (fire) {
    pressed = True;
    *key = 'a';
    return True;
  }
  return False;
}
