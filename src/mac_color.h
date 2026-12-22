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

/* MillHost.ColorRamp */
pascal void h_color_ramp(const RGBColor *fore, const RGBColor *back, short count, long *pixels);

#endif
