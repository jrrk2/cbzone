/*
 * bench_project.c: the points of an object onto the screen (c_project.c), by the C loop and by the vector
 * extension: the same answers? and how long each takes. (make bench; RISC-V with the vector extension.)
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include "c_project.h"
void project_v(Coord2dp, const Coord3d *, int, const float *);
static double now(void) { struct timeval t; gettimeofday(&t, 0); return t.tv_sec + t.tv_usec * 1e-6; }
int main(void)
{
  static Coord3d o[70];
  static Coord2d a[70], b[70];
  static int sizes[] = {5, 10, 16, 21, 30, 43, 50, 0};   /* as the game's objects have */
  float m[12];
  long bad = 0;
  int t, i, k, n;
  double t0, t1, t2;

  srandom(1);
  for (t = 0; t < 20000; t++) {
    n = random() % 61;
    for (i = 0; i < n; i++) { o[i].x = random() % 300 - 150; o[i].y = random() % 300 - 150; o[i].z = random() % 100 - 50; }
    for (i = 0; i < 12; i++) m[i] = (random() % 2001 - 1000) / 1000.0f * ((i & 3) == 3 ? 1500 : 1);
    memset(a, 0x55, sizeof a); memset(b, 0x55, sizeof b);
    project_c(a, o, n, m); project_v(b, o, n, m);
    bad += memcmp(a, b, sizeof a) != 0;
  }
  printf("%ld of 20000 random objects come out differently\n", bad);
  printf("points   C us   vector us   times as fast\n");
  for (k = 0; sizes[k]; k++) {
    n = sizes[k];
    t0 = now(); for (t = 0; t < 20000; t++) project_c(a, o, n, m);
    t1 = now(); for (t = 0; t < 20000; t++) project_v(b, o, n, m);
    t2 = now();
    printf("%5d %7.2f %9.2f %10.1f\n", n, (t1 - t0) * 50, (t2 - t1) * 50, (t1 - t0) / (t2 - t1));
  }
  return bad != 0;
}
