/* c_project.c: an object's points onto the screen */
#ifndef C_PROJECT_H
#define C_PROJECT_H
#include "c_coord.h"
extern void (*project)(Coord2dp, const Coord3d *, int, const float *);
void project_c(Coord2dp, const Coord3d *, int, const float *);
void project_plane(float *, float, float, float, float, float);
void project_space(float *, const float *, float, float, float);
#endif
