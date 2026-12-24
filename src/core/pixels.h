/* Image decoders that read a file a piece at a time, as it arrives, and give pixels as
   they go: GIF and JPEG (baseline). Mill's built-in formats wrap them, and the pixels go
   to an ImageSink, which is Mill's image stage or a test's. */
#ifndef MILL_PIXELS_H
#define MILL_PIXELS_H

/* The kinds of pixels, with the same numbers as MillPlugIn.h's millPixels... */
enum { PIX_GRAY = 0, PIX_RGB = 1 };

typedef struct {
    void *ref;
    /* Start the image. w and h are its own size, and photo is 1 for a photograph, whose
       tones are stretched before dithering. The size it will be drawn at comes back in
       *dw and *dh, and the kind of pixels the sink wants in *kind, PIX_GRAY or PIX_RGB.
       A decoder may give either kind, but giving the one asked for saves work. Called
       once, before any rows. It returns 0 to go on, or else the error to stop with. */
    int (*start)(void *ref, short w, short h, int photo, short *dw, short *dh, int *kind);
    /* The rows will come at w by h instead of the image's own size, because the decoder
       shrinks as it decodes, as JPEG can. Called after start and before any rows. It
       returns 0 to go on, or else the error to stop with. */
    int (*scale)(void *ref, short w, short h);
    /* Rows of w pixels at x, y. A PIX_GRAY pixel is a byte, 0 black and 255 white, and a
       PIX_RGB pixel is three, red, green and blue. opaque, if not NULL, is 0 where the page
       shows through. It's given from the first call on, or never. */
    void (*rows)(void *ref, short x, short y, short w, short h, int kind, const unsigned char *px, const unsigned char *opaque);
} ImageSink;

/* Each decoder has three calls. begin returns NULL if there's no memory. data is called
   with each piece, and returns 0 to go on, 1 once the image is done, -1 for data it can't
   read, or the error start or scale gave. data with n 0 means there's no more, and it
   finishes with what's there. end frees it, whether the image was done or not. */
void *gif_begin(const ImageSink *s);
int gif_data(void *d, const unsigned char *p, long n);
void gif_end(void *d);

void *jpeg_begin(const ImageSink *s);
int jpeg_data(void *d, const unsigned char *p, long n);
void jpeg_end(void *d);

#endif
