/* RGB pixels as grays, for Mill's 1-bit image stage (image.h). That stage asks every format
   for grays, so on the Mac this is in a segment of its own, loaded only for a Plug-In that
   sends RGB anyway. */
#include <stdlib.h>

#include "image.h"
#include "pixels.h"

const unsigned char *pixels_gray(unsigned char **buf, long *have, const unsigned char *px,
                                 const unsigned char *opaque, long n)
{
    unsigned char *t;
    long k;
    if (n > *have) {
        free(*buf);
        *have = (*buf = malloc(n)) ? n : 0;
    }
    if (!(t = *buf)) return NULL;
    /* a transparent pixel is dithered as white */
    for (k = 0; k < n; k++, px += 3) t[k] = opaque && !opaque[k] ? 255 : (unsigned char)((px[0] * 77 + px[1] * 151 + px[2] * 28) >> 8);
    return t;
}
