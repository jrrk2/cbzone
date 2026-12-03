#include "c_includ.h"
/*
 * c_fb.c
 *
 * The routines of c_gpr.c for a Linux frame buffer of a byte a pixel
 * (/dev/fb0, or the file CBZONE_FB names) in place of X: lines, circles,
 * rectangles, text in a small built-in font, the bitmaps, the colours in
 * the frame buffer's palette, and the keys of the terminal the game was
 * started from in place of the mouse:
 *
 *   arrows, or w a s d      the stick: forward and back stay where they are
 *                           put, a turn lasts as long as the key repeats
 *   space, f, return        fire
 *   x                       centre the stick
 *   t                       the stick's sensitivity
 *   p                       pause (any key goes on)
 *   r                       redraw
 *   q, ^C                   quit
 *
 * CBZONE_DEMO in the environment: the game plays itself (c_auto.c).
 * CBZONE_SHADED: the objects solid, their faces shaded (c_solid.c): the lines and
 * the panels are kept in one layer, the horizon and the solids made anew every
 * frame in another, and the two put together onto the screen.
 * Built with -DUSE_FB (make cbzone-fb).
 */
#include <fcntl.h>
#include <termios.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <linux/fb.h>
#include <linux/kd.h>

#include "bitmaps/moon.bit"
#include "bitmaps/joystick.bit"
#include "bitmaps/hswitch.bit"
#include "bitmaps/lswitch.bit"
#include "bitmaps/tank.bit"
#include "c_font.h"

typedef struct {
  int width;
  int height;
  char* bits;
  unsigned int color;
} Bmap;

#define NUMPIXMAPS 5
static Bmap bmaps[NUMPIXMAPS] = {
  moon_width, moon_height, moon_bits, COLOR_MOON,
  joystick_width, joystick_height, joystick_bits, COLOR_JOYSTICK,
  hswitch_width, hswitch_height, hswitch_bits, COLOR_TEXT,
  lswitch_width, lswitch_height, lswitch_bits, COLOR_TEXT,
  tank_width, tank_height, tank_bits, COLOR_TEXT
  };

#define PBASE 32                /* the palette below is left to the console */
#define PIX(i) (PBASE + (i))

static unsigned char* fb;       /* what is drawn on: the frame buffer, or a layer when shaded */
static unsigned char* screen;   /* the frame buffer itself */
static unsigned char* ovl;      /* shaded: the lines, text and panels, kept from frame to frame */
static unsigned char* back;     /* shaded: the solid objects, made anew every frame; 0 where there is nothing */
static unsigned char* far;      /* shaded: sky, ground, horizon and moon behind them, kept */
Bool shaded = False;            /* CBZONE_SHADED: objects with their faces filled (c_solid.c) */
int fbcleared = 0;              /* counts the times the whole picture was cleared */
/* shaded: of every line of the screen, the part of each layer written since the frame was last shown,
   and the part of the back layer that was shown then: only those are put together again */
#define MAXLINES 1200
static short lo[4][MAXLINES], hi[4][MAXLINES];
static int layer = 0;           /* 0 overlay, 1 back, 2 far (3: the back layer's last) */
#define TOUCHX(y, x0, x1) do { if (shaded) { if ((x0) < lo[layer][y]) lo[layer][y] = (x0); if ((x1) > hi[layer][y]) hi[layer][y] = (x1); } } while (0)
#define GROUND (PBASE + MAX_COLORS * 10)        /* a colour of the shaded picture's own */
static int wid, hei, linelen;
static long fblen;
static int fbfd = -1, ttyfd = -1;
static Bool isfile = False;     /* a file, not a device: for trying it out */
static int ox, oy;              /* the game's corner on the screen */
static int drawv, textv, textbg;
static int cx0, cy0, cx1, cy1;  /* what may be drawn on now */
static int wx0, wy0, wx1, wy1;  /* the clip window */
static int font = 3;
static Position_t stick = {500, 355};
static Bool demo = False;
static long frames = 0;
static struct timeval began;
static struct termios oldtio;
static Bool havetio = False;
static unsigned short oldr[256], oldg[256], oldb[256];
static Bool havecmap = False;
static unsigned short pr[256], pg[256], pb[256];

#define SX(x) (((x) - XOFF) * XM / XD + ox)
#define SY(y) (((y) - YOFF) * YM / YD + oy)

