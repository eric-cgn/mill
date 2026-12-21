/* Color Images: the color image stage (stage.c) and the icons it draws (icons.c). */
#ifndef COLOR_H
#define COLOR_H

#include "MillPlugIn.h"

typedef struct {
    MillPlugIn base;
    MillMethods methods;        /* filled in by PlugInNew (see MillPlugIn.h's rules) */
    Boolean ready;              /* the tables below are made, on the first image */
    CTabHandle clut8, clut4;    /* the standard 256- and 16-color tables ('clut' 8 and 4) */
    unsigned char dark[256];    /* a channel's darkness in sixteenths of a cube step, 0 to 80 */
} Color;

/* rowBytes of a MillPicture this stage made, with this bit set: 4-bit pixels in the
   standard 16-color table (an 'ics4' or 'icl4'), else 8-bit pixels in the 256-color one */
#define FOUR_BIT 0x4000

/* A 1-bit mask's row length for a picture w wide, as Mill's own stage has it */
#define MASK_ROW(w) ((short)(((w) + 15) / 16 * 2))

/* Get the tables ready: false without the memory */
Boolean color_ready(Color *me);
/* The standard 256-color table's index for a cube color, from each channel's darkness,
   0 (full) to 5 (none). The cube is entries 0 to 214, white first; its black is 255. */
#define CUBE(r, g, b) ((r) * 36 + (g) * 6 + (b) == 215 ? 255 : (r) * 36 + (g) * 6 + (b))

OSErr stage_call(MillPlugIn *self, MillStageParams *s);
OSErr icon_make(Color *me, MillStageParams *s);

#endif
