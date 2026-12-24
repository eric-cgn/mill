/* images.h: the Image Formats Plug-In's decoders, plain C, so tests/test_images.c runs them
   on a host (and tests/test_png.c, PNG). Each reads a file a piece at a time, as it arrives,
   and gives rows of pixels to an ImgSink, which is Mill (ImageStart, ImageScale and
   ImageRows) or a test. */
#ifndef IMAGES_H
#define IMAGES_H

#include "../../src/core/inflate.h"

/* The Plug-In's name and title, in one place: plugin://image-formats/ is the file's name in
   lower case with hyphens */
#define IMG_NAME "image-formats"
#define IMG_TITLE "Image Formats"

/* The kinds of pixels, with the same numbers as MillPlugIn.h's millPixels... */
enum { IMG_GRAY = 0, IMG_RGB = 1 };

typedef struct {
    void *ref;
    /* Start the image. w and h are its own size, and photo is 1 for a photograph. The size
       it will be drawn at comes back in *dw and *dh, and the kind of pixels the sink wants
       in *kind, IMG_GRAY or IMG_RGB. Called once, before any rows. It returns 0 to go on,
       or else the error to stop with. */
    int (*start)(void *ref, short w, short h, int photo, short *dw, short *dh, int *kind);
    /* The rows will come at w by h instead of the image's own size. A PICT does this for
       its own resolution, and for a version 1 picture that the System draws at the drawn
       size. It returns 0 to go on, or else the error to stop with. */
    int (*scale)(void *ref, short w, short h);
    /* Rows of w pixels at x, y. An IMG_GRAY pixel is a byte, 0 black and 255 white, and an
       IMG_RGB pixel is three, red, green and blue. opaque, if not NULL, is 0 where the page
       shows through. It's given from the first call on, or never. */
    void (*rows)(void *ref, short x, short y, short w, short h, int kind, const unsigned char *px, const unsigned char *opaque);
    /* Memory: NULL if there's none */
    void *(*alloc)(void *ref, long n);
    void (*release)(void *ref, void *p);
    /* A version 1 PICT (from its picSize on) drawn by the System at w x h, its rows given
       to rows as grays. It returns 0, or an error as start's */
    int (*draw_pict)(void *ref, const unsigned char *pic, long len, short w, short h);
    /* IMG_CHECK_CRC: PNG checks each chunk's CRC */
    long flags;
    /* Inflate, for PNG: Mill's (the host's GzBegin and the rest), or the tests' */
    const GzCalls *gz;
} ImgSink;

enum { IMG_CHECK_CRC = 1 };

/* What data returns */
enum { IMG_MORE = 0, IMG_DONE = 1, IMG_BAD = -1, IMG_NO_MEMORY = -2, IMG_TOO_LARGE = -3 };

/* The formats, in the Plug-In's order */
enum { IMG_MACPAINT, IMG_PICT, IMG_XBM, IMG_BMP, IMG_PNM, IMG_PNG, IMG_FORMATS };

/* begin (NULL if there's no memory); data with each piece: IMG_MORE, IMG_DONE once the
   image is in, IMG_BAD, or an error from start or scale; data with n 0 when there's no more,
   to finish with what's there; end, after done or not, frees it */
void *img_begin(int format, const ImgSink *s);
int img_data(void *d, const unsigned char *p, long n);
void img_end(void *d);

/* ---- for the decoders ---- */

/* What every decoder's state starts with */
typedef struct {
    ImgSink s;
    int format;
} ImgBase;

void *img_new(const ImgSink *s, long size);   /* zeroed */
void img_free(const ImgSink *s, void *p);

/* The sink's start, for a decoder that doesn't need the drawn size. *kind comes back as the
   kind of pixels the sink wants. kind may be NULL for a decoder that only gives grays. */
int img_start(const ImgSink *s, short w, short h, int photo, int *kind);

/* PackBits (Apple Technical Note 171): one byte in; the bytes it makes go to out (up to
   128 units), and the count comes back. unit is 1, or 2 for PICT's 16-bit runs. */
typedef struct { int unit, lit, run, got; unsigned char v[2]; } ImgPack;
int packbits(ImgPack *k, unsigned char c, unsigned char *out);

/* Gray of 8-bit red, green, and blue */
#define IMG_LUM(r, g, b) ((unsigned char)(((r) * 77L + (g) * 151L + (b) * 28L) >> 8))

void *macpaint_begin(const ImgSink *s);
int macpaint_data(void *d, const unsigned char *p, long n);
void macpaint_end(void *d);
void *pict_begin(const ImgSink *s);
int pict_data(void *d, const unsigned char *p, long n);
void pict_end(void *d);
void *xbm_begin(const ImgSink *s);
int xbm_data(void *d, const unsigned char *p, long n);
void xbm_end(void *d);
void *bmp_begin(const ImgSink *s);
int bmp_data(void *d, const unsigned char *p, long n);
void bmp_end(void *d);
void *pnm_begin(const ImgSink *s);
int pnm_data(void *d, const unsigned char *p, long n);
void pnm_end(void *d);
/* PNG: until its last passes, an interlaced image keeps the pixels in its even rows and
   columns, a byte each for grays or three for RGB, and one more with transparency. It gives
   IMG_TOO_LARGE when there are more than PNG_INTERLACE_MAX of those pixels, or half as many
   with transparency, or when a row at the file's own depth is more than PNG_ROW_MAX bytes.
   Two rows are kept at that depth. */
#define PNG_INTERLACE_MAX 65536L
#define PNG_ROW_MAX 16384L
void *png_begin(const ImgSink *s);
int png_data(void *d, const unsigned char *p, long n);
void png_end(void *d);

#endif