/* a run of one colour: the vector extension's where there is one */
static void fill_c(unsigned char* p, int c, long n)
{
  memset(p, c, n);
}
#if defined(__riscv) && __riscv_xlen == 64 && defined(__linux__)
#include <sys/auxv.h>
void fill_v(unsigned char* p, int c, long n);
__asm__(
"        .option push\n"
"        .option arch, +v\n"
"        .text\n"
"        .globl  fill_v\n"
"fill_v: blez    a2, 2f\n"
"        vsetvli t0, zero, e8, m8, ta, ma\n"
"        vmv.v.x v8, a1\n"
"1:      vsetvli t0, a2, e8, m8, ta, ma\n"
"        vse8.v  v8, (a0)\n"
"        add     a0, a0, t0\n"
"        sub     a2, a2, t0\n"
"        bnez    a2, 1b\n"
"2:      ret\n"
"        .option pop\n");
#define HAVE_FILL_V 1
#endif
static void (*fill)(unsigned char*, int, long) = fill_c;

static void fillrect(x, y, w, h, c)
     int x, y, w, h, c;
{
  if (x < 0) { w += x; x = 0; }
  if (y < 0) { h += y; y = 0; }
  if (x + w > wid) w = wid - x;
  if (y + h > hei) h = hei - y;
  if (w <= 0 || h <= 0) return;
  for (; h > 0; h--, y++) {
    TOUCHX(y, x, x + w - 1);
    fill(fb + (long) y * linelen + x, c, w);
  }
}

/* the same within what may be drawn on now (as X's graphics contexts with the clip window) */
static void fillclip(x, y, w, h, c)
     int x, y, w, h, c;
{
  if (x < cx0) { w += x - cx0; x = cx0; }
  if (y < cy0) { h += y - cy0; y = cy0; }
  if (x + w > cx1 + 1) w = cx1 + 1 - x;
  if (y + h > cy1 + 1) h = cy1 + 1 - y;
  if (w > 0 && h > 0)
    fillrect(x, y, w, h, c);
}

static void xorrect(x, y, w, h, c)
     int x, y, w, h, c;
{
  unsigned char* p;
  int i;

  if (x < 0) { w += x; x = 0; }
  if (y < 0) { h += y; y = 0; }
  if (x + w > wid) w = wid - x;
  if (y + h > hei) h = hei - y;
  if (w <= 0) return;
  for (; h > 0; h--, y++) {
    TOUCHX(y, x, x + w - 1);
    for (p = fb + (long) y * linelen + x, i = 0; i < w; i++)
      p[i] ^= c;
  }
}

static void point(x, y)
     int x, y;
{
  if (x >= cx0 && x <= cx1 && y >= cy0 && y <= cy1) {
    TOUCHX(y, x, x);
    fb[(long) y * linelen + x] = drawv;
  }
}

/* a line, cut to what may be drawn on first (the game's points can be far off the screen) */
static void line(x0, y0, x1, y1)
     int x0, y0, x1, y1;
{
  int dx, dy, sx, sy, err, e2, t;
  double fx0 = x0, fy0 = y0, fx1 = x1, fy1 = y1, u0 = 0, u1 = 1, p, q, r;
  int k;
  unsigned char* a;

  if (y0 == y1) {                       /* along a line of the screen */
    if (y0 < cy0 || y0 > cy1) return;
    if (x0 > x1) { t = x0; x0 = x1; x1 = t; }
    if (x0 < cx0) x0 = cx0;
    if (x1 > cx1) x1 = cx1;
    if (x0 <= x1) {
      TOUCHX(y0, x0, x1);
      fill(fb + (long) y0 * linelen + x0, drawv, x1 - x0 + 1);
    }
    return;
  }
  if (x0 < cx0 || x0 > cx1 || x1 < cx0 || x1 > cx1 ||
      y0 < cy0 || y0 > cy1 || y1 < cy0 || y1 > cy1) {
    for (k=0; k<4; k++) {               /* Liang and Barsky */
      switch (k) {
      case 0: p = -(fx1 - fx0); q = fx0 - cx0; break;
      case 1: p = fx1 - fx0; q = cx1 - fx0; break;
      case 2: p = -(fy1 - fy0); q = fy0 - cy0; break;
      default: p = fy1 - fy0; q = cy1 - fy0; break;
      }
      if (p == 0) {
        if (q < 0) return;
      }
      else {
        r = q / p;
        if (p < 0) {
          if (r > u1) return;
          if (r > u0) u0 = r;
        }
        else {
          if (r < u0) return;
          if (r < u1) u1 = r;
        }
      }
    }
    x1 = (int) floor(fx0 + u1 * (fx1 - fx0) + 0.5);
    y1 = (int) floor(fy0 + u1 * (fy1 - fy0) + 0.5);
    x0 = (int) floor(fx0 + u0 * (fx1 - fx0) + 0.5);
    y0 = (int) floor(fy0 + u0 * (fy1 - fy0) + 0.5);
  }
  dx = abs(x1 - x0);
  dy = -abs(y1 - y0);
  sx = x0 < x1 ? 1 : -1;
  sy = y0 < y1 ? linelen : -linelen;
  err = dx + dy;
  if (x0 < cx0 || x0 > cx1 || x1 < cx0 || x1 > cx1 ||
      y0 < cy0 || y0 > cy1 || y1 < cy0 || y1 > cy1)
    return;                             /* (rounding at a corner) */
  a = fb + (long) y0 * linelen + x0;
  t = (dx > -dy ? dx : -dy) + 1;        /* points to set */
  k = sy > 0 ? 1 : -1;
  while (t--) {
    *a = drawv;
    TOUCHX(y0, x0, x0);
    e2 = 2 * err;
    if (e2 >= dy) { err += dy; a += sx; x0 += sx; }
    if (e2 <= dx) { err += dx; a += sy; y0 += k; }
  }
}

