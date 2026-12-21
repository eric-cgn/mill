/* Pixels that aren't grays, for Mill's 1-bit picture stage (image.h): a palette's grays, and
   rows of palette indices or RGB as grays. Mill's own formats give grays, so on the Mac
   this is in a segment of its own, loaded only for a Plug-In that gives other pixels. */
#include <stdlib.h>

#include "image.h"
#include "picture.h"

void pixels_lut(unsigned char *lut, short n, const unsigned char *rgb)
{
    short k;
    for (k = 0; k < 256; k++, rgb += 3) lut[k] = k < n ? (unsigned char)((rgb[0] * 77 + rgb[1] * 151 + rgb[2] * 28) >> 8) : 0;
}

const unsigned char *pixels_gray(unsigned char **buf, long *have, const unsigned char *lut, short kind,
                                 const unsigned char *px, const unsigned char *opaque, long n)
{
    unsigned char *t;
    long k;
    if (n > *have) {
        free(*buf);
        *have = (*buf = malloc(n)) ? n : 0;
    }
    if (!(t = *buf)) return NULL;
    /* a transparent pixel is dithered as white */
    if (kind == PIX_INDEX)
        for (k = 0; k < n; k++) t[k] = opaque && !opaque[k] ? 255 : lut[px[k]];
    else
        for (k = 0; k < n; k++, px += 3) t[k] = opaque && !opaque[k] ? 255 : (unsigned char)((px[0] * 77 + px[1] * 151 + px[2] * 28) >> 8);
    return t;
}
