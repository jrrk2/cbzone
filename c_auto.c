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
 *    one salvo at a time. So for each setting the player asks: when that
 *    tank can next fire, and does fire at me as I shall then be, is there
 *    still a way out? A setting without one is not taken, unless my own
 *    salvo will be there first. The gun comes round onto the tank as far
 *    as that allows, and all the way while its salvo is in the air;
 *  - missiles and copters come at the player and must be shot (they can be
 *    hit only when low); landers do no harm and are worth the most.
 *
 * The weights below were settled by playing some hundreds of games without
 * the screen (CBZONE_FB=file, -delay 0, CBZONE_SEED=n, CBZONE_STATS=1).
 */

#define HORIZON 45
#define MAXSPEED 10.0
#define MAXROT 0.030
#define NC 15                           /* settings of the stick tried */
#define NS 8                            /* salvos reckoned with */

typedef struct { float x, y, sa, ca; int from, life; } Shot;   /* in the air from frame `from` for `life` frames */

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

/* the player from (x, y, azm) at frame t0 with speed sp and turn rot: the first frame a shot hits, or 0 */
static int simhit(x, y, azm, sp, rot, t0, shots, ns, margin)
     float x, y, azm, sp, rot, margin;
     int t0, ns;
     Shot* shots;
{
  float ca = cos(azm), sa = sin(azm), cr = cos(rot), sr = sin(rot), dx, dy;
  int t, k, n;

  for (t=t0+1; t<=t0+52; t++) {
    dx = ca;                            /* the heading turned by rot */
    ca = ca * cr - sa * sr;
    sa = sa * cr + dx * sr;
    x -= sa * sp;
    y += ca * sp;
    for (k=0; k<ns; k++) {
      n = t - shots[k].from;
      if (n < 1 || n > shots[k].life) continue;
      dx = shots[k].x - shots[k].sa * 40.0 * n - x;
      dy = shots[k].y + shots[k].ca * 40.0 * n - y;
      if (dx*dx + dy*dy < (100 + margin) * (100 + margin) &&
          fabs(dx * ca + dy * sa) < 45 + margin &&
          fabs(-dx * sa + dy * ca) < 70 + margin)
        return t;
    }
  }
  return 0;
}

/* as the enemy reckons (c_move.c): would a salvo from (gx, gy) along gazm come within tol of the player
   keeping speed and turn? */
static Bool reckonshit(gx, gy, gazm, x, y, azm, sp, rot, tol)
     float gx, gy, gazm, x, y, azm, sp, rot, tol;
{
  float cp = cos(azm), sp_ = sin(azm), dcp = cos(rot), dsp = sin(rot);
  float cm = cos(gazm), sm = sin(gazm), temp;
  int i;

  for (i=0; i<50; i++) {
    temp = cp;
    cp = cp * dcp - sp_ * dsp;
    sp_ = sp_ * dcp + dsp * temp;
    gx -= sm * 40.0;
    gy += cm * 40.0;
    x -= sp_ * sp;
    y += cp * sp;
    if ((x-gx)*(x-gx) + (y-gy)*(y-gy) <= tol)
      return True;
  }
  return False;
}

/* would a salvo from (x, y) along azm hit g (moving as it is) before it dies or meets a block? */
static Bool wouldhit(o, x, y, azm, g, frames)
     Genericp o, g;
     float x, y, azm;
     int *frames;
{
  Genericp b;
  float sa = sin(azm), ca = cos(azm), gx = g->x, gy = g->y, gazm = g->azm;
  float gca = cos(gazm), gsa = sin(gazm), gcr, gsr, dx, dy, shrink = 0.8, grot = g->rotate;
  int i;

  if (g->type & (IS_MISSILE | IS_LANDER))
    grot = 0;                           /* these fly straight between their turns */
  gcr = cos(grot);
  gsr = sin(grot);
  for (i=1; i<=50; i++) {
    x -= sa * 40.0;
    y += ca * 40.0;
    if (grot != 0 && !(g->attr & IS_BLOCKED)) {
      dx = gca;
      gca = gca * gcr - gsa * gsr;
      gsa = gsa * gcr + dx * gsr;
    }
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
      if (g->type & IS_MISSILE)
        return g->z - 25.0 * i < 80.0;
      if (g->type & IS_COPTER)
        return g->z < 75.0;
      return True;
    }
  }
  return False;
}