/* shaded: the layer drawn on: 0 the overlay, 1 the solids, 2 what is behind them */
void fblayer(n)
     int n;
{
  if (shaded) {
    layer = n;
    fb = n == 0 ? ovl : n == 1 ? back : far;
  }
}

/* a convex polygon filled, in the game's coordinates, within what may be drawn on */
void fbpolygon(p, n, index)
     XPoint* p;
     int n, index;
{
  int i, j, y, ymin = 1 << 30, ymax = -(1 << 30), xa, xb, x, x0, y0, x1, y1;

  for (i=0; i<n; i++) {
    y = SY(p[i].y);
    if (y < ymin) ymin = y;
    if (y > ymax) ymax = y;
  }
  if (ymin < cy0) ymin = cy0;
  if (ymax > cy1) ymax = cy1;
  for (y=ymin; y<=ymax; y++) {
    xa = 1 << 30;
    xb = -(1 << 30);
    for (i=0, j=n-1; i<n; j=i++) {
      x0 = SX(p[j].x); y0 = SY(p[j].y);
      x1 = SX(p[i].x); y1 = SY(p[i].y);
      if (y0 == y1) {
        if (y != y0) continue;
        if (x0 < xa) xa = x0;
        if (x0 > xb) xb = x0;
        if (x1 < xa) xa = x1;
        if (x1 > xb) xb = x1;
        continue;
      }
      if ((y < y0 && y < y1) || (y > y0 && y > y1)) continue;
      x = x0 + (int) ((long) (x1 - x0) * (y - y0) / (y1 - y0));
      if (x < xa) xa = x;
      if (x > xb) xb = x;
    }
    if (xa < cx0) xa = cx0;
    if (xb > cx1) xb = cx1;
    if (xa <= xb) {
      TOUCHX(y, xa, xb);
      fill(fb + (long) y * linelen + xa, PIX(index), xb - xa + 1);
    }
  }
}

/* shaded: a stretch of the picture: the overlay where it has anything, else the solids, else what is behind */
static void compose_c(d, o, b, f, bg, n)
     unsigned char *d, *o, *b, *f;
     int bg;
     long n;
{
  long i;

  for (i=0; i<n; i++)
    d[i] = o[i] != bg ? o[i] : b[i] ? b[i] : f[i];
}
#ifdef HAVE_FILL_V
void compose_v(unsigned char *d, unsigned char *o, unsigned char *b, unsigned char *f, int bg, long n);
__asm__(
"        .option push\n"
"        .option arch, +v\n"
"        .text\n"
"        .globl  compose_v\n"
"compose_v:\n"
"        blez    a5, 2f\n"
"1:      vsetvli t0, a5, e8, m8, ta, ma\n"
"        vle8.v  v8, (a2)\n"                /* the solids */
"        vle8.v  v16, (a3)\n"               /* behind them */
"        vmseq.vi v0, v8, 0\n"
"        vmerge.vvm v8, v8, v16, v0\n"
"        vle8.v  v16, (a1)\n"               /* the overlay */
"        vmseq.vx v0, v16, a4\n"            /* where it is empty */
"        vmerge.vvm v8, v16, v8, v0\n"
"        vse8.v  v8, (a0)\n"
"        add     a0, a0, t0\n"
"        add     a1, a1, t0\n"
"        add     a2, a2, t0\n"
"        add     a3, a3, t0\n"
"        sub     a5, a5, t0\n"
"        bnez    a5, 1b\n"
"2:      ret\n"
"        .option pop\n");
#endif
static void (*compose)() = compose_c;

