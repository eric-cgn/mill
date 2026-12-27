/* Color, in a segment of its own (mill.segmap) that only a Mac drawing in color loads, built
   for the 68020, which every Mac with Color QuickDraw has: the color paint, which draws the
   page's colors on the screen and on paper, and the color image stage with its icons
   (mac_screen.h). */
#include <Multiverse.h>
#include <stdlib.h>
#include <string.h>

#include "core/pixels.h"
#include "core/url.h"
#include "mac_screen.h"

/* ------------------------------------------------------------ the page's colors */

/* Netscape Navigator's, where the page gives none */
#define LINK_COLOR 0x0000EEL
#define VLINK_COLOR 0x551A8BL
#define NO_COLOR (-1L)

static short screen_depth;      /* the main screen's bits a pixel */
static long fore_now = NO_COLOR;
static long back_run;           /* what's behind the run color_run was last given */

static void rgb_of(long v, RGBColor *c)
{
    /* each byte twice over, so FF is 65535 */
    c->red = (unsigned short)((v >> 16 & 255) * 257);
    c->green = (unsigned short)((v >> 8 & 255) * 257);
    c->blue = (unsigned short)((v & 255) * 257);
}

static void fore(long v)
{
    RGBColor c;
    if (v == fore_now) return;
    rgb_of(v, &c);
    RGBForeColor(&c);
    fore_now = v;
}

static void color_page(const Layout *L)
{
    RGBColor c;
    rgb_of(L->col.bg ? L->col.rgb[L->col.bg] : 0xFFFFFFL, &c);
    RGBBackColor(&c);
    fore_now = NO_COLOR;
}

static void color_done(void)
{
    ForeColor(blackColor);
    BackColor(whiteColor);
    fore_now = NO_COLOR;
}

static Boolean back_white;     /* a form control left the background white */

/* A form control is drawn black on white, and the next run gets the page's background back */
static Boolean color_run(const Layout *L, long k)
{
    const PageColors *pc = &L->col;
    const Run *r = &L->runs[k];
    if (r->kind == RUN_CONTROL) { color_done(); back_white = true; return false; }
    if (back_white) { color_page(L); back_white = false; }
    back_run = r->back ? pc->rgb[r->back] : pc->bg ? pc->rgb[pc->bg] : 0xFFFFFFL;
    if (r->color) fore(pc->rgb[r->color]);
    else if (!r->link) fore(pc->text ? pc->rgb[pc->text] : 0L);
    else if (pc->seen && pc->seen[r->link - 1]) fore(pc->vlink ? pc->rgb[pc->vlink] : VLINK_COLOR);
    else fore(pc->link ? pc->rgb[pc->link] : LINK_COLOR);
    return false;
}

/* A cell's BGCOLOR; without one, what the fill is at 1 bit */
static void color_fill(const Layout *L, long i, const Rect *r)
{
    const Box *b = &L->boxes[i];
    if (b->color || b->thick == 0) {
        fore(b->color ? L->col.rgb[b->color] : 0L);
        PaintRect(r);
    } else if (b->thick == -1) EraseRect(r);
}

static void color_frames(void)
{
    fore(0L);
}

static void color_font(MillFontParams *p)
{
    p->mode = srcOr;
    GetForeColor(&p->color);
    rgb_of(back_run, &p->back);
    p->depth = screen_depth;
}

/* On paper, letters are solid in their color */
static void print_font(MillFontParams *p)
{
    color_font(p);
    p->depth = 0;
}

static Paint color_paint, print_paint;

/* A color printer's port prints the page's colors, and a black-and-white one prints as at 1 bit */
static const Paint *color_print(GrafPtr port)
{
    return (port->portBits.rowBytes & 0xC000) == 0xC000 ? &print_paint : &mono_paint;
}

/* A visited link is one in the window's history */
static void color_links(Layout *L, const char *page, char *const *history, short n)
{
    unsigned char *seen = L->nlinks ? calloc(L->nlinks, 1) : NULL;
    char *url = seen ? malloc(URL_MAX) : NULL;
    long i;
    short h;
    free(L->col.seen);
    L->col.seen = seen;
    for (i = 0; url && i < L->nlinks; i++)
        if (!url_resolve(page, L->links[i], url, URL_MAX))
            for (h = 0; h < n && !seen[i]; h++) seen[i] = !strcmp(history[h], url);
    free(url);
}

static WindowPtr color_window(const Rect *r, WindowPtr behind)
{
    return (WindowPtr)NewCWindow(NULL, r, "\pMill", true, documentProc + 8 /* with a zoom box */, behind, true, 0);
}


