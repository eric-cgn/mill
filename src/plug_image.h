/* What Mill's built-in image formats, GIF and JPEG, share: a decoder from core/pixels.h,
   wrapped as a format. Each plug_*.c defines DECODER_BEGIN, DECODER_DATA and DECODER_END,
   then includes this, so each has its own copy in its own segment. The decoder learns
   which kind of pixels Mill wants from ImageStart, as a Plug-In's does. */
#include "core/pixels.h"

typedef struct {
    const MillHost *host;
    MillFormatRef ref;
    void *dec;
} ImageRun;

static int run_error(OSErr err) { return err == noErr ? 0 : err == memFullErr ? -2 : -1; }

static int run_start(void *ref, short w, short h, int photo, short *dw, short *dh, int *kind)
{
    ImageRun *p = ref;
    MillPixelKind k = millPixelsGray;
    OSErr err = p->host->ImageStart(p->ref, w, h, (short)photo, dw, dh, &k);
    *kind = k == millPixelsRGB ? PIX_RGB : PIX_GRAY;
    return run_error(err);
}

static int run_scale(void *ref, short w, short h)
{
    ImageRun *p = ref;
    return run_error(p->host->ImageScale(p->ref, w, h));
}

static void run_rows(void *ref, short x, short y, short w, short h, int kind, const unsigned char *px, const unsigned char *opaque)
{
    ImageRun *p = ref;
    p->host->ImageRows(p->ref, x, y, w, h, (MillPixelKind)kind, px, opaque);
}

static OSErr image_format(MillPlugIn *self, short selector, MillFormatParams *f)
{
    ImageRun *p = f->state;
    int r;
    switch (selector) {
    case millFormatBegin: {
        ImageSink s;
        if (!(p = self->host->NewMem(sizeof *p))) return memFullErr;
        p->host = self->host;
        p->ref = f->ref;
        s.ref = p; s.start = run_start; s.scale = run_scale; s.rows = run_rows;
        if (!(p->dec = DECODER_BEGIN(&s))) { self->host->FreeMem(p); return memFullErr; }
        f->state = p;
        return noErr;
    }
    case millFormatData:
        r = DECODER_DATA(p->dec, (const unsigned char *)f->data, f->len);
        return r == 0 ? noErr : r == 1 ? millDone : r == -2 ? memFullErr : paramErr;
    case millFormatEnd:
        if (!p) return noErr;
        if (!f->cut) DECODER_DATA(p->dec, (const unsigned char *)"", 0);   /* that's all: finish */
        DECODER_END(p->dec);
        self->host->FreeMem(p);
        f->state = NULL;
        return noErr;
    }
    return millUnknown;
}
