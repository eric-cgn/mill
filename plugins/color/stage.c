/* The color image stage (MillPlugIn.h, Picture stages). An image is dithered to the 216
   colors of the cube in the standard 256-color table, the colors Netscape Navigator and
   Internet Explorer call browser-safe, as its rows arrive. Only those 8-bit pixels are kept,
   at the size the image is drawn, and CopyBits maps them to the screen at any depth. Mill
   never changes the screen's colors.

   The dither is ordered (Bayer's 4 x 4 matrix): each pixel's threshold comes from where it
   is, so rows can come in any order, as an interlaced GIF's do, and nothing is carried from
   one pixel to the next. The nearest cube color is arithmetic on each channel. */
#include <string.h>
#include <Memory.h>
#include <Quickdraw.h>

#include "color.h"

#define MAX_SIDE 2048
#define MAX_PIXELS (256L * 1024)

/* An image being made: its pixels at the size it's drawn, and which source column and row
   lands where (each source pixel fills the target pixels whose centers fall in it, as in
   Mill's own stage) */
typedef struct {
    MillPicture pic;
    short sw, sh;
    short *xs, *ys;         /* source column/row -> first target column/row; sw+1 and sh+1 long */
} Canvas;

/* Bayer's matrix: each pixel's threshold, in sixteenths of a cube step */
static const unsigned char BAYER[4][4] = {
    { 0, 8, 2, 10 }, { 12, 4, 14, 6 }, { 3, 11, 1, 9 }, { 15, 7, 13, 5 }
};

Boolean color_ready(Color *me)
{
    short v;
    if (me->ready) return true;
    if (!me->clut8 && !(me->clut8 = GetCTable(8))) return false;
    if (!me->clut4 && !(me->clut4 = GetCTable(4))) return false;
    /* 80 is 5 steps of 16: a channel at 0 is 5 steps dark, at 255 none */
    for (v = 0; v < 256; v++) me->dark[v] = (unsigned char)(((255 - v) * 80L + 127) / 255);
    me->ready = true;
    return true;
}

static void *zeroed(const MillHost *host, long n)
{
    char *p = host->NewMem(n);
    if (p) memset(p, 0, n);
    return p;
}

/* Which target columns (or rows) each of n source ones fills, out of size */
static void spread(short *at, short n, short size)
{
    long i;
    for (i = 0; i <= n; i++) {
        long t = (i * size * 2 + n) / (2L * n);
        at[i] = (short)(t > size ? size : t);
    }
    at[n] = size;
}

static OSErr source_size(const MillHost *host, Canvas *c, short sw, short sh)
{
    short *xs, *ys;
    if (sw < 1 || sh < 1) return paramErr;
    xs = host->NewMem((sw + 1) * (long)sizeof(short));
    ys = host->NewMem((sh + 1) * (long)sizeof(short));
    if (!xs || !ys) { if (xs) host->FreeMem(xs); if (ys) host->FreeMem(ys); return memFullErr; }
    if (c->xs) host->FreeMem(c->xs);
    if (c->ys) host->FreeMem(c->ys);
    c->xs = xs; c->ys = ys;
    c->sw = sw; c->sh = sh;
    spread(xs, sw, c->pic.width);
    spread(ys, sh, c->pic.height);
    return noErr;
}

static void canvas_free(const MillHost *host, Canvas *c)
{
    if (c->pic.bits) host->FreeMem(c->pic.bits);
    if (c->pic.mask) host->FreeMem(c->pic.mask);
    if (c->xs) host->FreeMem(c->xs);
    if (c->ys) host->FreeMem(c->ys);
    host->FreeMem(c);
}

static OSErr begin(Color *me, MillStageParams *s)
{
    const MillHost *host = me->base.host;
    Canvas *c;
    OSErr err;
    short w = s->w, h = s->h;
    s->canvas = NULL;
    if (w < 1 || h < 1 || w > MAX_SIDE || h > MAX_SIDE || (long)w * h > MAX_PIXELS) return paramErr;
    if (!color_ready(me) || !(c = zeroed(host, sizeof *c))) return memFullErr;
    c->pic.width = w;
    c->pic.height = h;
    /* rows a multiple of 4 bytes, which CopyBits moves fastest; index 0 is white */
    c->pic.rowBytes = (short)((w + 3) & ~3);
    if (!(c->pic.bits = zeroed(host, (long)c->pic.rowBytes * h))) { canvas_free(host, c); return memFullErr; }
    if ((err = source_size(host, c, s->sw, s->sh)) != noErr) { canvas_free(host, c); return err; }
    s->canvas = c;
    return noErr;
}