/* ------------------------------------------------------------ the color image stage */

/* An image is dithered to the 216 colors of the cube in the standard 256-color table, the
   colors Netscape Navigator and Internet Explorer call browser-safe, as its rows arrive.
   Only those 8-bit pixels are kept, at the size the image is drawn, and CopyBits maps them
   to the screen at any depth. Mill never changes the screen's colors.

   The dither is ordered (Bayer's 4 x 4 matrix): each pixel's threshold comes from where it
   is, so rows can come in any order, as an interlaced GIF's do, and nothing is carried from
   one pixel to the next. The nearest cube color is arithmetic on each channel. */


/* The standard 256-color table's index for a cube color, from each channel's darkness,
   0 (full) to 5 (none). The cube is entries 0 to 214, white first. Its black is 255. */
#define CUBE(r, g, b) ((r) * 36 + (g) * 6 + (b) == 215 ? 255 : (r) * 36 + (g) * 6 + (b))

static CTabHandle clut8;        /* the standard 256-color table ('clut' 8) */
static unsigned char *dark;     /* a channel's darkness in sixteenths of a cube step, 0 to 80 */

/* An image being made: its pixels at the size it's drawn, and which source column and row
   lands where (each source pixel fills the target pixels whose centers fall in it, as in
   Mill's own stage) */
typedef struct {
    Image img;
    short sw, sh;
    short *xs, *ys;         /* source column/row -> first target column/row; sw+1 and sh+1 long */
} Canvas;

/* Bayer's matrix: each pixel's threshold, in sixteenths of a cube step */
static const unsigned char BAYER[4][4] = {
    { 0, 8, 2, 10 }, { 12, 4, 14, 6 }, { 3, 11, 1, 9 }, { 15, 7, 13, 5 }
};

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

static int source_size(void *cv, short sw, short sh)
{
    Canvas *c = cv;
    short *xs, *ys;
    if (sw < 1 || sh < 1) return -1;
    xs = malloc((sw + 1) * (long)sizeof(short));
    ys = malloc((sh + 1) * (long)sizeof(short));
    if (!xs || !ys) { free(xs); free(ys); return IMAGE_NO_MEMORY; }
    free(c->xs);
    free(c->ys);
    c->xs = xs; c->ys = ys;
    c->sw = sw; c->sh = sh;
    spread(xs, sw, c->img.w);
    spread(ys, sh, c->img.h);
    return 0;
}

static void canvas_end(void *cv)
{
    Canvas *c = cv;
    if (!c) return;
    image_mem_free(c->img.bits_h);
    image_mem_free(c->img.mask_h);
    free(c->xs);
    free(c->ys);
    free(c);
}

static int begin(void **cv, short w, short h, short sw, short sh)
{
    Canvas *c;
    int err;
    *cv = NULL;
    if (w < 1 || h < 1 || w > IMAGE_MAX_SIDE || h > IMAGE_MAX_SIDE) return -1;
    if (!(c = calloc(1, sizeof *c))) return IMAGE_NO_MEMORY;
    c->img.w = w;
    c->img.h = h;
    /* rows a multiple of 4 bytes, which CopyBits moves fastest; index 0 is white */
    c->img.row_bytes = (short)((w + 3) & ~3);
    if (!(c->img.bits_h = image_mem((long)c->img.row_bytes * h))) { canvas_end(c); return IMAGE_NO_MEMORY; }
    if ((err = source_size(c, sw, sh)) != 0) { canvas_end(c); return err; }
    *cv = c;
    return 0;
}

