#include "c_includ.h"
/*
 * c_solid.c
 *
 * The frame buffer version's shaded picture (CBZONE_SHADED): each object
 * as a solid of flat faces, in place of its lines. The solids are made
 * from the points of the line drawings in c_draw.c; parts that turn by
 * themselves (the tank's radar, the copter's rotor) stay as lines.
 *
 * drawobject() hands the objects in sight here; when the frame is shown
 * they are drawn the farthest first, and of each the farthest face first,
 * every face filled in its colour's shade for the angle it makes with the
 * light and for its distance, with its edges in the colour itself.
 */
#ifdef USE_FB

extern Bool shaded;
extern void fbpolygon();

#define MAXV 40
#define MAXF 40

typedef struct {
  short n;                      /* corners, 0 at the end of the list */
  short v[8];
} Face;

typedef struct {
  Coord3d* verts;
  int nv;
  Face* faces;
  int lines;                    /* what stays lines: 0 nothing, 1 the tank's radar, 2 the copter's rotor and skids */
} Solid;

static Coord3d cubev[] = {
  -40,-40,-40,  40,-40,-40,  40, 40,-40, -40, 40,-40,
  -40,-40, 40,  40,-40, 40,  40, 40, 40, -40, 40, 40};
static Face cubef[] = {
  4,{0,1,5,4}, 4,{1,2,6,5}, 4,{2,3,7,6}, 4,{3,0,4,7}, 4,{4,5,6,7}, 0};

static Coord3d pyramidv[] = {
  -40,-40,-40,  40,-40,-40,  40, 40,-40, -40, 40,-40,  0, 0, 40};
static Face pyramidf[] = {
  3,{0,1,4}, 3,{1,2,4}, 3,{2,3,4}, 3,{3,0,4}, 0};

static Coord3d salvov[] = {
  0,-10,-8,  8,-10, 0,  0,-10, 8,  -8,-10, 0,  0, 10, 0};
static Face salvof[] = {
  3,{0,1,4}, 3,{1,2,4}, 3,{2,3,4}, 3,{3,0,4}, 4,{0,1,2,3}, 0};

static Coord3d landerv[] = {
  0, 0, 20,
  80, 0,-20,  57, 57,-20,  0, 80,-20, -57, 57,-20, -80, 0,-20, -57,-57,-20,  0,-80,-20,  57,-57,-20,
  40, 0,-40,  28, 28,-40,  0, 40,-40, -28, 28,-40, -40, 0,-40, -28,-28,-40,  0,-40,-40,  28,-28,-40};
static Face landerf[] = {
  3,{0,1,2}, 3,{0,2,3}, 3,{0,3,4}, 3,{0,4,5}, 3,{0,5,6}, 3,{0,6,7}, 3,{0,7,8}, 3,{0,8,1},
  4,{1,2,10,9}, 4,{2,3,11,10}, 4,{3,4,12,11}, 4,{4,5,13,12},
  4,{5,6,14,13}, 4,{6,7,15,14}, 4,{7,8,16,15}, 4,{8,1,9,16},
  8,{9,10,11,12,13,14,15,16}, 0};

static Coord3d tankv[] = {
  /* 0: the hull's bottom and deck */
  30,-53,-40,  30, 37,-40, -30, 37,-40, -30,-53,-40,
  35,-60,-10,  35, 60,-20, -35, 60,-20, -35,-60,-10,
  /* 8: the turret's foot and top */
  25,-50,-11,  25, 60,-20, -25, 60,-20, -25,-50,-11,
  10,-45, 10,  10,-13, 10, -10,-13, 10, -10,-45, 10,
  /* 16: the gun */
  3, 4, 3,  -3, 4, 3,  -3, 19,-3,  3, 19,-3,
  3, 60, 3,  -3, 60, 3,  -3, 60,-3,  3, 60,-3};
static Face tankf[] = {
  4,{0,1,5,4}, 4,{1,2,6,5}, 4,{2,3,7,6}, 4,{3,0,4,7}, 4,{4,5,6,7},
  4,{8,9,13,12}, 4,{9,10,14,13}, 4,{10,11,15,14}, 4,{11,8,12,15}, 4,{12,13,14,15},
  4,{16,20,21,17}, 4,{19,23,22,18}, 4,{16,20,23,19}, 4,{17,21,22,18}, 4,{20,21,22,23}, 0};