/* Rows of source pixels at x, y, dithered into the target pixels each one fills */
static void put(Color *me, Canvas *c, MillStageParams *s)
{
    const MillHost *host = me->base.host;
    const unsigned char *px = s->pixels, *opaque = s->opaque, *dark = me->dark;
    short step = s->kind == millPixelsRGB ? 3 : 1, rb = c->pic.rowBytes, mrb = MASK_ROW(c->pic.width);
    short i, j;
    /* the first pixels say whether there's a mask: it starts covering nothing */
    if (opaque && !c->pic.mask && !(c->pic.mask = zeroed(host, (long)mrb * c->pic.height))) opaque = NULL;
    for (j = 0; j < s->h; j++) {
        long sy = (long)s->y + j, k = (long)j * s->w;
        short y0, y1;
        if (sy < 0 || sy >= c->sh || (y0 = c->ys[sy]) == (y1 = c->ys[sy + 1])) continue;
        for (i = 0; i < s->w; i++, k++) {
            long sx = (long)s->x + i;
            const unsigned char *p;
            short x0, x1, x, y, r, g, b;
            if (sx < 0 || sx >= c->sw || (x0 = c->xs[sx]) == (x1 = c->xs[sx + 1])) continue;
            if (opaque && !opaque[k]) continue;     /* the page shows through: white, and no mask */
            p = px + k * step;
            r = dark[p[0]];
            g = step == 3 ? dark[p[1]] : r;
            b = step == 3 ? dark[p[2]] : r;
            for (y = y0; y < y1; y++) {
                unsigned char *out = (unsigned char *)c->pic.bits + (long)y * rb;
                const unsigned char *t = BAYER[y & 3];
                for (x = x0; x < x1; x++) {
                    short d = t[x & 3];
                    out[x] = (unsigned char)CUBE((r + d) >> 4, (g + d) >> 4, (b + d) >> 4);
                }
                if (c->pic.mask) {
                    unsigned char *m = (unsigned char *)c->pic.mask + (long)y * mrb;
                    for (x = x0; x < x1; x++) m[x >> 3] |= 0x80 >> (x & 7);
                }
            }
        }
    }
}

/* Hand the image to Mill; its mask goes if it covers the whole box */
static OSErr finish(Color *me, Canvas *c, MillPicture *out)
{
    unsigned char *m = c->pic.mask;
    short x, y, mrb = MASK_ROW(c->pic.width);
    Boolean all = true;
    for (y = 0; m && all && y < c->pic.height; y++)
        for (x = 0; all && x < c->pic.width; x++) all = (m[(long)y * mrb + (x >> 3)] & (0x80 >> (x & 7))) != 0;
    if (m && all) { me->base.host->FreeMem(m); c->pic.mask = NULL; }
    *out = c->pic;
    c->pic.bits = c->pic.mask = NULL;   /* Mill's now, until millStageFree */
    return noErr;
}

static void draw(Color *me, const MillPicture *p, const Rect *in)
{
    PixMap pm;
    BitMap mask;
    GrafPtr port;
    RGBColor fore, back;
    if (!p->bits || !color_ready(me)) return;
    GetPort(&port);
    memset(&pm, 0, sizeof pm);
    pm.baseAddr = p->bits;
    pm.rowBytes = (short)((p->rowBytes & 0x3FFF & ~FOUR_BIT) | 0x8000);
    SetRect(&pm.bounds, 0, 0, p->width, p->height);
    pm.hRes = pm.vRes = 72L << 16;
    pm.pixelSize = pm.cmpSize = p->rowBytes & FOUR_BIT ? 4 : 8;
    pm.cmpCount = 1;
    pm.pmTable = p->rowBytes & FOUR_BIT ? me->clut4 : me->clut8;
    /* CopyBits colors a picture with the port's colors unless they're black and white:
       set them so, and put back the page's after */
    GetForeColor(&fore);
    GetBackColor(&back);
    ForeColor(blackColor);
    BackColor(whiteColor);
    if (p->mask) {
        mask.baseAddr = p->mask;
        mask.rowBytes = MASK_ROW(p->width);
        mask.bounds = pm.bounds;
        CopyMask((BitMap *)&pm, &mask, &port->portBits, &pm.bounds, &pm.bounds, in);
    } else CopyBits((BitMap *)&pm, &port->portBits, &pm.bounds, in, srcCopy, NULL);
    RGBForeColor(&fore);
    RGBBackColor(&back);
}

OSErr stage_call(MillPlugIn *self, MillStageParams *s)
{
    Color *me = (Color *)self;
    const MillHost *host = self->host;
    Canvas *c = s->canvas;
    switch (s->what) {
    case millStageBegin: return begin(me, s);
    case millStageSource: return c ? source_size(host, c, s->sw, s->sh) : paramErr;
    case millStageRect:
        if (c && s->w > 0 && s->h > 0 && (s->kind == millPixelsGray || s->kind == millPixelsRGB)) put(me, c, s);
        return noErr;
    case millStageFinish: return c ? finish(me, c, s->picture) : paramErr;
    case millStageEnd:
        if (c) canvas_free(host, c);
        return noErr;
    case millStageDraw:
        draw(me, s->picture, &s->bounds);
        return noErr;
    case millStageFree:
        if (s->picture->bits) host->FreeMem(s->picture->bits);
        if (s->picture->mask) host->FreeMem(s->picture->mask);
        s->picture->bits = s->picture->mask = NULL;
        return noErr;
    case millStageIcon: return icon_make(me, s);
    }
    return millUnknown;
}