/* Rows of source pixels at x, y, dithered into the target pixels each one fills */
static void put(void *cv, short x, short y, short w, short h, short kind, const unsigned char *px, const unsigned char *opaque)
{
    Canvas *c = cv;
    short step = kind == PIX_RGB ? 3 : 1, rb = c->img.row_bytes, mrb = IMAGE_ROW(c->img.w);
    short i, j;
    unsigned char *bits, *mask;
    /* the first pixels say whether there's a mask: it starts covering nothing */
    if (opaque && !c->img.mask_h && !(c->img.mask_h = image_mem((long)mrb * c->img.h))) opaque = NULL;
    /* where they are now: nothing below moves them */
    bits = *c->img.bits_h;
    mask = c->img.mask_h ? *c->img.mask_h : NULL;
    for (j = 0; j < h; j++) {
        long sy = (long)y + j, k = (long)j * w;
        short y0, y1;
        if (sy < 0 || sy >= c->sh || (y0 = c->ys[sy]) == (y1 = c->ys[sy + 1])) continue;
        for (i = 0; i < w; i++, k++) {
            long sx = (long)x + i;
            const unsigned char *p;
            short x0, x1, tx, ty, r, g, b;
            if (sx < 0 || sx >= c->sw || (x0 = c->xs[sx]) == (x1 = c->xs[sx + 1])) continue;
            if (opaque && !opaque[k]) continue;     /* the page shows through: white, and no mask */
            p = px + k * step;
            r = dark[p[0]];
            g = step == 3 ? dark[p[1]] : r;
            b = step == 3 ? dark[p[2]] : r;
            for (ty = y0; ty < y1; ty++) {
                unsigned char *out = bits + (long)ty * rb;
                const unsigned char *t = BAYER[ty & 3];
                for (tx = x0; tx < x1; tx++) {
                    short d = t[tx & 3];
                    out[tx] = (unsigned char)CUBE((r + d) >> 4, (g + d) >> 4, (b + d) >> 4);
                }
                if (mask) {
                    unsigned char *m = mask + (long)ty * mrb;
                    for (tx = x0; tx < x1; tx++) m[tx >> 3] |= 0x80 >> (tx & 7);
                }
            }
        }
    }
}

/* Hand the image over; its mask goes if it covers the whole box */
static int finish(void *cv, int photo, Image *out)
{
    Canvas *c = cv;
    unsigned char *m = c->img.mask_h ? *c->img.mask_h : NULL;
    short x, y, mrb = IMAGE_ROW(c->img.w);
    Boolean all = true;
    for (y = 0; m && all && y < c->img.h; y++)
        for (x = 0; all && x < c->img.w; x++) all = (m[(long)y * mrb + (x >> 3)] & (0x80 >> (x & 7))) != 0;
    if (m && all) { image_mem_free(c->img.mask_h); c->img.mask_h = NULL; }
    *out = c->img;
    out->photo = (char)photo;
    c->img.bits_h = c->img.mask_h = NULL;
    return 0;
}

/* For a port that isn't in color, such as a black-and-white printer's: the image's pixels as
   grays, dithered to 1 bit by Mill's own stage as it would have made it, and drawn so */
static void gray_draw(const Image *b, const Rect *in)
{
    unsigned char gray[256], *row;
    ImageCanvas *c;
    Image one;
    short i, x, y, w = b->w, mrb = IMAGE_ROW(b->w);
    /* (a device's table, as the standard one is, goes in order; any other says each entry's value) */
    memset(gray, 255, sizeof gray);
    for (i = 0; i <= (**clut8).ctSize && i < 256; i++) {
        const ColorSpec *e = &(**clut8).ctTable[i];
        gray[(**clut8).ctFlags & 0x8000 ? i : e->value & 255] =
            (unsigned char)(((e->rgb.red >> 8) * 77 + (e->rgb.green >> 8) * 151 + (e->rgb.blue >> 8) * 28) >> 8);
    }
    if (!(row = malloc(2L * w))) return;
    if (canvas_new(&c, w, b->h, w, b->h) == 0) {
        for (y = 0; y < b->h; y++) {
            /* where they are now: canvas_rect can move memory, but only after the row is read */
            const unsigned char *px = *b->bits_h + (long)y * b->row_bytes, *m = b->mask_h ? *b->mask_h + (long)y * mrb : NULL;
            for (x = 0; x < w; x++) {
                row[x] = gray[px[x]];
                row[w + x] = !m || (m[x >> 3] & (0x80 >> (x & 7)));
            }
            canvas_rect(c, 0, y, w, 1, PIX_GRAY, row, m ? row + w : NULL);
        }
        if (canvas_finish(c, b->photo, &one) == 0) {
            mono_draw(&one, in);
            image_free(&one);
        }
    }
    canvas_free(c);
    free(row);
}