extern void solidflush();

/* shaded: sky, and ground below the horizon, behind everything in the playing field */
static void farground()
{
  int y, bg = PIX(opt->cpi[COLOR_BG]), hy = SY(251);

  memset(far, bg, fblen);
  if (wx1 - wx0 < wid - 1)              /* (the playing field is known) */
    for (y=wy0; y<=wy1; y++)
      if (y >= hy)
        memset(far + (long) y * linelen + wx0, GROUND, wx1 - wx0 + 1);
  for (y=0; y<hei; y++) {
    lo[2][y] = 0;
    hi[2][y] = wid - 1;
  }
}

/* shaded: show the frame: of every line, what any layer changed */
static void present()
{
  int y, a, b, k, bg = PIX(opt->cpi[COLOR_BG]);
  int sx0 = cx0, sy0 = cy0, sx1 = cx1, sy1 = cy1, sl = layer, sv = drawv;
  long off;

  if (!shaded) return;
  fblayer(1);
  solidflush();
  cx0 = sx0; cy0 = sy0; cx1 = sx1; cy1 = sy1;
  drawv = sv;
  fblayer(sl);
  for (y=0; y<hei; y++) {
    a = lo[0][y];
    b = hi[0][y];
    for (k=1; k<4; k++) {
      if (lo[k][y] < a) a = lo[k][y];
      if (hi[k][y] > b) b = hi[k][y];
    }
    if (a > b) continue;
    off = (long) y * linelen;
    compose(screen + off + a, ovl + off + a, back + off + a, far + off + a, bg, (long) (b - a + 1));
    if (lo[1][y] <= hi[1][y])           /* the solids go again */
      fill(back + off + lo[1][y], 0, (long) (hi[1][y] - lo[1][y] + 1));
    lo[3][y] = lo[1][y];
    hi[3][y] = hi[1][y];
    lo[0][y] = lo[1][y] = lo[2][y] = 32767;
    hi[0][y] = hi[1][y] = hi[2][y] = -1;
  }
}

static struct { char* name; int r, g, b; } colornames[] = {
  {"black", 0, 0, 0}, {"white", 255, 255, 255}, {"red", 255, 0, 0},
  {"green", 0, 255, 0}, {"blue", 0, 0, 255}, {"yellow", 255, 255, 0},
  {"cyan", 0, 255, 255}, {"magenta", 255, 0, 255}, {"skyblue", 135, 206, 235},
  {"gray50", 127, 127, 127}, {"grey50", 127, 127, 127}, {"gray", 190, 190, 190},
  {"orange", 255, 165, 0}, {NULL, 0, 0, 0}};

static void namedcolor(name, rgb)
     char* name;
     int* rgb;
{
  int i;
  unsigned int v;

  rgb[0] = rgb[1] = rgb[2] = 255;
  if (name[0] == '#' && strlen(name) == 7 && sscanf(name+1, "%x", &v) == 1) {
    rgb[0] = v >> 16 & 255;
    rgb[1] = v >> 8 & 255;
    rgb[2] = v & 255;
    return;
  }
  for (i=0; colornames[i].name; i++)
    if (!strcmp(name, colornames[i].name)) {
      rgb[0] = colornames[i].r;
      rgb[1] = colornames[i].g;
      rgb[2] = colornames[i].b;
      return;
    }
}