/* frames until this enemy could have a salvo on its way to us, at the earliest */
static float tfire(g, pl)
     Genericp g, pl;
{
  float t = 0, u, ge;

  if (g->salvo->attr & IS_ALIVE)
    t = 51 - g->salvo->ecount;
  else if (g->salvo->attr & STILL_THERE)
    t = 3;
  u = (g->type & IS_TANK ? 101 : 51) - g->ecount;       /* not at once when it is new */
  if (u > t) t = u;
  if (!(g->type & IS_COPTER)) {
    u = 11 - g->fcount;
    if (u > t) t = u;
  }
  ge = fabs(wrap(atan2(-(pl->x - g->x), pl->y - g->y) - g->azm));
  u = (ge - 0.15) / (g->type & IS_TANK ? 0.030 : 0.045);        /* its gun has to come round */
  if (u > t) t = u;
  return t;
}

Bool autopilot(o, position, key)
     Genericp o;
     int* position;
     char* key;
{
  static Bool init = True, pressed = False;
  static float w_aim, w_block, w_m1, w_m2, w_far, w_keep, w_slack, w_near, w_maxshot, w_ram, w_close, w_tmax, w_lead, w_spare;
  static int lastbest = -1, seen = 0;
  static Bool wasalive = False, lastblocked = False;
  static Genericp lastowner = NULL;
  static float lastrange = 0;
  static float cs[NC][2] = {
    {0, 0}, {1, 0}, {-1, 0}, {0, 1}, {0, -1},
    {0.7071, 0.7071}, {0.7071, -0.7071}, {-0.7071, 0.7071}, {-0.7071, -0.7071},
    {0.45, 0.893}, {0.45, -0.893}, {-0.45, 0.893}, {-0.45, -0.893},
    {0, 0}, {0, 0}};                    /* the last two: turn onto the target, driving or backing */
  Genericp pl = o, g, target = NULL, s;
  Shot shots[NS];
  float best = -1e30, score, x, y, azm, ca, sa, sp, rot, dx, dy, d, e, tb;
  float px, py, gx, gy, r, e0 = 0, tkill, tol;
  int c, c2, t, k, nc = NC - 2, bestc = 0, frames, ns = 0, T, hit;
  Bool fire = False, out, bad, trace = getenv("CBZ_TRACE") != NULL;
  float dirs[7], reach, x1, y1, cr, sr;

  if (init) {
    init = False;
    w_aim = envf("CBZ_AIM", 60.0);
    w_block = envf("CBZ_BLOCK", 200.0);
    w_m1 = envf("CBZ_M1", 0.0);
    w_m2 = envf("CBZ_M2", 15.0);
    w_far = envf("CBZ_FAR", 0.2);
    w_keep = envf("CBZ_KEEP", 5.0);
    w_slack = envf("CBZ_SLACK", 3.0);
    w_near = envf("CBZ_NEAR", 700.0);
    w_maxshot = envf("CBZ_MAXSHOT", 30.0);
    w_ram = envf("CBZ_RAM", 150.0);
    w_close = envf("CBZ_CLOSE", 1000.0);
    w_tmax = envf("CBZ_TMAX", 40.0);
    w_lead = envf("CBZ_LEAD", 5.0);
    w_spare = envf("CBZ_SPARE", 2.0);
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
      if (why[0] == '?' && lastowner != NULL)
        why = lastowner->type & IS_COPTER ? "copter salvo" : lastowner->type & IS_SUPER ? "super salvo" : "tank salvo";
      fprintf(stderr, "died: %s%s, salvo seen %d frames, last choice %d, range of owner %.0f\n", why,
              lastblocked ? " (blocked)" : "", seen, lastbest, lastrange);
    }
    wasalive = False;
    return False;
  }
  wasalive = True;
  lastblocked = (pl->attr & IS_BLOCKED) != 0;

  /* the salvos in the air */
  for (g=o+opt->sstart; g<o+opt->bstart; g++)
    if (g->attr & IS_ALIVE && g->salvo != pl && ns < NS - 1) {
      shots[ns].x = g->x;
      shots[ns].y = g->y;
      shots[ns].sa = sin(g->azm);
      shots[ns].ca = cos(g->azm);
      shots[ns].from = 0;
      shots[ns].life = 51 - g->ecount;
      ns++;
      lastowner = g->salvo;
      lastrange = g->salvo->range;
    }
  seen = ns ? seen + 1 : 0;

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
      if (g->attr & IS_ALIVE && wouldhit(o, pl->x, pl->y, pl->azm, g, &frames)) {
        if (g->type & IS_MISSILE)       /* it turns every 12 frames: only a shot that is there first */
          fire = frames <= 12 - g->pcount || g->range < 300.0;
        else if (g->type & IS_LANDER) {
          /* a lander only when the salvo will be back before the gun could be on an enemy */
          Genericp q;
          fire = True;
          for (q=o+opt->estart; q<o+opt->lstart; q++)
            if (q->attr & IS_ALIVE && q->range < 2100.0 &&
                frames + w_spare > fabs(wrap(atan2(-(q->x - pl->x), q->y - pl->y) - pl->azm)) / MAXROT)
              fire = False;
        }
        else
          fire = frames <= w_maxshot;
      }

  if (target != NULL) {                 /* the two that turn onto where the target will be */
    t = target->range / (target->type & IS_MISSILE ? 75.0 : 40.0) + 1;
    gx = target->x - sin(target->azm) * target->speed * t;
    gy = target->y + cos(target->azm) * target->speed * t;
    e0 = wrap(atan2(-(gx - pl->x), gy - pl->y) - pl->azm);
    r = e0 / MAXROT;
    if (r > 1) r = 1;
    if (r < -1) r = -1;
    cs[NC-2][1] = cs[NC-1][1] = r;
    cs[NC-2][0] = sqrt(1 - r*r);
    cs[NC-1][0] = -sqrt(1 - r*r);
    nc = NC;
  }

  for (c=0; c<nc; c++) {
    sp = cs[c][0] * MAXSPEED;
    rot = cs[c][1] * MAXROT;
    score = 0;

    /* salvos in the air */
    hit = simhit(pl->x, pl->y, pl->azm, sp, rot, 0, shots, ns, w_m1);
    if (hit)
      score -= 1e6 - 1e4 * hit;
    if (trace && ns) fprintf(stderr, " c%d:%d", c, hit);

    /* each gun: when it can next fire, at me as I shall be then, is there a way out? */
    for (g=o+opt->estart; g<o+opt->lstart; g++)
      if (g->attr & IS_ALIVE && g->type & (IS_TANK | IS_SUPER | IS_COPTER) && g->range < 2100.0) {
        T = tfire(g, pl);
        if (T > w_tmax) continue;
        /* my salvo there first? one in the air that will hit, or one I can have off in time */
        if (s == NULL) {
          if (wouldhit(o, pl->salvo->x, pl->salvo->y, pl->salvo->azm, g, &frames) && frames <= T)
            continue;
        }
        else if (g == target && !(g->type & IS_COPTER) && g->range / 40.0 + 2 <= w_maxshot) {
          if (fabs(e0) < 0.02 || rot * e0 > 0) {
            tkill = (fabs(e0) < 0.02 ? 0 : fabs(e0) / fabs(rot)) + g->range / 40.0 + w_slack;
            if (tkill <= T) continue;
          }
        }
        x = pl->x; y = pl->y; azm = pl->azm;
        for (t=0; t<T; t++) {
          azm += rot;
          x -= sin(azm) * sp;
          y += cos(azm) * sp;
        }
        gx = g->x - g->sa * g->speed * T;
        gy = g->y + g->ca * g->speed * T;
        /* its gun: where it points now, as far as it can turn by then, and on me if it can be */
        tol = g->type & IS_COPTER ? BMC_TOL : BMT_TOL;
        reach = (g->type & IS_TANK ? 0.030 : 0.045) * (T + w_lead) + 0.03;
        e = wrap(atan2(-(x - gx), y - gy) - g->azm);
        if (e > reach) e = reach;
        if (e < -reach) e = -reach;
        dirs[0] = g->azm + e;
        dirs[1] = g->azm;
        dirs[2] = g->azm + reach;
        dirs[3] = g->azm - reach;
        dirs[4] = g->azm + reach / 2;
        dirs[5] = g->azm - reach / 2;
        dirs[6] = g->azm + e * 0.5;
        /* a frame to see it, then anything */
        x1 = x - sin(azm + rot) * sp;
        y1 = y + cos(azm + rot) * sp;
        bad = False;
        for (k=0; k<7 && !bad; k++) {
          if (!reckonshit(gx, gy, dirs[k], x, y, azm, sp, rot, tol)) continue;
          shots[ns].x = gx;
          shots[ns].y = gy;
          shots[ns].sa = sin(dirs[k]);
          shots[ns].ca = cos(dirs[k]);
          shots[ns].from = T;
          shots[ns].life = 50;
          out = False;
          for (c2=0; c2<NC-2 && !out; c2++)
            out = !simhit(x1, y1, azm + rot, cs[c2][0] * MAXSPEED, cs[c2][1] * MAXROT, T + 1, shots, ns + 1, w_m2);
          bad = !out;
        }
        if (bad)
          score -= 5e5 - 5e3 * T;
      }

    /* what rams; blocks and tanks in the way (a blocked tank cannot turn) */
    x = pl->x; y = pl->y;
    ca = cos(pl->azm); sa = sin(pl->azm);
    cr = cos(rot); sr = sin(rot);
    for (t=1; t<=HORIZON; t++) {
      dx = ca;
      ca = ca * cr - sa * sr;
      sa = sa * cr + dx * sr;
      x -= sa * sp;
      y += ca * sp;
      for (g=o+opt->estart; g<o+opt->lstart; g++)
        if (g->attr & IS_ALIVE && g->type & IS_MISSILE) {
          dx = g->x - g->sa * g->speed * t - x;
          dy = g->y + g->ca * g->speed * t - y;
          if (dx*dx + dy*dy < w_ram * w_ram)
            score -= 20000.0 - 300.0 * t;
        }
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

    /* the rest is the gun: onto where the target will be, and the range comfortable */
    if (target != NULL) {
      azm = pl->azm + rot * 15;
      px = pl->x - sin(pl->azm + rot * 7) * sp * 15;
      py = pl->y + cos(pl->azm + rot * 7) * sp * 15;
      t = target->range / (target->type & IS_MISSILE ? 75.0 : 40.0) + 1;
      gx = target->x - sin(target->azm) * target->speed * t;
      gy = target->y + cos(target->azm) * target->speed * t;
      e = wrap(atan2(-(gx - px), gy - py) - azm);
      score -= fabs(e) * w_aim;
      d = target->range;
      r = sqrt((px - target->x)*(px - target->x) + (py - target->y)*(py - target->y));
      if (!(target->type & (IS_MISSILE | IS_LANDER))) {
        if (d < w_near)
          score += w_far * (r - d);
        else if (d > w_close)
          score += w_far * (d - r);
      }
      else if (target->type & IS_LANDER && d > w_close)
        score += w_far * (d - r);
    }
    if (c == lastbest)
      score += w_keep;
    if (score > best) {
      best = score;
      bestc = c;
    }
  }
  if (trace)
    for (g=o+opt->estart; g<o+opt->bstart; g++)
      if (g->attr & STILL_THERE)
        fprintf(stderr, " [%s%x at %.0f %.0f azm %.2f sp %.0f range %.0f e%d f%d attr %x]", g->type & IS_SALVO ? (g->salvo == pl ? "mine" : "salvo") : "", g->type, g->x, g->y, g->azm, g->speed, g->range, g->ecount, g->fcount, g->attr);
  if (trace && ns)
    fprintf(stderr, " -> c%d  me %.0f %.0f azm %.2f  salvo %.0f %.0f age %d dir %.2f  owner range %.0f blocked %d\n", bestc, pl->x, pl->y, pl->azm,
            shots[0].x, shots[0].y, 51 - shots[0].life, atan2(shots[0].sa, shots[0].ca), lastrange, lastblocked);
  lastbest = bestc;
  if (getenv("CBZ_LOG")) {
    static long n[NC], total;
    n[bestc]++;
    if (++total % 2000 == 0) {
      fprintf(stderr, "choices:");
      for (c=0; c<NC; c++) fprintf(stderr, " %ld", n[c]);
      fprintf(stderr, "\n");
    }
  }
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
