/* Color, in a segment of its own (mill.segmap) that only a Mac drawing in color loads:
   the page's colors, and a Plug-In's picture stage, through millStage (MillPlugIn.h,
   Picture stages). */
#include <Multiverse.h>
#include <stdlib.h>
#include <string.h>

#include "core/url.h"
#include "mac_color.h"
#include "mac_sys.h"

/* ------------------------------------------------------------ the page's colors */

/* Netscape Navigator's, where the page gives none */
#define LINK_COLOR 0x0000EEL
#define VLINK_COLOR 0x551A8BL
#define NO_COLOR (-1L)

static long fore_now = NO_COLOR;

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

void color_page(const PageColors *pc)
{
    RGBColor c;
    rgb_of(pc->bg ? pc->rgb[pc->bg] : 0xFFFFFFL, &c);
    RGBBackColor(&c);
    fore_now = NO_COLOR;
}

void color_run(const PageColors *pc, long k, short link)
{
    unsigned char i = pc->runs[k];
    if (i) fore(pc->rgb[i]);
    else if (!link) fore(pc->text ? pc->rgb[pc->text] : 0L);
    else if (pc->seen && pc->seen[link - 1]) fore(pc->vlink ? pc->rgb[pc->vlink] : VLINK_COLOR);
    else fore(pc->link ? pc->rgb[pc->link] : LINK_COLOR);
}

Boolean color_box(const PageColors *pc, long i)
{
    unsigned char k = pc->boxes[i];
    if (!k) return false;
    fore(pc->rgb[k]);
    return true;
}

void color_plain(void)
{
    ForeColor(blackColor);
    BackColor(whiteColor);
    fore_now = NO_COLOR;
}

void color_font(MillFontParams *p)
{
    GetForeColor(&p->color);
    GetBackColor(&p->back);
    p->depth = screen_depth;
}

void color_black(void)
{
    fore(0L);
}

void color_links(Layout *L, const char *page, Boolean (*seen)(const char *url))
{
    char url[300];
    long i;
    free(L->col.seen);
    L->col.seen = L->nlinks ? calloc(L->nlinks, 1) : NULL;
    for (i = 0; L->col.seen && i < L->nlinks; i++)
        L->col.seen[i] = !url_resolve(page, L->links[i], url, sizeof url) && seen(url);
}

static OSErr stage_call(MillStageParams *s)
{
    return plugin_stage(s);
}

static int stage_err(OSErr err) { return err == noErr ? 0 : err == memFullErr ? IMAGE_NO_MEMORY : -1; }

int pstage_begin(void **c, short w, short h, short sw, short sh)
{
    MillStageParams s;
    OSErr err;
    memset(&s, 0, sizeof s);
    s.what = millStageBegin;
    s.w = w; s.h = h; s.sw = sw; s.sh = sh;
    err = stage_call(&s);
    *c = err == noErr ? s.canvas : NULL;
    return *c ? 0 : err == noErr ? IMAGE_NO_MEMORY : stage_err(err);
}

int pstage_source(void *c, short sw, short sh)
{
    MillStageParams s;
    memset(&s, 0, sizeof s);
    s.what = millStageSource;
    s.canvas = c;
    s.sw = sw; s.sh = sh;
    return stage_err(stage_call(&s));
}

void pstage_palette(void *c, short n, const unsigned char *rgb)
{
    MillStageParams s;
    memset(&s, 0, sizeof s);
    s.what = millStagePalette;
    s.canvas = c;
    s.count = n;
    s.pixels = rgb;
    stage_call(&s);
}

void pstage_rect(void *c, short x, short y, short w, short h, short kind, const unsigned char *px, const unsigned char *opaque)
{
    MillStageParams s;
    memset(&s, 0, sizeof s);
    s.what = millStageRect;
    s.canvas = c;
    s.x = x; s.y = y; s.w = w; s.h = h;
    s.kind = kind;
    s.pixels = px;
    s.opaque = opaque;
    stage_call(&s);
}

int pstage_finish(void *c, int photo, Bitmap1 *out)
{
    MillStageParams s;
    OSErr err;
    memset(out, 0, sizeof *out);
    memset(&s, 0, sizeof s);
    s.what = millStageFinish;
    s.canvas = c;
    s.photo = (short)photo;
    s.picture = (MillPicture *)out;
    err = stage_call(&s);
    if (err == noErr && !out->bits) err = memFullErr;
    return stage_err(err);
}

void pstage_end(void *c)
{
    MillStageParams s;
    if (!c) return;
    memset(&s, 0, sizeof s);
    s.what = millStageEnd;
    s.canvas = c;
    stage_call(&s);
}

void pstage_draw(const Bitmap1 *b, const Rect *in)
{
    MillStageParams s;
    memset(&s, 0, sizeof s);
    s.what = millStageDraw;
    s.picture = (MillPicture *)b;
    s.bounds = *in;
    stage_call(&s);
}

void pstage_free(Bitmap1 *b)
{
    MillStageParams s;
    if (!b->bits && !b->mask) return;
    memset(&s, 0, sizeof s);
    s.what = millStageFree;
    s.picture = (MillPicture *)b;
    stage_call(&s);
    b->bits = b->mask = NULL;
}

int pstage_from_bitmap(Bitmap1 *b)
{
    Bitmap1 out;
    void *c;
    unsigned char *row;
    short x, y, w = b->w, h = b->h;
    int err;
    if (!(row = malloc(2L * w))) { image_free(b); return IMAGE_NO_MEMORY; }
    if ((err = pstage_begin(&c, w, h, w, h)) != 0) { free(row); image_free(b); return err; }
    for (y = 0; y < h; y++) {
        const unsigned char *bits = b->bits + (long)y * b->row_bytes, *mask = b->mask ? b->mask + (long)y * b->row_bytes : NULL;
        for (x = 0; x < w; x++) {
            row[x] = bits[x >> 3] & (0x80 >> (x & 7)) ? 0 : 255;
            row[w + x] = !mask || (mask[x >> 3] & (0x80 >> (x & 7)));
        }
        pstage_rect(c, 0, y, w, 1, millPixelsGray, row, b->mask ? row + w : NULL);
    }
    free(row);
    image_free(b);
    err = pstage_finish(c, 0, &out);
    pstage_end(c);
    if (!err) *b = out;
    return err;
}

pascal void h_color_ramp(const RGBColor *fore, const RGBColor *back, short count, long *pixels)
{
    short i;
    for (i = 0; i < count; i++) {
        RGBColor c;
        long n = count > 1 ? count - 1 : 1;
        c.red = (unsigned short)(back->red + ((long)fore->red - back->red) * i / n);
        c.green = (unsigned short)(back->green + ((long)fore->green - back->green) * i / n);
        c.blue = (unsigned short)(back->blue + ((long)fore->blue - back->blue) * i / n);
        if (sys_color) pixels[i] = Color2Index(&c);
        else pixels[i] = ((long)c.red * 77 + (long)c.green * 151 + (long)c.blue * 28) >> 8 < 32768;
    }
}