/* every colour has its fading_colors places in the palette, the first the colour itself */
static void setcolormap()
{
  struct fb_cmap cm;
  int i, j, rgb[3], n;
  float factor;

  if (opt->fading_colors < 1) opt->fading_colors = 8;
  if (opt->fading_colors > 10) opt->fading_colors = 10;
  if (opt->mono) {
    opt->fading_colors = 1;
    for (i=0; i<MAX_COLORS; i++)
      opt->cname[i] = i == COLOR_BG ? "black" : "white";
  }
  for (i=0; i<MAX_COLORS; i++) {
    opt->cpi[i] = i * opt->fading_colors;
    namedcolor(opt->cname[i], rgb);
    for (j=0; j<opt->fading_colors; j++) {
      factor = opt->fading_colors > 1 ?
        1.0 - 0.5*j/(opt->fading_colors-1) : 1.0;
      n = opt->cpi[i] + j;
      pr[n] = (int) (factor * rgb[0]) * 257;
      pg[n] = (int) (factor * rgb[1]) * 257;
      pb[n] = (int) (factor * rgb[2]) * 257;
    }
  }
  pr[GROUND - PBASE] = 0; pg[GROUND - PBASE] = 0x2800; pb[GROUND - PBASE] = 0x1000;
  if (isfile) return;
  cm.start = 0; cm.len = 256; cm.red = oldr; cm.green = oldg; cm.blue = oldb;
  cm.transp = NULL;
  havecmap = !ioctl(fbfd, FBIOGETCMAP, &cm);
  cm.start = PBASE; cm.len = MAX_COLORS * 10 + 1;
  cm.red = pr; cm.green = pg; cm.blue = pb;
  if (ioctl(fbfd, FBIOPUTCMAP, &cm))
    perror("the frame buffer's palette");
}

static void leave()
{
  struct fb_cmap cm;
  struct timeval now;
  double secs;
  FILE* f;
  int i;
  char* name;

  if (fb == NULL) return;
  if (getenv("CBZONE_STATS")) {
    gettimeofday(&now, 0);
    secs = now.tv_sec - began.tv_sec + (now.tv_usec - began.tv_usec) * 1e-6;
    fprintf(stderr, "%ld frames in %.1f s: %.1f a second\n", frames, secs,
            secs > 0 ? frames / secs : 0.0);
  }
  if (isfile) {                         /* the palette beside the picture */
    name = getenv("CBZONE_FBPAL");
    if (name != NULL && (f = fopen(name, "w")) != NULL) {
      for (i=0; i<256; i++)
        fprintf(f, "%d %d %d\n", i < PBASE ? 0 : pr[i-PBASE] >> 8,
                i < PBASE ? 0 : pg[i-PBASE] >> 8, i < PBASE ? 0 : pb[i-PBASE] >> 8);
      fclose(f);
    }
  }
  else {
    memset(screen, 0, fblen);
    if (havecmap) {
      cm.start = 0; cm.len = 256; cm.red = oldr; cm.green = oldg;
      cm.blue = oldb; cm.transp = NULL;
      ioctl(fbfd, FBIOPUTCMAP, &cm);
    }
  }
  if (ttyfd >= 0) ioctl(ttyfd, KDSETMODE, KD_TEXT);
  if (havetio) tcsetattr(0, TCSANOW, &oldtio);
  fb = NULL;
}

static void onsignal(sig)
     int sig;
{
  leave();
  _exit(0);
}

