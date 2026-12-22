/* How Mill draws: its image stage, which makes and draws images. It's Mill's own black and
   white one, as on a Plus, unless Mill decides at launch to draw in color. Then color_init
   (mac_color.c) points it at the color stage. mac_color.c is a segment of its own, which a
   Mac drawing in black and white never loads. */
#ifndef MILL_SCREEN_H
#define MILL_SCREEN_H

#include "core/image.h"
#include "MillPlugIn.h"

/* An icon for the image stage: the icons at id in the open resource files (the System
   file is always among them), or, with data set, the one icon of type that data holds */
typedef struct {
    short id;
    OSType type;
    const unsigned char *data;
    long len;
} IconFamily;

/* The image stage. Mill holds each image as an Image the stage made, and reads only its
   size and whether it has a mask. Each call that makes one returns 0, -1 for one it won't
   make, or IMAGE_NO_MEMORY. */
typedef struct {
    /* Nonzero: decoders give it RGB where they have it (core/picture.h, PicSink) */
    char rgb;
    /* An image being made, as core/image.h's canvas calls are */
    int (*begin)(void **c, short w, short h, short sw, short sh);
    int (*source)(void *c, short sw, short sh);
    void (*rect)(void *c, short x, short y, short w, short h, short kind, const unsigned char *px, const unsigned char *opaque);
    int (*finish)(void *c, int photo, Image *out);
    void (*end)(void *c);
    /* Draw into in, in the current port, over the page already drawn there */
    void (*draw)(const Image *b, const Rect *in);
    void (*dispose)(Image *b);
    /* An icon, from the member of its family that this stage draws */
    int (*icon)(const IconFamily *f, Image *out);
    /* One of Mill's own 1-bit images (the splash) made into this stage's: it takes b over */
    int (*bitmap)(Image *b);
} ImageStage;

extern ImageStage stage;

/* Mill's own 1-bit stage's drawing, which the color stage uses for a port that isn't in color */
void mono_draw(const Image *b, const Rect *in);
/* Mill's own 1-bit stage's icons: the family's 'ics#', or data's 'ics#', 'ICN#', 'ICON', or 'SICN' */
int mono_icon(const IconFamily *f, Image *out);

#endif
