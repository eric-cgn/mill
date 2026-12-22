/* Color. Mill decides once, at launch, whether to draw in color (color_init, mac_init.c):
   Color QuickDraw is there, the main screen has more than 1 bit a pixel, and a Plug-In
   with a picture stage is installed (MillPlugIn.h, Picture stages). Otherwise everything
   is drawn as on a Plus, and none of mac_color.c, a segment of its own, is loaded. */
#ifndef MILL_COLOR_H
#define MILL_COLOR_H

#include "core/image.h"
#include "core/layout.h"
#include "mac_plugin.h"

extern Boolean color_on;        /* Mill draws in color */
extern Plug *stage_plug;        /* the Plug-In whose stage makes and draws pictures; NULL: Mill's own 1-bit one */
extern short screen_depth;      /* the main screen's bits a pixel, at launch */

/* Decide at launch, once the Plug-Ins are read, where sys_color says color is possible */
void color_init(void);
/* A browser window on a color screen */
WindowPtr color_window(const Rect *r, WindowPtr behind);

/* Pictures go to the stage in use, through these (mac_plugin.c). They're Mill's own 1-bit
   stage, core/image.h's canvas and Bitmap1, unless color_init sets them to a Plug-In's,
   through millStage. A Bitmap1 is then a MillPicture as the Plug-In keeps it. pic_draw is
   NULL for Mill's own, which draw_picture draws itself. pic_import, NULL for Mill's own,
   gives a picture of Mill's own made in 1 bit (an icon, the splash) to the Plug-In's
   stage: 0, or IMAGE_NO_MEMORY, and the 1-bit one is freed either way. */
extern int (*pic_begin)(void **c, short w, short h, short sw, short sh);
extern int (*pic_source)(void *c, short sw, short sh);
extern void (*pic_rect)(void *c, short x, short y, short w, short h, short kind, const unsigned char *px, const unsigned char *opaque);
extern int (*pic_finish)(void *c, int photo, Bitmap1 *out);
extern void (*pic_end)(void *c);
extern void (*pic_free)(Bitmap1 *b);
extern void (*pic_draw)(const Bitmap1 *b, const Rect *in);
extern int (*pic_import)(Bitmap1 *b);
/* A Mac icon resource in color, as the stage makes it: type 'ics8', 'ics4', 'icl8', 'icl4',
   or 'cicn', and mask, if not NULL, the 'ics#' or 'ICN#' it takes its mask from. 0, -1 if
   the stage doesn't draw it, or IMAGE_NO_MEMORY. Only while stage_plug is set. */
int color_icon(OSType type, const void *data, long len, const void *mask, Bitmap1 *out);
/* The System's color icon at id ('ics8', or 'ics4' on a screen of 16 colors or fewer, or
   without one), with the mask of mask, its 'ics#': 0, -1 if there's none, or IMAGE_NO_MEMORY */
int color_system_icon(short id, Handle mask, Bitmap1 *out);

/* Drawing a page in color (draw_page, when its layout kept colors). Each sets the port's
   foreground color only when it changes. color_page sets the background to the page's and
   forgets the last foreground. color_run is for run k: a form control is drawn black on
   white, and the next run gets the page's background back. color_box is for a box's
   fill, and false if it has no color of its own. color_black is for frames. color_plain
   draws black on white (pictures, and the rest of the window once the page is drawn);
   color_page sets the page's background again after it. */
void color_page(const PageColors *pc);
void color_run(const PageColors *pc, const Run *r, long k);
Boolean color_box(const PageColors *pc, long i);
void color_black(void);
void color_plain(void);
/* A run drawn by the font Plug-In: its color, the color behind it, and the screen's depth */
void color_font(MillFontParams *p);
/* Which of a page's links have been visited: those in the window's history (n entries,
   each starting with its address) */
void color_links(Layout *L, const char *page, char *const *history, short n);

/* MillHost.ColorRamp */
pascal void h_color_ramp(const RGBColor *fore, const RGBColor *back, short count, long *pixels);

#endif