void gprinqconfig(argc, argv)
     int* argc;
     char* argv[];
{
  static char* defaults[MAX_COLORS] = {
    "black", "skyblue", "skyblue", "skyblue", "skyblue", "gray50", "gray50",
    "gray50", "red", "red", "red", "green", "green", "green", "green", "green",
    "green", "yellow", "yellow"};
  struct fb_var_screeninfo v;
  struct fb_fix_screeninfo f;
  struct termios tio;
  char* name;
  int i;

  opt->delay = DELAY;
  opt->mblocks = MBLOCKS;
  opt->mlanders = MLANDERS;
  opt->mtanks = MTANKS;
  opt->mmissiles = MMISSILES;
  opt->msalvos = MSALVOS;
  opt->loud = True;
  opt->output = True;
  opt->fullscreen = True;
  opt->max_colors = 16;
  opt->fading_colors = 8;
  for (i=0; i<MAX_COLORS; i++)
    opt->cname[i] = defaults[i];
  parseopt(*argc, argv, True);

  name = getenv("CBZONE_FB");
  if (name == NULL) name = "/dev/fb0";
  if ((fbfd = open(name, O_RDWR | O_CREAT, 0644)) < 0) {
    perror(name);
    exit(1);
  }
  if (ioctl(fbfd, FBIOGET_VSCREENINFO, &v) ||
      ioctl(fbfd, FBIOGET_FSCREENINFO, &f)) {
    isfile = True;                      /* a picture in a file */
    wid = linelen = 1024;
    hei = 768;
    fblen = (long) linelen * hei;
    if (ftruncate(fbfd, fblen)) {
      perror(name);
      exit(1);
    }
  }
  else {
    if (v.bits_per_pixel != 8) {
      printf("%s: a frame buffer of 8 bits a pixel is wanted.\n", name);
      exit(1);
    }
    wid = v.xres;
    hei = v.yres;
    linelen = f.line_length;
    fblen = (long) linelen * hei;
  }
  screen = fb = mmap(0, fblen, PROT_READ | PROT_WRITE, MAP_SHARED, fbfd, 0);
  if (fb == MAP_FAILED) {
    perror("mmap");
    exit(1);
  }
  if (getenv("CBZONE_SHADED") != NULL) {
    ovl = malloc(fblen);
    back = calloc(fblen, 1);
    far = malloc(fblen);
    if (ovl != NULL && back != NULL && far != NULL && hei <= MAXLINES) {
      int y, k;
      shaded = True;
      fb = ovl;
      for (y=0; y<hei; y++)
        for (k=0; k<4; k++) {
          lo[k][y] = 32767;
          hi[k][y] = -1;
        }
    }
  }
  ox = (wid - 950 * XM / XD) / 2;
  oy = (hei - 660 * YM / YD) / 2;
  if (ox < 0) ox = 0;
  if (oy < 0) oy = 0;
  cx0 = cy0 = 0;
  cx1 = wx1 = wid - 1;
  cy1 = wy1 = hei - 1;
#ifdef HAVE_FILL_V
  if ((getauxval(AT_HWCAP) & (1UL << ('v' - 'a'))) && !getenv("CBZONE_NOVECTOR")) {
    fill = fill_v;
    compose = compose_v;
  }
#endif
  demo = getenv("CBZONE_DEMO") != NULL;

  /* the console's text and cursor off the screen meanwhile, and the keys as they come */
  if (!isfile && (ttyfd = open("/dev/tty0", O_RDWR)) >= 0)
    ioctl(ttyfd, KDSETMODE, KD_GRAPHICS);
  if (!tcgetattr(0, &oldtio)) {
    havetio = True;
    tio = oldtio;
    tio.c_lflag &= ~(ICANON | ECHO | ISIG);
    tio.c_cc[VMIN] = 0;
    tio.c_cc[VTIME] = 0;
    tcsetattr(0, TCSANOW, &tio);
  }
  atexit(leave);
  signal(SIGINT, onsignal);
  signal(SIGTERM, onsignal);
  signal(SIGHUP, onsignal);
  gettimeofday(&began, 0);

  setcolormap();
  drawv = PIX(opt->cpi[COLOR_FG]);
  textv = PIX(opt->cpi[COLOR_TEXT]);
  textbg = PIX(opt->cpi[COLOR_BG]);
  clearentirescreen();
}

/* the fonts are the built-in one at three sizes */
Font gprloadfontfile(name)
     char* name;
{
  if (!strcmp(name, CONTROLFONT)) return 1;
  if (!strcmp(name, TITLEFONT)) return 2;
  if (!strcmp(name, GAMEOVERFONT)) return 4;
  return 3;
}

void gprsettextfont(f)
     Font f;
{
  font = f;
}

void printstring(x, y, string, nchars)
     int x, y;
     char* string;
     int nchars;
{
  static int scales[] = {1, 1, 2, 1, 3};
  static int advances[] = {8, 6, 14, 8, 20};
  int s = scales[font], adv = advances[font];
  int sx = SX(x), sy = SY(y) - 10 * s;
  int i, r, q, c;
  const unsigned char* g;

  for (i=0; i<nchars; i++, sx+=adv) {
    c = string[i] & 127;
    fillrect(sx, sy, adv, 12 * s, textbg);
    if (c == 127) continue;
    g = fbfont[c];
    for (r=0; r<12; r++)
      for (q=0; q<6; q++)
        if (g[r] & (0x80 >> q))
          fillrect(sx + q * s, sy + r * s, s, s, textv);
  }
}

void polyline(points, number)
     XPoint *points;
     int number;
{
  int i;

  for (i=1; i<number; i++)
    line(SX(points[i-1].x), SY(points[i-1].y), SX(points[i].x), SY(points[i].y));
}

