/*
 * c_project.c
 *
 * The one loop under all the calcpoints routines: each point of an object
 * through a 3 x 4 matrix into the player's frame, then the perspective
 * division onto the screen:
 *
 *   prx = x m[0] + y m[1] + z m[2]  + m[3]      (to the right)
 *   pry = x m[4] + y m[5] + z m[6]  + m[7]      (ahead, no nearer than 10)
 *   prz = x m[8] + y m[9] + z m[10] + m[11]     (up)
 *   new->x = 500 + prx * (450 / pry),  new->y = 260 - prz * (450 / pry)
 *
 * On a RISC-V machine with the vector extension the loop is done with it
 * (as many points an instruction as the registers hold: 16 with 128-bit
 * registers), chosen when the program starts; CBZONE_NOVECTOR in the
 * environment keeps the C loop. Both round alike, so the picture is the
 * same to the pixel.
 */
#include <math.h>
#include <stdlib.h>
#include "c_project.h"

void project_c(Coord2dp new, const Coord3d *old, int n, const float *m)
{
  int i;
  float x, y, z, prx, pry, prz, s;

  for (i=0; i<n; i++, old++, new++) {
    x = old->x;
    y = old->y;
    z = old->z;
    prx = fmaf(z, m[2],  fmaf(y, m[1], x * m[0])) + m[3];
    pry = fmaf(z, m[6],  fmaf(y, m[5], x * m[4])) + m[7];
    prz = fmaf(z, m[10], fmaf(y, m[9], x * m[8])) + m[11];
    if (!(pry >= 10.0f))
      pry = 10.0f;
    s = 450.0f / pry;
    new->x = (int) fmaf(prx, s, 500.0f);
    new->y = (int) fmaf(-prz, s, 260.0f);
  }
}

#if defined(__riscv) && __riscv_xlen == 64 && defined(__linux__)
#include <sys/auxv.h>
void project_v(Coord2dp new, const Coord3d *old, int n, const float *m);
__asm__(
"        .option push\n"
"        .option arch, +v\n"
"        .text\n"
"        .globl  project_v\n"
"project_v:\n"
"        blez    a2, 2f\n"
"        flw     ft0, 0(a3)\n"
"        flw     ft1, 4(a3)\n"
"        flw     ft2, 8(a3)\n"
"        flw     ft3, 12(a3)\n"
"        flw     ft4, 16(a3)\n"
"        flw     ft5, 20(a3)\n"
"        flw     ft6, 24(a3)\n"
"        flw     ft7, 28(a3)\n"
"        flw     ft8, 32(a3)\n"
"        flw     ft9, 36(a3)\n"
"        flw     ft10, 40(a3)\n"
"        flw     ft11, 44(a3)\n"
"        li      t1, 0x41200000\n"          /* 10 */
"        fmv.w.x fa0, t1\n"
"        li      t1, 0x43e10000\n"          /* 450 */
"        fmv.w.x fa1, t1\n"
"        li      t1, 0x43fa0000\n"          /* 500 */
"        fmv.w.x fa2, t1\n"
"        li      t1, 0x43820000\n"          /* 260 */
"        fmv.w.x fa3, t1\n"
"        li      t1, 6\n"                   /* a Coord3d */
"        li      t2, 4\n"                   /* a Coord2d */
"        vsetvli t0, zero, e32, m4, ta, ma\n"
"        vfmv.v.f v0, fa2\n"
"        vfmv.v.f v4, fa3\n"
"1:      vsetvli t0, a2, e16, m2, ta, ma\n"
"        vlse16.v v26, (a1), t1\n"           /* x, y, z of the next points */
"        addi    t3, a1, 2\n"
"        vlse16.v v28, (t3), t1\n"
"        addi    t3, a1, 4\n"
"        vlse16.v v30, (t3), t1\n"
"        vsetvli zero, zero, e32, m4, ta, ma\n"
"        vsext.vf2 v8, v26\n"
"        vsext.vf2 v12, v28\n"
"        vsext.vf2 v16, v30\n"
"        vfcvt.f.x.v v8, v8\n"
"        vfcvt.f.x.v v12, v12\n"
"        vfcvt.f.x.v v16, v16\n"
"        vfmul.vf v20, v8, ft0\n"           /* prx */
"        vfmacc.vf v20, ft1, v12\n"
"        vfmacc.vf v20, ft2, v16\n"
"        vfadd.vf v20, v20, ft3\n"
"        vfmul.vf v24, v8, ft4\n"           /* pry */
"        vfmacc.vf v24, ft5, v12\n"
"        vfmacc.vf v24, ft6, v16\n"
"        vfadd.vf v24, v24, ft7\n"
"        vfmax.vf v24, v24, fa0\n"
"        vfmul.vf v28, v8, ft8\n"           /* prz */
"        vfmacc.vf v28, ft9, v12\n"
"        vfmacc.vf v28, ft10, v16\n"
"        vfadd.vf v28, v28, ft11\n"
"        vfrdiv.vf v24, v24, fa1\n"         /* 450 / pry */
"        vfmadd.vv v20, v24, v0\n"          /* 500 + prx * that */
"        vfnmsub.vv v28, v24, v4\n"         /* 260 - prz * that */
"        vfcvt.rtz.x.f.v v20, v20\n"
"        vfcvt.rtz.x.f.v v28, v28\n"
"        vsetvli zero, zero, e16, m2, ta, ma\n"
"        vnsrl.wi v8, v20, 0\n"
"        vnsrl.wi v10, v28, 0\n"
"        vsse16.v v8, (a0), t2\n"
"        addi    t3, a0, 2\n"
"        vsse16.v v10, (t3), t2\n"
"        slli    t3, t0, 2\n"
"        add     a0, a0, t3\n"
"        slli    t4, t0, 1\n"
"        add     t3, t3, t4\n"
"        add     a1, a1, t3\n"
"        sub     a2, a2, t0\n"
"        bnez    a2, 1b\n"
"2:      ret\n"
"        .option pop\n");

static void project_first(Coord2dp new, const Coord3d *old, int n, const float *m);
void (*project)(Coord2dp, const Coord3d *, int, const float *) = project_first;

/* the first call finds out what the machine has */
static void project_first(Coord2dp new, const Coord3d *old, int n, const float *m)
{
  if ((getauxval(AT_HWCAP) & (1UL << ('v' - 'a'))) && !getenv("CBZONE_NOVECTOR"))
    project = project_v;
  else
    project = project_c;
  project(new, old, n, m);
}
#else
void (*project)(Coord2dp, const Coord3d *, int, const float *) = project_c;
#endif

/* object's frame turned by (c, s) and moved by (ox, oy) in the plane, up by pz */
void project_plane(float *m, float c, float s, float ox, float oy, float pz)
{
  m[0] = c;   m[1] = s;   m[2] = 0;   m[3] = -(ox * c + oy * s);
  m[4] = -s;  m[5] = c;   m[6] = 0;   m[7] = ox * s - oy * c;
  m[8] = 0;   m[9] = 0;   m[10] = 1;  m[11] = pz;
}

/* the rotation r (three rows) of the point less (ox, oy, oz) */
void project_space(float *m, const float *r, float ox, float oy, float oz)
{
  int i;

  for (i=0; i<3; i++, m+=4, r+=3) {
    m[0] = r[0];  m[1] = r[1];  m[2] = r[2];
    m[3] = -(ox * r[0] + oy * r[1] + oz * r[2]);
  }
}
