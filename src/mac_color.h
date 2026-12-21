/* Color. Mill decides once, at launch, whether to draw in color (color_init, mac_init.c):
   Color QuickDraw is there, the main screen has more than 1 bit a pixel, and a Plug-In
   with a picture stage is installed (MillPlugIn.h, Picture stages). Otherwise everything
   is drawn as on a Plus, and none of mac_color.c, a segment of its own, is loaded. */
#ifndef MILL_COLOR_H
#define MILL_COLOR_H

#include "core/image.h"
#include "mac_plugin.h"

extern Boolean color_on;        /* Mill draws in color */
extern Plug *stage_plug;        /* the Plug-In whose stage makes and draws pictures; NULL: Mill's own 1-bit one */
extern short screen_depth;      /* the main screen's bits a pixel, at launch */

/* Decide at launch, once the Plug-Ins are read: mac_init.c */
void color_init(void);

/* Pictures go to the stage in use: Mill's own (core/image.h's canvas and Bitmap1), or
   stage_plug's, through millStage (mac_color.c). A Bitmap1 is a MillPicture: the 1-bit
   stage's, or as the Plug-In keeps it. */
int pstage_begin(void **c, short w, short h, short sw, short sh);
int pstage_source(void *c, short sw, short sh);
void pstage_palette(void *c, short n, const unsigned char *rgb);
void pstage_rect(void *c, short x, short y, short w, short h, short kind, const unsigned char *px, const unsigned char *opaque);
int pstage_finish(void *c, int photo, Bitmap1 *out);
void pstage_end(void *c);
void pstage_draw(const Bitmap1 *b, const Rect *in);
void pstage_free(Bitmap1 *b);
/* A picture of Mill's own (an icon, the splash) made in 1 bit, given to the Plug-In's
   stage as grays: 0, or IMAGE_NO_MEMORY; b is freed either way */
int pstage_from_bitmap(Bitmap1 *b);

#define stage_begin(c, w, h, sw, sh) (stage_plug ? pstage_begin(c, w, h, sw, sh) : canvas_new((ImageCanvas **)(c), w, h, sw, sh))
#define stage_source(c, sw, sh) (stage_plug ? pstage_source(c, sw, sh) : canvas_source(c, sw, sh))
#define stage_palette(c, n, rgb) (stage_plug ? pstage_palette(c, n, rgb) : canvas_palette(c, n, rgb))
#define stage_rect(c, x, y, w, h, k, px, op) (stage_plug ? pstage_rect(c, x, y, w, h, k, px, op) : canvas_rect(c, x, y, w, h, k, px, op))
#define stage_finish(c, photo, out) (stage_plug ? pstage_finish(c, photo, out) : canvas_finish(c, photo, out))
#define stage_end(c) (stage_plug ? pstage_end(c) : canvas_free(c))
#define stage_free(b) (stage_plug ? pstage_free(b) : image_free(b))

/* MillHost.ColorRamp */
pascal void h_color_ramp(const RGBColor *fore, const RGBColor *back, short count, long *pixels);

#endif