void multiline(segments, number)
     XSegment *segments;
     int number;
{
  int i;

  for (i=0; i<number; i++)
    line(SX(segments[i].x1), SY(segments[i].y1),
         SX(segments[i].x2), SY(segments[i].y2));
}

void drawrectangle(x, y, width, height)
     int x, y, width, height;
{
  int x0 = SX(x), y0 = SY(y), x1 = x0 + width*XM/XD, y1 = y0 + height*YM/YD;

  line(x0, y0, x1, y0);
  line(x0, y1, x1, y1);
  line(x0, y0, x0, y1);
  line(x1, y0, x1, y1);
}

void bitblt(window)
     Window_t *window;
{
  xorrect(SX(window->base.x), SY(window->base.y),
          (int) window->size.x*XM/XD, (int) window->size.y*YM/YD,
          PIX(opt->cpi[COLOR_TEXT]) ^ PIX(opt->cpi[COLOR_BG]));
}

void clearrectangle(window, dsto)
     Window_t *window;
     Position_t *dsto;
{
  fillclip(SX(dsto->x), SY(dsto->y),
           (int) window->size.x*XM/XD, (int) window->size.y*YM/YD,
           PIX(opt->cpi[COLOR_BG]));
}

void gprsetclippingactive(flag)
     Bool flag;
{
  if (flag) {
    cx0 = wx0; cy0 = wy0; cx1 = wx1; cy1 = wy1;
  }
  else {
    cx0 = cy0 = 0;
    cx1 = wid - 1;
    cy1 = hei - 1;
  }
}

void gprsetclipwindow(window)
     Window_t *window;
{
  wx0 = SX(window->base.x);
  wy0 = SY(window->base.y);
  wx1 = wx0 + (int) window->size.x*XM/XD - 1;
  wy1 = wy0 + (int) window->size.y*YM/YD - 1;
  if (wx0 < 0) wx0 = 0;
  if (wy0 < 0) wy0 = 0;
  if (wx1 > wid - 1) wx1 = wid - 1;
  if (wy1 > hei - 1) wy1 = hei - 1;
  if (shaded)
    farground();
}

void tonetime()
{
  if (opt->loud && havetio)
    if (write(1, "\a", 1) < 0)
      ;
}

/* once a frame */
void timeclock(tval)
     struct timeval* tval;
{
  frames++;
  present();
  gettimeofday(tval, 0);
}

void gprinqcursor(posn)
     Position_t *posn;
{
  *posn = stick;
}

void gprsetcursorposition(posn)
     Position_t *posn;
{
  stick = *posn;
}

Bool paused = False;

static long now_ms()
{
  struct timeval t;

  gettimeofday(&t, 0);
  return t.tv_sec * 1000L + t.tv_usec / 1000;
}

/* the next key: 0 none; 257 to 260 the arrows up, down, right, left */
static int nextkey()
{
  static unsigned char buf[64];
  static int n = 0, at = 0;
  int c;

  if (at >= n) {
    at = 0;
    n = havetio ? read(0, buf, sizeof(buf)) : 0;
    if (n <= 0) {
      n = 0;
      return 0;
    }
  }
  c = buf[at++];
  if (c == 27 && at + 1 < n && (buf[at] == '[' || buf[at] == 'O')) {
    c = buf[at+1];
    at += 2;
    return c >= 'A' && c <= 'D' ? c - 'A' + 257 : 0;
  }
  return c;
}

