#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <signal.h>
#include <errno.h>
#include <sys/types.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#include <pwd.h>
#include <sys/file.h>
#include <sys/wait.h>
#ifdef USE_FB
/* the frame buffer version (c_fb.c in place of c_gpr.c): what the game uses of X's names */
#include <string.h>
typedef int Bool;
#define True 1
#define False 0
typedef unsigned long Font;
typedef struct { short x, y; } XPoint;
typedef struct { short x1, y1, x2, y2; } XSegment;
#else
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/Intrinsic.h>
#include <X11/StringDefs.h>
#include <X11/Shell.h>
#endif

typedef long LONG;

#include "c_config.h"
#include "c_colors.h"
#include "c_defs.h"
#include "c_struct.h"
#include "c_extern.h"
#include "c_project.h"
#ifdef USE_FB
extern Bool shaded;                     /* c_fb.c, c_solid.c */
extern int fbcleared;
extern void fblayer(), solidobject();
#endif

#define TANKDIR "/var/tmp/"

#ifdef USE_FB
enum {XOFF=50,YOFF=50,XM=1,XD=1,YM=1,YD=1};     /* full size: 950 x 660 of the 1024 x 768 */
#else
enum {XOFF=50,YOFF=50,XM=7,XD=10,YM=7,YD=10};
#endif
