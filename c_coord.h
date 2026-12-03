/* points: of an object, and on the screen (as X has them) */
#ifndef C_COORD_H
#define C_COORD_H
typedef struct {
  short x, y, z;
} Coord3d, *Coord3dp;

typedef struct {
  short x, y;
} Coord2d, *Coord2dp;
#endif
