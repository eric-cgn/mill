/* Mill's own image stage: images made into 1-bit bitmaps, scaled to the size the page asks
   for and dithered. */
#ifndef MILL_IMAGE_H
#define MILL_IMAGE_H

/* The memory an image's pixels and mask are kept in. On the Mac it is a handle, so the
   Memory Manager can move it to keep the heap in one piece, and whoever reads it reads
   through the handle each time; drawing locks it first (HLock) and unlocks it after. In
   the host tests it is plain memory reached the same way. image_mem gives size bytes, all
   0, or NULL without the memory. */
typedef unsigned char **ImageMem;
ImageMem image_mem(long size);
void image_mem_free(ImageMem m);

/* An image as the image stage keeps it: w x h pixels in rows of row_bytes. This stage's
   have one bit per pixel, 1 is black, rows padded to 16 bits (QuickDraw's BitMap layout);
   the color stage's (mac_color.c) have a byte. mask_h, one bit per pixel in rows padded to
   16 bits, has 1 where the image covers the page and 0 where the page shows through (the
   pixels are 0 there too); NULL when it covers it all, as most do. photo is nonzero for an
   image whose tones are stretched when it's dithered to 1 bit (canvas_finish). */
typedef struct { short w, h, row_bytes; ImageMem bits_h, mask_h; char photo; } Image;

/* A 1-bit row's bytes for w pixels, as in a mask */
#define IMAGE_ROW(w) ((short)(((w) + 15) / 16 * 2))
/* The memory an image's pixels and mask take */
#define IMAGE_BYTES(b) ((long)(b)->row_bytes * (b)->h + ((b)->mask_h ? (long)IMAGE_ROW((b)->w) * (b)->h : 0))

#define IMAGE_NO_MEMORY (-2)

/* The most pixels on a side Mill makes an image at, so it stays inside QuickDraw's
   coordinates and a pixel map's row */
#define IMAGE_MAX_SIDE 2048

/* The size to draw an image of size sw x sh: aw x ah when both are given (> 0), one of
   them with the other in proportion, else its own size. 0, or -1 if that's more than
   IMAGE_MAX_SIDE on a side, which Mill doesn't draw. It never makes an image smaller. */
int image_fit(short sw, short sh, short aw, short ah, short *w, short *h);

/* An image being made at w x h, from pixels at its own size sw x sh (pixels.h's
   decoders give them): kept in gray, then dithered (Bill Atkinson's dither, as MacPaint
   and HyperCard did) into an Image when it's all in. Each returns 0, -1 for a size
   Mill won't make, or IMAGE_NO_MEMORY. */
typedef struct ImageCanvas ImageCanvas;
int canvas_new(ImageCanvas **c, short w, short h, short sw, short sh);
/* The pixels will come at another size (a JPEG shrinking as it decodes) */
int canvas_source(ImageCanvas *c, short sw, short sh);
void canvas_size(const ImageCanvas *c, short *w, short *h);
/* Rows of pixels at x, y of its own size, as pixels.h's ImageSink has them */
void canvas_rect(ImageCanvas *c, short x, short y, short w, short h, short kind, const unsigned char *px, const unsigned char *opaque);
/* Dither into out (photo: tones stretched first); the canvas is still to be freed */
int canvas_finish(ImageCanvas *c, int photo, Image *out);
void canvas_free(ImageCanvas *c);
/* What canvas_rect uses for RGB pixels (core/pixels.c): n of them as grays, in *buf (*have
   bytes, grown as needed), or NULL without the memory */
const unsigned char *pixels_gray(unsigned char **buf, long *have, const unsigned char *px,
                                 const unsigned char *opaque, long n);
/* A Mac icon resource's data as an image: type is its four characters ('ics#' and
   'ICN#' carry a mask; 'ICON' and 'SICN', the first of a list, don't). 0, -1 if it
   isn't one of those or is too short, or IMAGE_NO_MEMORY. */
int image_icon(const char *type, const unsigned char *data, long len, Image *out);
void image_free(Image *b);

#endif