static Coord3d superv[] = {
  /* 0: the wedge */
  15, 60,-40,  30,-60,-40, -30,-60,-40, -15, 60,-40,  30,-60,-6, -30,-60,-6,
  /* 6: the cabin */
  0, 35,-33,  11,-60, 4, -11,-60, 4,  11,-25, 4, -11,-25, 4,  13,-60,-6, -13,-60,-6,
  /* 13: the gun */
  3,-17, 0,  3, 55, 0, -3, 55, 0, -3,-17, 0,  3,-8,-6,  3, 55,-6, -3, 55,-6, -3,-8,-6};
static Face superf[] = {
  3,{0,1,4}, 3,{3,2,5}, 4,{1,2,5,4}, 4,{0,3,5,4},
  4,{7,9,10,8}, 3,{9,10,6}, 4,{11,7,9,6}, 4,{12,8,10,6}, 4,{11,12,8,7},
  4,{13,14,15,16}, 4,{13,14,18,17}, 4,{16,15,19,20}, 4,{14,15,19,18}, 0};

static Coord3d missilev[] = {
  0, 50, 0,
  15,-30,-25,  25,-30, 0,  15,-30, 25, -15,-30, 25, -25,-30, 0, -15,-30,-25,
  0,-45, 0,
  13,-17,-21,  15,-30,-25,  23,-38,-40,  23, 0,-40,
  -13,-17,-21, -15,-30,-25, -23,-38,-40, -23, 0,-40};
static Face missilef[] = {
  3,{0,1,2}, 3,{0,2,3}, 3,{0,3,4}, 3,{0,4,5}, 3,{0,5,6}, 3,{0,6,1},
  3,{7,1,2}, 3,{7,2,3}, 3,{7,3,4}, 3,{7,4,5}, 3,{7,5,6}, 3,{7,6,1},
  4,{8,9,10,11}, 4,{12,13,14,15}, 0};

static Coord3d copterv[] = {
  /* 0: the cabin's floor, waist and roof */
  14, 34,-34,  7,-30,-34, -7,-30,-34, -14, 34,-34,
  26, 34,-14,  10,-34,-14, -10,-34,-14, -26, 34,-14,
  4, 20, 16,  4,-22, 16, -4,-22, 16, -4, 20, 16,
  /* 12: nose; 13: the tail */
  0, 60,-14,
  0,-116, 0,  0,-114,-10,  0,-134, 28,  0,-144, 28,  0,-130,-10};
static Face copterf[] = {
  4,{0,1,2,3}, 4,{0,4,5,1}, 4,{3,7,6,2}, 3,{0,3,12}, 3,{0,4,12}, 3,{3,7,12},
  4,{4,8,9,5}, 4,{7,11,10,6}, 4,{12,4,8,11}, 3,{12,7,11}, 4,{8,9,10,11},
  4,{5,9,10,6}, 4,{1,5,6,2},
  3,{5,6,13}, 3,{1,2,14}, 4,{5,1,14,13}, 4,{6,2,14,13},
  4,{13,15,16,17}, 0};

static Solid solids[] = {         /* in the order of LN_ (c_defs.h), as staticdcs in c_draw.c */
  pyramidv, 5, pyramidf, 0,
  cubev, 8, cubef, 0,
  tankv, 24, tankf, 1,
  superv, 21, superf, 0,
  missilev, 16, missilef, 0,
  copterv, 18, copterf, 2,
  landerv, 17, landerf, 0,
  salvov, 5, salvof, 0};

/* the objects of this frame */
#define MAXQ 64
static Genericp queue[MAXQ];
static int nq = 0;
static Genericp player;

void solidobject(g, pl)
     Genericp g, pl;
{
  player = pl;
  if (nq < MAXQ)
    queue[nq++] = g;
}

