/* Color. Mill decides once, at launch, whether to draw in color (color_init): Color
   QuickDraw is there, the main screen has more than 1 bit a pixel, and the Color setting
   isn't Off. Otherwise everything is drawn as on a Plus. */
#ifndef MILL_COLOR_H
#define MILL_COLOR_H

#include "core/layout.h"
#include "mac_plugin.h"

extern Boolean color_on;        /* Mill draws in color */
extern short screen_depth;      /* the main screen's bits a pixel, at launch */

/* Decide at launch, once the Plug-Ins are read, where sys_color says color is possible */
void color_init(void);
/* A browser window on a color screen */
WindowPtr color_window(const Rect *r, WindowPtr behind);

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
