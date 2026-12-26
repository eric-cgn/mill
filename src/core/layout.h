/* Flow a parsed page into lines of styled runs, for a given width. Text measuring
   is supplied by the platform (QuickDraw on the Mac, fixed metrics in tests). */
#ifndef MILL_LAYOUT_H
#define MILL_LAYOUT_H

#include "html.h"

/* A style's font is a Mac font number, or one of these two for the platform to resolve: the
   proportional font (most text) and the fixed font (PRE, TT, CODE, KBD, SAMP); the settings
   choose them. QuickDraw face bits follow. */
enum { FONT_PROP = 0x7FF0, FONT_FIXED = 0x7FF1 };
enum { FACE_BOLD = 1, FACE_ITALIC = 2, FACE_UNDERLINE = 4 };
/* Bits QuickDraw doesn't use, to take off before TextFace (FACE_QD keeps what it does):
   text on a dark background (a BGCOLOR under half bright), drawn white; struck through
   (STRIKE); and raised or lowered (SUP, SUB), by layout_shift */
#define FACE_INVERSE 0x80
#define FACE_STRIKE 0x40
#define FACE_SUP 0x20
#define FACE_SUB 0x10
#define FACE_QD 0x0F

typedef struct { short font, size; unsigned char face; } MStyle;

typedef struct {
    /* A width depends only on the text and the style, and not on the style's underline or
       the bits above FACE_QD: layout measures a word once, and a table once, wherever it is */
    long (*text_width)(void *ctx, const MStyle *s, const char *text, long len);
    void (*font_metrics)(void *ctx, const MStyle *s, short *ascent, short *descent, short *leading);
    /* An image's size once it has loaded (returns 1), else 0; may be NULL */
    int (*image_size)(void *ctx, long node, short *w, short *h);
    /* A form control's size and its height above the baseline; returns 0 if it isn't shown
       (hidden fields); may be NULL */
    int (*control_size)(void *ctx, long node, short *w, short *h, short *ascent);
    void *ctx;
    /* How far along it is, 0 to 100, each time that changes; returns nonzero to stop.
       May be NULL. */
    int (*progress)(void *ctx, int percent);
    /* The font number of an installed font by name (FACE=), or -1 if there isn't one; may be NULL */
    int (*font_by_name)(void *ctx, const char *name);
    /* Page zoom: every size and distance is this over 9 (9 or 0 is normal, 3 is a third, and 36 is
       4 times), rounded. Text doesn't go below 9 points. The platform sets it from HTML 3.2's size
       ladder, 9, 10, 12, 14, 18, 24, 36, and below normal from 3, 5, 6, 7, 8. */
    short zoom;
    /* with zoom, scale only the text's sizes: distances and images stay at normal size */
    char text_only;
    /* 1 if text in the style is always as wide as its pieces added up (each character a
       whole number of pixels, as in a font at a size it has a strike of), so a run that grows
       by a word needn't be measured again whole; 0 if not (a scaled font). May be NULL: never. */
    int (*adds_up)(void *ctx, const MStyle *s);
    /* With margins set, the page's margins are margin_w at the sides and margin_h at the top
       and bottom (a FRAME's MARGINWIDTH and MARGINHEIGHT), zoomed; otherwise 8 pixels */
    char margins;
    short margin_w, margin_h;
} Metrics;

enum { RUN_TEXT, RUN_GEN, RUN_RULE, RUN_IMAGE, RUN_CONTROL, RUN_MARK, RUN_FRAME };

/* RUN_MARK: a bullet drawn as a shape in a box width wide (x, width), on the line's baseline:
   face is MARK_DISC, MARK_CIRCLE, or MARK_SQUARE (UL TYPE); font and size are the item's text style */
enum { MARK_DISC, MARK_CIRCLE, MARK_SQUARE };

/* RUN_FRAME is an IFRAME, placed as an image is: WIDTH and HEIGHT, 300 by 150 if they're not
   given, and a border of 1 unless FRAMEBORDER is 0. Its own page shows in it, so what's inside
   the tag (for browsers without IFRAMEs) isn't laid out, and neither is NOFRAMES's.
   RUN_IMAGE and RUN_CONTROL: text is the IMG (or INPUT, SELECT, TEXTAREA, BUTTON) node, size its
   height, font its height above the baseline, and face an image's border width.
   color is the run's FONT COLOR, an index into Layout.col, or 0 for the page's text color,
   or for a link the link color. back is the BGCOLOR of the table cell it's in, or 0 for
   the page's. */
typedef struct {
    long text;          /* offset into Doc.text (RUN_TEXT) or Layout.gen (RUN_GEN) */
    short len;
    short x, width;
    short font, size;
    unsigned char face, kind;
    short link;         /* 1-based index into Layout.links, 0 for none */
    unsigned char color, back;
} Run;

typedef struct {
    long y;
    short height, ascent;
    long first, count;  /* runs */
} MLine;

/* A frame or a fill: table and cell borders, and cells' BGCOLORs. A frame's thick is its
   width. A fill's color is its BGCOLOR, an index into Layout.col, and thick says what it is
   at 1 bit: 0 black (a dark BGCOLOR), -1 white (a light cell inside a dark one), -2 none.
   A fill comes after the fills inside it, so fills are drawn last to first, before any
   frames. */
typedef struct { long y; short x, w, h; signed char thick; unsigned char color; } Box;

typedef struct { char *name; long y; } Anchor;

/* The page's colors, which runs and boxes give by index. rgb holds them as 0xRRGGBB from
   index 1, n - 1 of them: 0 is none, and there are at most 255. text, bg, link, and vlink
   are BODY's TEXT, BGCOLOR, LINK, and VLINK. */
typedef struct {
    long *rgb;
    long n, cap;
    unsigned char text, bg, link, vlink;
    unsigned char *seen;    /* for each link, nonzero if it's been visited: the platform's to fill in */
} PageColors;

/* How many entries of each of the Layout's lists a layout used (and measured tables), so
   the next layout of the same page can start with room for that many */
enum { ROOM_LINES, ROOM_RUNS, ROOM_GEN, ROOM_LINKS, ROOM_ANCHORS, ROOM_BOXES, ROOM_TABLES, ROOM_KINDS };
typedef struct { long n[ROOM_KINDS]; } LayoutRoom;

typedef struct {
    MLine *lines; long nlines, cap_lines;   /* sorted by y; table cells sit side by side */
    Run *runs; long nruns, cap_runs;
    char *gen; long gen_len, cap_gen;
    char **links; long nlinks, cap_links;
    Anchor *anchors; long nanchors, cap_anchors;
    Box *boxes; long nboxes, cap_boxes;
    PageColors col;
    long height;
    short width, tallest;                   /* tallest line, for finding the lines near a y */
    LayoutRoom used;
} Layout;

/* Returns 0, -1 when out of memory, or -2 when progress said to stop */
int layout_doc(Layout *L, const Doc *d, const Metrics *m, short width);
/* The same, with room in each list at the start for what room says (a past layout's used,
   for the same page), or with NULL, for what the page seems to need */
int layout_doc_room(Layout *L, const Doc *d, const Metrics *m, short width, const LayoutRoom *room);
void layout_free(Layout *L);
/* How many pixels up a run of this size and face is drawn off the baseline: raised for SUP,
   negative for SUB, else 0 */
short layout_shift(short size, unsigned char face);
/* The run under a point in page coordinates, or NULL */
const Run *layout_hit(const Layout *L, long y, short x);
/* The first line that could reach y; draw from here while lines start above the bottom */
long layout_line_at(const Layout *L, long y);

#endif