static void drawsolid(g, pl)
     Genericp g, pl;
{
  Solid* so = solids + g->lntype;
  DCp dc = &g->dc[0];
  Coord2d pts[MAXV];
  XPoint poly[9];
  float m[12], vx[MAXV], vy[MAXV], vz[MAXV], depth[MAXF], csa, ssa, dx, dy;
  float ax, ay, az, bx, by, bz, nx, ny, nz, len, b;
  int order[MAXF], nf, i, j, k, f, level, far;
  Face* fa;
  Coord3d* v;

  /* the object's frame in the player's, as c_draw.c has it */
  if (g->type & IS_ABLOCK) {
    csa = 1;
    ssa = 0;
  }
  else if (g->type & IS_LANDER) {
    csa = dc->cta;
    ssa = dc->sta;
  }
  else {
    csa = cos(g->azm);
    ssa = sin(g->azm);
  }
  dx = pl->x - g->x;
  dy = pl->y - g->y;
  project_plane(m, pl->ca * csa + pl->sa * ssa, pl->sa * csa - ssa * pl->ca,
                dx * csa + dy * ssa, -dx * ssa + dy * csa, g->z);
  project(pts, so->verts, so->nv, m);
  for (i=0, v=so->verts; i<so->nv; i++, v++) {
    vx[i] = v->x * m[0] + v->y * m[1] + v->z * m[2] + m[3];
    vy[i] = v->x * m[4] + v->y * m[5] + v->z * m[6] + m[7];
    vz[i] = v->x * m[8] + v->y * m[9] + v->z * m[10] + m[11];
  }
  /* the faces, the farthest first */
  for (nf=0, fa=so->faces; fa->n; fa++, nf++) {
    b = 0;
    for (k=0; k<fa->n; k++)
      b += vy[fa->v[k]];
    depth[nf] = b / fa->n;
    for (j=nf; j>0 && depth[order[j-1]] < depth[nf]; j--)
      order[j] = order[j-1];
    order[j] = nf;
  }
  far = dc->fades ? (int) (g->range / OUT_OF_DRAWING_RANGE * opt->fading_colors / 2) : 0;
  for (i=0; i<nf; i++) {
    fa = so->faces + order[i];
    f = fa->v[0];
    j = fa->v[1];
    k = fa->v[2];
    ax = vx[j] - vx[f]; ay = vy[j] - vy[f]; az = vz[j] - vz[f];
    bx = vx[k] - vx[f]; by = vy[k] - vy[f]; bz = vz[k] - vz[f];
    nx = ay * bz - az * by;
    ny = az * bx - ax * bz;
    nz = ax * by - ay * bx;
    len = sqrt(nx*nx + ny*ny + nz*nz) + 1e-6;
    /* the light from the left, above and behind the player */
    b = fabs(nx * -0.45 + ny * -0.55 + nz * 0.70) / len;
    level = (int) ((1.0 - b) * (opt->fading_colors - 1) * 0.8 + 0.99) + far;
    if (level < 1) level = 1;
    if (level > opt->fading_colors - 1) level = opt->fading_colors - 1;
    for (k=0; k<fa->n; k++) {
      poly[k].x = pts[fa->v[k]].x;
      poly[k].y = pts[fa->v[k]].y;
    }
    poly[fa->n] = poly[0];
    fbpolygon(poly, (int) fa->n, opt->cpi[dc->basecolor] + level);
    gprsetdrawvalue(opt->cpi[dc->basecolor] + (far < opt->fading_colors ? far : opt->fading_colors - 1));
    polyline(poly, fa->n + 1);
  }
  /* what stays lines, from the points drawobject() made */
  gprsetdrawvalue(opt->cpi[dc->basecolor]);
  if (so->lines == 1)
    polyline(dc->points, 9);                    /* the radar */
  else if (so->lines == 2) {
    polyline(dc->points, 5);                    /* the rotor */
    multiline(dc->points + 35, 5);              /* mast and skids */
  }
}

/* the frame is about to be shown: the solids onto it, the farthest first */
void solidflush()
{
  int i, j;
  Genericp g;

  for (i=1; i<nq; i++) {
    g = queue[i];
    for (j=i; j>0 && queue[j-1]->range < g->range; j--)
      queue[j] = queue[j-1];
    queue[j] = g;
  }
  gprsetclippingactive(True);
  for (i=0; i<nq; i++)
    if (queue[i]->attr & IS_ALIVE)
      drawsolid(queue[i], player);
  nq = 0;
}
#endif