static void draw(const Image *b, const Rect *in)
{
    PixMap pm;
    BitMap mask;
    RGBColor fore, back;
    if ((qd.thePort->portBits.rowBytes & 0xC000) != 0xC000) { gray_draw(b, in); return; }
    /* locked only while QuickDraw reads them, so the Memory Manager can move them after */
    HLock((Handle)b->bits_h);
    if (b->mask_h) HLock((Handle)b->mask_h);
    memset(&pm, 0, sizeof pm);
    pm.baseAddr = (Ptr)*b->bits_h;
    pm.rowBytes = (short)(b->row_bytes | 0x8000);
    SetRect(&pm.bounds, 0, 0, b->w, b->h);
    pm.hRes = pm.vRes = 72L << 16;
    pm.pixelSize = pm.cmpSize = 8;
    pm.cmpCount = 1;
    pm.pmTable = clut8;
    /* CopyBits colors an image with the port's colors unless they're black and white:
       set them so, and put back the page's after */
    GetForeColor(&fore);
    GetBackColor(&back);
    ForeColor(blackColor);
    BackColor(whiteColor);
    if (!b->mask_h) CopyBits((BitMap *)&pm, &qd.thePort->portBits, &pm.bounds, in, srcCopy, NULL);
    else if (!qd.thePort->grafProcs) {
        mask.baseAddr = (Ptr)*b->mask_h;
        mask.rowBytes = IMAGE_ROW(b->w);
        mask.bounds = pm.bounds;
        CopyMask((BitMap *)&pm, &mask, &qd.thePort->portBits, &pm.bounds, &pm.bounds, in);
    } else {
        /* a printer's port, whose drawing goes through its own procedures, which CopyMask
           doesn't: each row's stretches of covered pixels, one at a time. Where the next row is
           covered too, a stretch takes in that row as well, so the printer leaves no seam. */
        short x, y, x0, w = b->w, h = b->h, rb = IMAGE_ROW(b->w), dw = in->right - in->left, dh = in->bottom - in->top;
#define COVERED(m, x) ((m)[(x) >> 3] & (0x80 >> ((x) & 7)))
        for (y = 0; y < h; y++) {
            const unsigned char *m = *b->mask_h + (long)y * rb, *next = y + 1 < h ? m + rb : NULL;
            for (x = 0; x < w;) {
                Rect from, to;
                Boolean down;
                if (!COVERED(m, x)) { x++; continue; }
                down = next && COVERED(next, x);
                for (x0 = x; x < w && COVERED(m, x) && (next && COVERED(next, x)) == down; x++) {}
                SetRect(&from, x0, y, x, y + 1 + down);
                SetRect(&to, in->left + (short)((long)x0 * dw / w), in->top + (short)((long)y * dh / h),
                        in->left + (short)((long)x * dw / w), in->top + (short)((long)(y + 1 + down) * dh / h));
                if (to.right > to.left && to.bottom > to.top) CopyBits((BitMap *)&pm, &qd.thePort->portBits, &from, &to, srcCopy, NULL);
            }
        }
#undef COVERED
    }
    if (b->mask_h) HUnlock((Handle)b->mask_h);
    HUnlock((Handle)b->bits_h);
    RGBForeColor(&fore);
    RGBBackColor(&back);
}

static void dispose(Image *b)
{
    image_mem_free(b->bits_h);
    image_mem_free(b->mask_h);
    b->bits_h = b->mask_h = NULL;
}

/* One of Mill's own 1-bit images, as grays */
static int bitmap(Image *b)
{
    Image out;
    void *c;
    unsigned char *row;
    short x, y, w = b->w, h = b->h;
    int err;
    if (!(row = malloc(2L * w))) { image_free(b); return IMAGE_NO_MEMORY; }
    if ((err = begin(&c, w, h, w, h)) != 0) { free(row); image_free(b); return err; }
    for (y = 0; y < h; y++) {
        /* where they are now: put can move memory, but only after the row is read */
        const unsigned char *bits = *b->bits_h + (long)y * b->row_bytes, *mask = b->mask_h ? *b->mask_h + (long)y * b->row_bytes : NULL;
        for (x = 0; x < w; x++) {
            row[x] = bits[x >> 3] & (0x80 >> (x & 7)) ? 0 : 255;
            row[w + x] = !mask || (mask[x >> 3] & (0x80 >> (x & 7)));
        }
        put(c, 0, y, w, 1, PIX_GRAY, row, b->mask_h ? row + w : NULL);
    }
    free(row);
    image_free(b);
    err = finish(c, 0, &out);
    canvas_end(c);
    if (!err) *b = out;
    return err;
}

/* ------------------------------------------------------------ color icons */

/* 'ics8' and 'icl8' are indices into the standard 256-color table, so their pixels are kept
   as they are. 'ics4' and 'icl4' index the 16-color table, and a 'cicn' has a table of its
   own: each of their colors becomes the nearest cube color. The mask is the black-and-white
   icon's ('ics#' or 'ICN#') when there is one, a 'cicn''s own, or else everything inside
   the icon's white border. */

