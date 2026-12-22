/* How Mill draws: its image stage, which makes and draws images, and its paint, which colors
   the page as draw_page draws it. Both are Mill's own black and white, as on a Plus, unless
   color_choose (mac_init.c) decides at launch that Mill draws in color. Then color_init
   (mac_color.c) points them at color's, and nothing else in Mill asks which it is.
   mac_color.c is a segment of its own, which a Mac drawing in black and white never loads. */
#ifndef MILL_SCREEN_H
#define MILL_SCREEN_H

#include "core/image.h"
#include "core/layout.h"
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
    /* Nonzero: it draws in color, and ImageStart asks every format for RGB (mac_plugin.c) */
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

/* The paint: the colors of what draw_page draws. Mill's own draws in black and white,
   with white text on a dark table cell. */
typedef struct Paint {
    /* A browser window */
    WindowPtr (*window)(const Rect *r, WindowPtr behind);
    /* Once a page is laid out: which of its links have been visited, from the window's
       history (n entries, each starting with its address) */
    void (*links)(Layout *L, const char *page, char *const *history, short n);
    /* The page is about to be drawn: its background, which EraseRect fills */
    void (*page)(const Layout *L);
    /* Box i's fill (Box.thick 0 or less), at r in the window */
    void (*fill)(const Layout *L, long i, const Rect *r);
    /* The frames are next, in black */
    void (*frames)(void);
    /* Run k is next: its color. True if its text is white on a dark cell (srcBic). */
    Boolean (*run)(const Layout *L, long k);
    /* A run the font Plug-In draws: its colors, and the screen's depth (MillFontParams) */
    void (*font)(MillFontParams *p);
    /* The page is drawn: black on white again */
    void (*done)(void);
    /* MillHost.ColorRamp */
    pascal void (*ramp)(const RGBColor *fore, const RGBColor *back, short count, long *pixels);
    /* The paint to print with on port, a printer's, when backgrounds print */
    const struct Paint *(*print)(GrafPtr port);
} Paint;

extern const Paint *painter;
extern const Paint mono_paint;      /* Mill's own (mac_main.c) */

/* Mill's own 1-bit stage's drawing, which the color stage uses for a port that isn't in color */
void mono_draw(const Image *b, const Rect *in);
/* Mill's own 1-bit stage's icons: the family's 'ics#', or data's 'ics#', 'ICN#', 'ICON', or 'SICN' */
int mono_icon(const IconFamily *f, Image *out);

/* At launch, once the settings are read: color, if it's possible and the Color setting
   (General, on the Settings page) isn't Off (mac_init.c) */
void color_choose(void);
/* Draw in color on a main screen depth bits deep (mac_color.c) */
void color_init(short depth);
/* The font Plug-In's code: 'MPlg' 128, or in color 129 (Smooth Fonts) if the font file has it */
extern short font_code;

#endif