Bool gprcondeventwait(key, posn)
     char* key;
     Position_t *posn;
{
  static long turnuntil = 0;
  static char release = 0;
  Bool return_val = False;
  int c;

  if (release) {                        /* the button of the last call let go */
    *key = release;
    release = 0;
    *posn = stick;
    return True;
  }
  while (!return_val) {
    c = nextkey();
    if (paused) {
      if (c)
        paused = False;
      else
        usleep(20000);
      continue;
    }
    if (!c) break;
    switch (c) {
    case 257: case 'w': case 'W': case 'k':
      stick.y -= 28;
      break;
    case 258: case 's': case 'S': case 'j':
      stick.y += 28;
      break;
    case 259: case 'd': case 'D': case 'l':
      stick.x = stick.x > 500 ? stick.x + 40 : 500 + 80;
      turnuntil = now_ms() + 600;
      break;
    case 260: case 'a': case 'A': case 'h':
      stick.x = stick.x < 500 ? stick.x - 40 : 500 - 80;
      turnuntil = now_ms() + 600;
      break;
    case ' ': case 'f': case 'F': case '\r': case '\n':
      *key = 'a';
      return_val = True;
      break;
    case 'x': case 'X':
      *key = 'b';
      return_val = True;
      break;
    case 't': case 'T':
      *key = 'c';
      return_val = True;
      break;
    case 'p': case 'P':
      paused = True;
      break;
    case 'r': case 'R':
      *key = 'R';
      return_val = True;
      break;
    case '\003': case 'q': case 'Q':
      *key = 'Q';
      return_val = True;
      break;
    }
  }
  if (stick.x != 500 && now_ms() > turnuntil)
    stick.x = 500;                      /* the turn's key let go */
  if (stick.x < 500 - 240) stick.x = 500 - 240;
  if (stick.x > 500 + 240) stick.x = 500 + 240;
  if (stick.y < 355 - 168) stick.y = 355 - 168;
  if (stick.y > 355 + 168) stick.y = 355 + 168;
  *posn = stick;
  if (return_val && *key >= 'a' && *key <= 'c')
    release = *key - 'a' + 'A';
  return return_val;
}

void gprsettextvalue(index)
     int index;
{
  textv = PIX(index);
}

void gprsettextbackgroundvalue(index)
     int index;
{
  textbg = PIX(index);
}

void gprsetdrawvalue(index)
     int index;
{
  drawv = PIX(index);
}

static void circle(center, radius, filled)
     Position_t *center;
     int radius;
     Bool filled;
{
  int xc = SX(center->x), yc = SY(center->y), r = radius * XM / XD;
  int x = r, y = 0, err = 1 - r;

  while (x >= y) {
    if (filled) {
      line(xc - x, yc + y, xc + x, yc + y);
      line(xc - x, yc - y, xc + x, yc - y);
      line(xc - y, yc + x, xc + y, yc + x);
      line(xc - y, yc - x, xc + y, yc - x);
    }
    else {
      point(xc + x, yc + y); point(xc - x, yc + y);
      point(xc + x, yc - y); point(xc - x, yc - y);
      point(xc + y, yc + x); point(xc - y, yc + x);
      point(xc + y, yc - x); point(xc - y, yc - x);
    }
    y++;
    if (err < 0)
      err += 2 * y + 1;
    else {
      x--;
      err += 2 * (y - x) + 1;
    }
  }
}

void gprcircle(center, radius)
     Position_t *center;
     int radius;
{
  circle(center, radius, False);
}

void gprcirclefilled(center, radius)
     Position_t *center;
     int radius;
{
  circle(center, radius, True);
}

void clearentirescreen()
{
  int sl = layer;

  fbcleared++;
  fblayer(0);
  fillrect(0, 0, wid, hei, PIX(opt->cpi[COLOR_BG]));
  if (shaded)
    farground();
  fblayer(sl);
}

void flushwindow()
{
  present();
}

void waitforkey(c)
     char c;
{
  int k;

  present();
  if (demo || !havetio) {
    if (!getenv("CBZONE_FAST"))
      sleep(3);
    return;
  }
  while (nextkey())                     /* out with the old */
    ;
  while (1) {
    k = nextkey();
    if (k == 3)
      exit(0);
    if (k && (!c || k == c))
      return;
    usleep(20000);
  }
}

void putpixmap(i, p)
     int i;
     int* p;
{
  int x0 = SX(p[0]), y0 = SY(p[1]), x, y, bpl = (bmaps[i].width + 7) / 8;
  int fg = PIX(opt->cpi[bmaps[i].color]), bg = PIX(opt->cpi[COLOR_BG]);

  for (y=0; y<bmaps[i].height; y++)
    for (x=0; x<bmaps[i].width; x++)
      if (x0 + x >= cx0 && x0 + x <= cx1 && y0 + y >= cy0 && y0 + y <= cy1) {
        TOUCHX(y0 + y, x0 + x, x0 + x);
        fb[(long) (y0 + y) * linelen + x0 + x] =
          bmaps[i].bits[y * bpl + x / 8] >> (x & 7) & 1 ? fg : bg;
      }
}

void removepixmap(i, p)
     int i;
     int* p;
{
  fillclip(SX(p[0]), SY(p[1]), bmaps[i].width, bmaps[i].height,
           PIX(opt->cpi[COLOR_BG]));
}
