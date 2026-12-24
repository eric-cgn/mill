/* Mill's own image stage, in black and white (mac_screen.h): core/image.h's canvas and
   1-bit images, drawn with CopyBits. */
#include <Multiverse.h>
#include <string.h>

#include "mac_screen.h"

void mono_draw(const Image *b, const Rect *in)
{
    BitMap bm;
    bm.rowBytes = b->row_bytes;
    SetRect(&bm.bounds, 0, 0, b->w, b->h);
    /* locked only while QuickDraw reads them, so the Memory Manager can move them after */
    HLock((Handle)b->bits_h);
    if (b->mask_h) {
        /* transparent parts: clear where the image covers, then add its black, so the
           page (a dark cell too) shows through the rest */
        HLock((Handle)b->mask_h);
        bm.baseAddr = (Ptr)*b->mask_h;
        CopyBits(&bm, &qd.thePort->portBits, &bm.bounds, in, srcBic, NULL);
        HUnlock((Handle)b->mask_h);
        bm.baseAddr = (Ptr)*b->bits_h;
        CopyBits(&bm, &qd.thePort->portBits, &bm.bounds, in, srcOr, NULL);
    } else {
        bm.baseAddr = (Ptr)*b->bits_h;
        CopyBits(&bm, &qd.thePort->portBits, &bm.bounds, in, srcCopy, NULL);
    }
    HUnlock((Handle)b->bits_h);
}

int mono_icon(const IconFamily *f, Image *out)
{
    Handle h;
    int got;
    if (f->data) return image_icon((const char *)&f->type, f->data, f->len, out);
    if (!(h = GetResource('ics#', f->id))) return -1;
    HLock(h);
    got = image_icon("ics#", (const unsigned char *)*h, GetHandleSize(h), out);
    HUnlock(h);
    return got;
}

/* Mill's own 1-bit images are already this stage's */
static int mono_bitmap(Image *b)
{
    (void)b;
    return 0;
}

ImageStage stage = {
    0,
    (int (*)(void **, short, short, short, short))canvas_new,
    (int (*)(void *, short, short))canvas_source,
    (void (*)(void *, short, short, short, short, short, const unsigned char *, const unsigned char *))canvas_rect,
    (int (*)(void *, int, Image *))canvas_finish,
    (void (*)(void *))canvas_free,
    mono_draw,
    image_free,
    mono_icon,
    mono_bitmap,
};
