/* Color icons (millStageIcon): 'ics8' and 'icl8' are indices into the standard 256-color
   table, and 'ics4' and 'icl4' into the 16-color one, so their pixels are kept as they are
   and drawn with that table. A 'cicn' has a table of its own, and each of its colors becomes
   the nearest cube color. The mask is the black-and-white icon's ('ics#' or 'ICN#') when
   Mill gives it, a 'cicn''s own, or else everything inside the icon's white border. */
#include <string.h>
#include <Memory.h>
#include <Quickdraw.h>

#include "color.h"

#define MAX_CICN 128    /* the widest and tallest 'cicn' drawn */

static unsigned short be16(const unsigned char *p) { return (unsigned short)(p[0] << 8 | p[1]); }

/* Mask in everything but the white (index 0) that reaches the edge, for an icon w x h of
   8-bit pixels (rb a row) without a mask of its own: the outline's inside is covered */
static void outline_mask(const unsigned char *px, short rb, short w, short h, unsigned char *mask)
{
    unsigned char out[MAX_CICN * MAX_CICN / 8];
    short x, y, mrb = MASK_ROW(w);
    Boolean more = true;
    memset(out, 0, sizeof out);
#define OUT(x, y) (out[((y) * MAX_CICN + (x)) >> 3] & (0x80 >> (((y) * MAX_CICN + (x)) & 7)))
    while (more) {
        more = false;
        for (y = 0; y < h; y++)
            for (x = 0; x < w; x++) {
                if (px[(long)y * rb + x] || OUT(x, y)) continue;
                if (x == 0 || y == 0 || x == w - 1 || y == h - 1 || OUT(x - 1, y) || OUT(x + 1, y) || OUT(x, y - 1) ||
                    OUT(x, y + 1)) {
                    out[(y * MAX_CICN + x) >> 3] |= 0x80 >> ((y * MAX_CICN + x) & 7);
                    more = true;
                }
            }
    }
    for (y = 0; y < h; y++)
        for (x = 0; x < w; x++)
            if (!OUT(x, y)) mask[(long)y * mrb + (x >> 3)] |= 0x80 >> (x & 7);
#undef OUT
}

/* The nearest cube color to a color table entry's red, green, and blue */
static unsigned char nearest(const unsigned char *rgb)
{
    short r = (5 * (255 - rgb[0]) + 127) / 255, g = (5 * (255 - rgb[2]) + 127) / 255, b = (5 * (255 - rgb[4]) + 127) / 255;
    return (unsigned char)CUBE(r, g, b);
}

/* A 'cicn' (Inside Macintosh V, Color QuickDraw): its PixMap, mask BitMap, BitMap, and a
   handle, then the mask's rows, the bitmap's, its color table, and its pixels */
static OSErr cicn(Color *me, const unsigned char *d, long len, MillPicture *out)
{
    const MillHost *host = me->base.host;
    unsigned char lut[256];
    const unsigned char *mrows, *table, *prows;
    short prb, depth, w, h, mrb, brb, n, x, y, k;
    unsigned char *px, *mask;
    if (len < 82) return paramErr;
    prb = be16(d + 4) & 0x3FFF;
    h = be16(d + 10) - be16(d + 6);
    w = be16(d + 12) - be16(d + 8);
    depth = be16(d + 32);
    mrb = be16(d + 54);
    brb = be16(d + 68);
    if (w < 1 || h < 1 || w > MAX_CICN || h > MAX_CICN || (depth != 1 && depth != 2 && depth != 4 && depth != 8) ||
        (long)prb * 8 < (long)w * depth || (long)mrb * 8 < w)
        return paramErr;
    mrows = d + 82;
    table = mrows + (long)mrb * h + (long)brb * h;
    if (table + 8 > d + len) return paramErr;
    n = be16(table + 6) + 1;
    prows = table + 8 + 8L * n;
    if (n < 1 || n > 256 || prows + (long)prb * h > d + len) return paramErr;
    memset(lut, 0, sizeof lut);
    /* a device's table goes in order; any other says each entry's pixel value */
    for (k = 0; k < n; k++) lut[be16(table + 4) & 0x8000 ? k : table[8 + 8 * k + 1]] = nearest(table + 8 + 8 * k + 2);
    out->width = w;
    out->height = h;
    out->rowBytes = (short)((w + 3) & ~3);
    if (!(px = host->NewMem((long)out->rowBytes * h))) return memFullErr;
    if (!(mask = host->NewMem((long)MASK_ROW(w) * h))) { host->FreeMem(px); return memFullErr; }
    memset(mask, 0, (long)MASK_ROW(w) * h);
    for (y = 0; y < h; y++) {
        const unsigned char *row = prows + (long)y * prb, *mrow = mrows + (long)y * mrb;
        for (x = 0; x < w; x++) {
            long bit = (long)x * depth;
            short v = (row[bit >> 3] >> (8 - depth - (bit & 7))) & ((1 << depth) - 1);
            px[(long)y * out->rowBytes + x] = lut[v];
            if (mrow[x >> 3] & (0x80 >> (x & 7))) mask[(long)y * MASK_ROW(w) + (x >> 3)] |= 0x80 >> (x & 7);
        }
    }
    out->bits = px;
    out->mask = mask;
    return noErr;
}

OSErr icon_make(Color *me, MillStageParams *s)
{
    const MillHost *host = me->base.host;
    MillPicture *out = s->picture;
    short side, depth, rb, mrb, y;
    long n;
    unsigned char *px, *mask;
    if (!color_ready(me)) return memFullErr;
    memset(out, 0, sizeof *out);
    switch (s->type) {
    case 'ics8': side = 16; depth = 8; break;
    case 'ics4': side = 16; depth = 4; break;
    case 'icl8': side = 32; depth = 8; break;
    case 'icl4': side = 32; depth = 4; break;
    case 'cicn': return cicn(me, s->pixels, s->len, out);
    default: return paramErr;
    }
    rb = side * depth / 8;
    n = (long)rb * side;
    if (s->len < n) return paramErr;
    mrb = side / 8;
    if (!(px = host->NewMem(n))) return memFullErr;
    if (!(mask = host->NewMem((long)mrb * side))) { host->FreeMem(px); return memFullErr; }
    memcpy(px, s->pixels, n);
    /* the 'ics#' or 'ICN#': its bitmap, then its mask, rows of 2 or 4 bytes as ours are */
    if (s->opaque) memcpy(mask, s->opaque + (long)mrb * side, (long)mrb * side);
    else {
        /* the outline wants a pixel a byte: index 0 is white in either table */
        unsigned char wide[32 * 32];
        short x;
        for (y = 0; y < side; y++)
            for (x = 0; x < side; x++)
                wide[y * side + x] = depth == 8 ? px[y * rb + x] : (px[y * rb + x / 2] >> (x & 1 ? 0 : 4)) & 15;
        memset(mask, 0, (long)mrb * side);
        outline_mask(wide, side, side, side, mask);
    }
    out->width = out->height = side;
    out->rowBytes = (short)(rb | (depth == 4 ? FOUR_BIT : 0));
    out->bits = px;
    out->mask = mask;
    return noErr;
}