#define MAX_CICN 128    /* the widest and tallest 'cicn' drawn */

static unsigned short be16(const unsigned char *p) { return (unsigned short)(p[0] << 8 | p[1]); }

/* The nearest cube color to a color's red, green, and blue (the high bytes of each) */
static unsigned char nearest(unsigned char r, unsigned char g, unsigned char b)
{
    return (unsigned char)CUBE((5 * (255 - r) + 127) / 255, (5 * (255 - g) + 127) / 255, (5 * (255 - b) + 127) / 255);
}

/* Mask in everything but the white (index 0) that reaches the edge, for an icon w x h of
   8-bit pixels (rb a row) without a mask of its own: the outline's inside is covered */
static void outline_mask(const unsigned char *px, short rb, short w, short h, unsigned char *mask)
{
    unsigned char out[MAX_CICN * MAX_CICN / 8];
    short x, y, mrb = IMAGE_ROW(w);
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

/* An image w x h for an icon: 8-bit pixels, and a mask covering nothing */
static int icon_new(Image *out, short w, short h)
{
    memset(out, 0, sizeof *out);
    out->w = w;
    out->h = h;
    out->row_bytes = (short)((w + 3) & ~3);
    out->bits_h = image_mem((long)out->row_bytes * h);
    out->mask_h = image_mem((long)IMAGE_ROW(w) * h);
    if (out->bits_h && out->mask_h) return 0;
    dispose(out);
    return IMAGE_NO_MEMORY;
}

/* A 'cicn' (Inside Macintosh V, Color QuickDraw): its PixMap, mask BitMap, BitMap, and a
   handle, then the mask's rows, the bitmap's, its color table, and its pixels */
static int cicn(const unsigned char *d, long len, Image *out)
{
    unsigned char lut[256], *bits, *mask;
    const unsigned char *mrows, *table, *prows;
    short prb, depth, w, h, mrb, brb, n, x, y, k;
    if (len < 82) return -1;
    prb = be16(d + 4) & 0x3FFF;
    h = be16(d + 10) - be16(d + 6);
    w = be16(d + 12) - be16(d + 8);
    depth = be16(d + 32);
    mrb = be16(d + 54);
    brb = be16(d + 68);
    if (w < 1 || h < 1 || w > MAX_CICN || h > MAX_CICN || (depth != 1 && depth != 2 && depth != 4 && depth != 8) ||
        (long)prb * 8 < (long)w * depth || (long)mrb * 8 < w)
        return -1;
    mrows = d + 82;
    table = mrows + (long)mrb * h + (long)brb * h;
    if (table + 8 > d + len) return -1;
    n = be16(table + 6) + 1;
    prows = table + 8 + 8L * n;
    if (n < 1 || n > 256 || prows + (long)prb * h > d + len) return -1;
    memset(lut, 0, sizeof lut);
    /* a device's table goes in order; any other says each entry's pixel value */
    for (k = 0; k < n; k++) {
        const unsigned char *e = table + 8 + 8 * k;
        lut[be16(table + 4) & 0x8000 ? k : e[1]] = nearest(e[2], e[4], e[6]);
    }
    if (icon_new(out, w, h)) return IMAGE_NO_MEMORY;
    bits = *out->bits_h;
    mask = *out->mask_h;
    for (y = 0; y < h; y++) {
        const unsigned char *row = prows + (long)y * prb, *mrow = mrows + (long)y * mrb;
        for (x = 0; x < w; x++) {
            long bit = (long)x * depth;
            bits[(long)y * out->row_bytes + x] = lut[(row[bit >> 3] >> (8 - depth - (bit & 7))) & ((1 << depth) - 1)];
            if (mrow[x >> 3] & (0x80 >> (x & 7))) mask[(long)y * IMAGE_ROW(w) + (x >> 3)] |= 0x80 >> (x & 7);
        }
    }
    return 0;
}

/* An 'ics8', 'ics4', 'icl8', 'icl4', or 'cicn' of len bytes at data, masked by mask (its
   'ics#' or 'ICN#') if that isn't NULL; -1 for any other type */
static int color_member(OSType type, const unsigned char *data, long len, const unsigned char *mask, Image *out)
{
    static unsigned char four[16];      /* the 16-color table's cube colors, once they're known */
    static Boolean have_four;
    short side, depth, x, y, mrb;
    unsigned char *bits;
    switch (type) {
    case 'ics8': side = 16; depth = 8; break;
    case 'ics4': side = 16; depth = 4; break;
    case 'icl8': side = 32; depth = 8; break;
    case 'icl4': side = 32; depth = 4; break;
    case 'cicn': return cicn(data, len, out);
    default: return -1;
    }
    if (len < (long)side * side * depth / 8) return -1;
    if (depth == 4 && !have_four) {
        CTabHandle t = GetCTable(4);
        if (!t) return IMAGE_NO_MEMORY;
        for (x = 0; x < 16 && x <= (**t).ctSize; x++) {
            const RGBColor *c = &(**t).ctTable[x].rgb;
            four[(**t).ctFlags & 0x8000 ? x : (**t).ctTable[x].value & 15] = nearest(c->red >> 8, c->green >> 8, c->blue >> 8);
        }
        DisposeCTable(t);
        have_four = true;
    }
    if (icon_new(out, side, side)) return IMAGE_NO_MEMORY;
    bits = *out->bits_h;
    for (y = 0; y < side; y++)
        for (x = 0; x < side; x++)
            bits[(long)y * out->row_bytes + x] =
                depth == 8 ? data[y * side + x] : four[(data[y * side / 2 + x / 2] >> (x & 1 ? 0 : 4)) & 15];
    /* the 'ics#' or 'ICN#': its bitmap, then its mask, in rows of 2 or 4 bytes as a mask's are */
    mrb = side / 8;
    if (mask) memcpy(*out->mask_h, mask + (long)mrb * side, (long)mrb * side);
    else outline_mask(bits, out->row_bytes, side, side, *out->mask_h);
    return 0;
}

/* The family's 'ics8', or its 'ics4' on a screen of 16 colors or fewer or without one, with
   its 'ics#''s mask; or the one icon given. Any other icon is made in 1 bit, then in color. */
static int icon(const IconFamily *f, Image *out)
{
    int got;
    if (f->data) got = color_member(f->type, f->data, f->len, NULL, out);
    else {
        Handle c = screen_depth > 4 ? GetResource('ics8', f->id) : NULL, m = GetResource('ics#', f->id);
        OSType t = 'ics8';
        got = -1;
        if (!c) { c = GetResource('ics4', f->id); t = 'ics4'; }
        if (c && m && GetHandleSize(m) >= 64) {
            HLock(c);
            HLock(m);
            got = color_member(t, (const unsigned char *)*c, GetHandleSize(c), (const unsigned char *)*m, out);
            HUnlock(m);
            HUnlock(c);
        }
    }
    if (got != -1) return got;
    return (got = mono_icon(f, out)) == 0 ? bitmap(out) : got;
}
/* The screen's pixel values for count colors evenly from back to fore */
static pascal void color_ramp(const RGBColor *fore, const RGBColor *back, short count, long *pixels)
{
    short i;
    for (i = 0; i < count; i++) {
        RGBColor c;
        long n = count > 1 ? count - 1 : 1;
        c.red = (unsigned short)(back->red + ((long)fore->red - back->red) * i / n);
        c.green = (unsigned short)(back->green + ((long)fore->green - back->green) * i / n);
        c.blue = (unsigned short)(back->blue + ((long)fore->blue - back->blue) * i / n);
        pixels[i] = Color2Index(&c);
    }
}

/* ------------------------------------------------------------ deciding */

/* Color from here on: the color stage, the color paint, and the font file's smooth letters */
void color_init(short depth)
{
    short v;
    if (!(clut8 = GetCTable(8)) || !(dark = malloc(256))) return;
    screen_depth = depth;
    /* 80 is 5 steps of 16: a channel at 0 is 5 steps dark, at 255 none */
    for (v = 0; v < 256; v++) dark[v] = (unsigned char)(((255 - v) * 80L + 127) / 255);
    stage.rgb = 1;
    stage.begin = begin;
    stage.source = source_size;
    stage.rect = put;
    stage.finish = finish;
    stage.end = canvas_end;
    stage.draw = draw;
    stage.dispose = dispose;
    stage.icon = icon;
    stage.bitmap = bitmap;
    color_paint.window = color_window;
    color_paint.links = color_links;
    color_paint.page = color_page;
    color_paint.fill = color_fill;
    color_paint.frames = color_frames;
    color_paint.run = color_run;
    color_paint.font = color_font;
    color_paint.done = color_done;
    color_paint.ramp = color_ramp;
    color_paint.print = color_print;
    print_paint = color_paint;
    print_paint.font = print_font;
    painter = &color_paint;
    font_code = 129;
}
