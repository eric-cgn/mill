/* Host tests for the Image Formats Plug-In's decoders (plugins/images): every fixture in
   tests/fixtures/images (made by its make.py) decoded a byte at a time, a few bytes at a
   time, and all at once, and checked against the test card it was drawn from, once with the
   sink asking for grays and once for RGB; then cut short, scrambled, and starved of memory,
   which must end cleanly. The grays each decoder gives are written to tests/out/img-*.pgm,
   and the RGB to tests/out/img-*.ppm, for looking at. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../plugins/images/images.h"

/* Inflate: Mill's own, called directly here (a Plug-In calls it through the host) */
static void *t_gz_begin(void *ref, const GzMem *mem, int raw, gz_out out, void *out_ref)
{
    (void)ref;
    return gz_begin_with(mem, raw, out, out_ref);
}
static const GzCalls test_gz = { NULL, t_gz_begin, gz_data, gz_unused, gz_end };

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); failures++; } } while (0)

/* ---- the test card, as make.py draws it ---- */

static int card(int x, int y, int w, int h)
{
    double cx = w / 2.0, cy = h / 2.0, r = (w < h ? w : h) * 0.4, dx = x + 0.5 - cx, dy = y + 0.5 - cy;
    double d = __builtin_sqrt(dx * dx + dy * dy), t = r * 0.08 > 1.5 ? r * 0.08 : 1.5;
    if (__builtin_fabs(dx) < r * 0.3 && __builtin_fabs(dy) < r * 0.3) return 255;
    if (__builtin_fabs(d - r) < t) return 0;
    return (int)(255.0 * x / (w - 1 > 1 ? w - 1 : 1));
}

/* The card in color, as make.py's color() draws it */
static void color_rgb(int x, int y, int w, int h, int *c)
{
    int g = card(x, y, w, h);
    c[0] = c[1] = c[2] = g;
    if (g > 0 && g < 255) { c[1] = (g + 85 * (y * 3 / (h > 1 ? h : 1))) % 256; c[2] = 255 - g; }
}

/* make.py's tint(): each gray's color in a tinted color table */
static void tint(int v, int *c) { c[0] = v; c[1] = (v * 7) & 255; c[2] = 255 - v; }

/* ---- a sink that keeps the image at its own size ---- */

typedef struct {
    short w, h, starts, photo;
    int want;                   /* the kind it asks for, IMG_GRAY or IMG_RGB */
    int kinds;                  /* the kinds of rows that came, a bit for each */
    unsigned char *px, *rgb;    /* grays, and red, green, and blue (a gray's three the same) */
    long allocs, fail_at;       /* fail the fail_at'th allocation (0: never) */
    int drew;                   /* draw_pict: calls, and what it was given */
    long pict_len;
    short pict_w, pict_h;
    unsigned char pict_last;
} Sink;

/* The image at w x h, all white */
static void s_make(Sink *s, short w, short h)
{
    free(s->px);
    free(s->rgb);
    s->px = malloc((long)w * h);
    s->rgb = malloc(3L * w * h);
    memset(s->px, 255, (long)w * h);
    memset(s->rgb, 255, 3L * w * h);
    s->w = w; s->h = h;
}
static int s_start(void *ref, short w, short h, int photo, short *dw, short *dh, int *kind)
{
    Sink *s = ref;
    *kind = s->want;
    if (w < 1 || h < 1) return IMG_BAD;
    s->starts++;
    CHECK(s->starts == 1);
    if (s->starts > 1) return IMG_BAD;
    s_make(s, w, h);
    *dw = w; *dh = h;
    s->photo = (short)photo;
    return 0;
}
/* The rows come at another size: here, the image is kept at that size */
static int s_scale(void *ref, short w, short h)
{
    Sink *s = ref;
    CHECK(s->starts == 1);
    if (w < 1 || h < 1 || s->starts != 1) return IMG_BAD;
    s_make(s, w, h);
    return 0;
}
static void s_rows(void *ref, short x, short y, short w, short h, int kind, const unsigned char *px, const unsigned char *opaque)
{
    Sink *s = ref;
    short i, j;
    CHECK(opaque == NULL);      /* only PNG's (tests/test_png.c) */
    CHECK(s->px != NULL);
    CHECK(kind == IMG_GRAY || kind == IMG_RGB);
    s->kinds |= 1 << kind;
    for (j = 0; j < h; j++)
        for (i = 0; i < w; i++) {
            long at = (long)(y + j) * s->w + x + i, k = (long)j * w + i;
            unsigned char *c = s->rgb + 3 * at;
            CHECK(x + i >= 0 && x + i < s->w && y + j >= 0 && y + j < s->h);
            if (x + i < 0 || x + i >= s->w || y + j < 0 || y + j >= s->h) continue;
            if (kind == IMG_RGB) {
                c[0] = px[3 * k]; c[1] = px[3 * k + 1]; c[2] = px[3 * k + 2];
                s->px[at] = IMG_LUM(c[0], c[1], c[2]);
            } else c[0] = c[1] = c[2] = s->px[at] = px[k];
        }
}
static void *s_alloc(void *ref, long n)
{
    Sink *s = ref;
    if (++s->allocs == s->fail_at) return NULL;
    return malloc(n);
}
static void s_release(void *ref, void *p) { (void)ref; free(p); }
static int s_draw_pict(void *ref, const unsigned char *pic, long len, short w, short h)
{
    Sink *s = ref;
    s->drew++;
    s->pict_len = len;
    s->pict_w = w; s->pict_h = h;
    s->pict_last = pic[len - 1];
    return 0;
}

static unsigned char *slurp(const char *name, long *len)
{
    char path[256];
    FILE *f;
    unsigned char *b;
    snprintf(path, sizeof path, "tests/fixtures/images/%s", name);
    if (!(f = fopen(path, "rb"))) { printf("FAIL: no %s\n", path); failures++; return NULL; }
    fseek(f, 0, SEEK_END);
    *len = ftell(f);
    fseek(f, 0, SEEK_SET);
    b = malloc(*len + 1);
    if (fread(b, 1, *len, f) != (size_t)*len) *len = 0;
    fclose(f);
    return b;
}

/* Decode d in pieces of piece bytes: the last data's answer (IMG_DONE...) */
static int decode(int format, const unsigned char *d, long len, long piece, Sink *s)
{
    ImgSink k;
    void *dec;
    long pos = 0;
    int r = IMG_MORE;
    long fail = s->fail_at;
    int want = s->want;
    free(s->px);
    free(s->rgb);
    memset(s, 0, sizeof *s);
    s->fail_at = fail;
    s->want = want;
    k.ref = s; k.start = s_start; k.scale = s_scale; k.rows = s_rows; k.alloc = s_alloc; k.release = s_release;
    k.draw_pict = s_draw_pict;
    k.flags = 0;
    k.gz = &test_gz;
    if (!(dec = img_begin(format, &k))) return IMG_NO_MEMORY;
    while (pos < len && r == IMG_MORE) {
        long n = len - pos < piece ? len - pos : piece;
        r = img_data(dec, d + pos, n);
        pos += n;
    }
    if (r == IMG_MORE) r = img_data(dec, d + pos, 0);
    img_end(dec);
    return r;
}

static void save(const Sink *s, const char *name)
{
    char path[256];
    FILE *f;
    int rgb = s->want == IMG_RGB;
    snprintf(path, sizeof path, "tests/out/img-%s.%s", name, rgb ? "ppm" : "pgm");
    if (!s->px || !(f = fopen(path, "wb"))) return;
    fprintf(f, "P%d\n%d %d\n255\n", rgb ? 6 : 5, s->w, s->h);
    fwrite(rgb ? s->rgb : s->px, 1, (long)s->w * s->h * (rgb ? 3 : 1), f);
    fclose(f);
}

/* What the card is drawn as: a bitmap, grays, the card in color, grays through a tinted color
   table, or PICT 2's quarters (with PICT2T, its first quarter tinted) */
enum { BILEVEL, GRAY, COLOR, TINT, PICT2, PICT2T };

/* What pixel x, y should be: its red, green, and blue in c */
static void expect(int kind, int x, int y, int w, int h, int *c)
{
    if (kind == BILEVEL) c[0] = c[1] = c[2] = card(x, y, w, h) < 128 ? 0 : 255;
    else if (kind == GRAY) c[0] = c[1] = c[2] = card(x, y, w, h);
    else if (kind == COLOR) color_rgb(x, y, w, h, c);
    else if (kind == TINT) tint(card(x, y, w, h), c);
    else {
        /* PICT 2's quarters: an 8-bit card, a 32-bit and a 16-bit color one, and a
           half-size bitmap stretched */
        int qw = w / 2, qh = h / 2, qx = x % qw, qy = y % qh;
        if (x < qw && y < qh) expect(kind == PICT2T ? TINT : GRAY, qx, qy, qw, qh, c);
        else if (y < qh || x < qw) color_rgb(qx, qy, qw, qh, c);
        else expect(BILEVEL, qx / 2, qy / 2, qw / 2, qh / 2, c);
    }
}

/* How far the pixels are from the card's: how many are more than tol off. For grays, a color's
   gray is IMG_LUM's, as the decoders make it. */
static long misses(const Sink *s, int kind, int tol)
{
    long bad = 0;
    int x, y, i;
    for (y = 0; y < s->h; y++)
        for (x = 0; x < s->w; x++) {
            int c[3], want, got = s->px[(long)y * s->w + x];
            expect(kind, x, y, s->w, s->h, c);
            want = IMG_LUM(c[0], c[1], c[2]);
            if (s->want == IMG_RGB) {
                const unsigned char *g = s->rgb + 3 * ((long)y * s->w + x);
                for (i = 0; i < 3; i++)
                    if (g[i] - c[i] > tol || c[i] - g[i] > tol) { bad++; break; }
            } else if (got - want > tol || want - got > tol) bad++;
        }
    return bad;
}

/* rgb_kind: the kind of rows the decoder must give when asked for RGB */
static void one(const char *name, int format, short w, short h, int kind, int tol, int rgb_kind)
{
    static const long pieces[] = { 1, 7, 1L << 20 };
    unsigned char *d, *first = NULL;
    long len, k, n;
    int want;
    Sink s;
    memset(&s, 0, sizeof s);
    if (!(d = slurp(name, &len))) return;
    for (want = IMG_GRAY; want <= IMG_RGB; want++) {
        s.want = want;
        n = (long)w * h * (want == IMG_RGB ? 3 : 1);
        for (k = 0; k < 3; k++) {
            int r = decode(format, d, len, pieces[k], &s);
            const unsigned char *got = want == IMG_RGB ? s.rgb : s.px;
            if (r != IMG_DONE || s.w != w || s.h != h) printf("  %s: piece %ld: %d, %dx%d\n", name, pieces[k], r, s.w, s.h);
            CHECK(r == IMG_DONE && s.w == w && s.h == h);
            if (!s.px || s.w != w || s.h != h) break;
            /* grays when they're asked for, and the decoder's own kind for RGB */
            if (s.kinds != (want == IMG_RGB ? rgb_kind : 1 << IMG_GRAY)) printf("  %s: kinds %d asked for %d\n", name, s.kinds, want);
            CHECK(s.kinds == (want == IMG_RGB ? rgb_kind : 1 << IMG_GRAY));
            if (!k) {
                long m = misses(&s, kind, tol);
                if (m) printf("  %s%s: %ld of %ld pixels off\n", name, want == IMG_RGB ? " (RGB)" : "", m, (long)w * h);
                CHECK(m == 0);
                save(&s, name);
                first = malloc(n);
                memcpy(first, got, n);
            } else CHECK(!memcmp(first, got, n));    /* however it comes */
        }
        free(first);
        first = NULL;
    }
    s.want = IMG_GRAY;
    free(s.px);
    free(s.rgb);
    free(d);
}

/* Cut short at every length (to 600 bytes, then in steps), scrambled bytes, and memory
   that runs out at each allocation: any answer will do, as long as nothing goes wrong */
static void robust(const char *name, int format, int want)
{
    unsigned char *d, *e;
    long len, cut, i, k;
    unsigned seed = 12345;
    Sink s;
    memset(&s, 0, sizeof s);
    s.want = want;
    if (!(d = slurp(name, &len))) return;
    for (cut = 0; cut < len; cut += cut < 600 ? 1 : 97) decode(format, d, cut, 5, &s);
    e = malloc(len);
    for (k = 0; k < 300; k++) {
        memcpy(e, d, len);
        for (i = 0; i < 1 + (long)(k % 6); i++) {
            seed = seed * 1103515245 + 12345;
            e[(seed >> 8) % len] ^= (unsigned char)(1 + (seed >> 20) % 255);
        }
        decode(format, e, len, 1 + k % 13, &s);
    }
    for (k = 1; k < 16; k++) {
        int r;
        s.fail_at = k;
        r = decode(format, d, len, 64, &s);
        if (r != IMG_DONE && r != IMG_NO_MEMORY) printf("  %s: allocation %ld failing: %d\n", name, k, r);
        CHECK(r == IMG_DONE || r == IMG_NO_MEMORY);
        s.fail_at = 0;
    }
    free(e);
    free(s.px);
    free(s.rgb);
    free(d);
}

static void test_pict_v1(void)
{
    unsigned char *d;
    long len;
    Sink s;
    memset(&s, 0, sizeof s);
    if (!(d = slurp("card-v1.pict", &len))) return;
    /* checked as it comes, then drawn by the System at the size Mill picked, whichever kind
       Mill asks for */
    CHECK(decode(IMG_PICT, d, len, 3, &s) == IMG_DONE && s.drew == 1 && s.pict_len == len - 512 &&
          s.pict_w == 48 && s.pict_h == 32 && s.pict_last == 0xFF);
    s.want = IMG_RGB;
    CHECK(decode(IMG_PICT, d, len, 3, &s) == IMG_DONE && s.drew == 1 && s.pict_w == 48 && s.pict_h == 32);
    s.want = IMG_GRAY;
    /* cut short: drawn up to its last whole opcode, with an end put there */
    CHECK(decode(IMG_PICT, d, len - 40, 3, &s) == IMG_DONE && s.drew == 1 && s.pict_len < len - 512 && s.pict_last == 0xFF);
    /* an opcode version 1 hasn't got: never drawn */
    d[512 + 12] = 0xC0;
    CHECK(decode(IMG_PICT, d, len, 3, &s) == IMG_BAD && s.drew == 0);
    free(s.px);
    free(s.rgb);
    free(d);
}

static void test_pnm(void)
{
    static const char *const plain[] = { "P1\n# a comment\n3 2\n1 0 1\n0 1 0\n", "P1 3 2 101010" };
    static const unsigned char raw[] = { 'P', '4', ' ', '3', ' ', '2', '\n', 0xA0, 0x40 };
    static const unsigned char rgb16[] = { 'P', '6', ' ', '1', ' ', '1', ' ', '6', '5', '5', '3', '5', '\n', 255, 255, 0, 0, 0, 0 };
    Sink s;
    int k;
    memset(&s, 0, sizeof s);
    for (k = 0; k < 2; k++) {
        CHECK(decode(IMG_PNM, (const unsigned char *)plain[k], strlen(plain[k]), 1, &s) == IMG_DONE);
        CHECK(s.w == 3 && s.h == 2 && s.px[0] == 0 && s.px[1] == 255 && s.px[4] == 0 && s.photo == 0);
    }
    CHECK(decode(IMG_PNM, raw, sizeof raw, 1, &s) == IMG_DONE && s.w == 3 && s.px[0] == 0 && s.px[1] == 255 && s.px[4] == 0);
    CHECK(decode(IMG_PNM, rgb16, sizeof rgb16, 2, &s) == IMG_DONE && s.px[0] == 77 && s.photo == 1);
    CHECK(decode(IMG_PNM, (const unsigned char *)"P7 1 1", 6, 6, &s) == IMG_BAD);
    s.want = IMG_RGB;
    CHECK(decode(IMG_PNM, rgb16, sizeof rgb16, 2, &s) == IMG_DONE && s.kinds == 1 << IMG_RGB &&
          s.rgb[0] == 255 && s.rgb[1] == 0 && s.rgb[2] == 0 && s.photo == 1);
    {
        /* a PPM too wide for its row's samples to count gives grays, and one just narrow
           enough gives RGB */
        long w, n;
        for (w = 32767 / 3; w <= 32767 / 3 + 1; w++) {
            unsigned char *d = malloc(32 + 3 * w);
            n = sprintf((char *)d, "P6 %ld 1 255\n", w);
            memset(d + n, 200, 3 * w);
            CHECK(decode(IMG_PNM, d, n + 3 * w, 4096, &s) == IMG_DONE && s.w == w &&
                  s.kinds == 1 << (w <= 32767 / 3 ? IMG_RGB : IMG_GRAY) && s.px[w - 1] == 200);
            free(d);
        }
    }
    s.want = IMG_GRAY;
    free(s.px);
    free(s.rgb);
}

/* RLE8 with a delta: the row it skips stays white past where it moved to, in grays and RGB */
static void test_rle_delta(const char *name, int kind)
{
    unsigned char *d;
    long len, m, x, white;
    int want;
    Sink s;
    memset(&s, 0, sizeof s);
    if (!(d = slurp(name, &len))) return;
    for (want = IMG_GRAY; want <= IMG_RGB; want++) {
        s.want = want;
        CHECK(decode(IMG_BMP, d, len, 3, &s) == IMG_DONE && s.w == 37 && s.h == 21);
        if (!s.px) break;
        m = misses(&s, kind, 1);
        if (m <= 0 || m > 40) printf("  %s: %ld off\n", name, m);
        CHECK(m > 0 && m <= 40);
        /* the pixels that are off are the white ones it skipped */
        for (x = white = 0; x < (long)s.w * s.h; x++) white += !memcmp(s.rgb + 3 * x, "\377\377\377", 3);
        CHECK(white >= m);
        save(&s, name);
    }
    s.want = IMG_GRAY;
    free(s.px);
    free(s.rgb);
    free(d);
}

int main(void)
{
    /* the kinds of rows each gives when asked for RGB: MacPaint, XBM, PBM, and PGM always
       give grays, and a PICT 2's bitmap does too */
    enum { G = 1 << IMG_GRAY, C = 1 << IMG_RGB };
    one("card.mac", IMG_MACPAINT, 576, 720, BILEVEL, 0, G);
    one("card11.xbm", IMG_XBM, 37, 21, BILEVEL, 0, G);
    one("card10.xbm", IMG_XBM, 37, 21, BILEVEL, 0, G);
    one("card-p1.pnm", IMG_PNM, 23, 17, BILEVEL, 0, G);
    one("card-p2.pnm", IMG_PNM, 23, 17, GRAY, 0, G);
    one("card-p3.pnm", IMG_PNM, 23, 17, COLOR, 1, C);
    one("card-p4.pnm", IMG_PNM, 23, 17, BILEVEL, 0, G);
    one("card-p5.pnm", IMG_PNM, 23, 17, GRAY, 0, G);
    one("card-p6.pnm", IMG_PNM, 23, 17, COLOR, 1, C);
    one("card1.bmp", IMG_BMP, 37, 21, BILEVEL, 0, C);
    one("card4.bmp", IMG_BMP, 37, 21, GRAY, 17, C);
    one("card8.bmp", IMG_BMP, 37, 21, GRAY, 1, C);
    one("card8t.bmp", IMG_BMP, 37, 21, TINT, 1, C);
    one("card24.bmp", IMG_BMP, 37, 21, COLOR, 1, C);
    one("card-os2.bmp", IMG_BMP, 37, 21, GRAY, 1, C);
    one("card-rle4.bmp", IMG_BMP, 37, 21, GRAY, 17, C);
    one("card-v2.pict", IMG_PICT, 48, 32, PICT2, 9, G | C);
    one("card-v2x.pict", IMG_PICT, 96, 64, PICT2, 9, G | C);
    one("card-wide.pict", IMG_PICT, 420, 16, PICT2, 9, G | C);
    one("card-v2t.pict", IMG_PICT, 48, 32, PICT2T, 9, G | C);
    test_rle_delta("card-rle8.bmp", GRAY);
    test_rle_delta("card-rle8t.bmp", TINT);
    test_pict_v1();
    test_pnm();
    {
        static const struct { const char *name; int format; } all[] = {
            { "card.mac", IMG_MACPAINT }, { "card11.xbm", IMG_XBM }, { "card10.xbm", IMG_XBM },
            { "card-p1.pnm", IMG_PNM }, { "card-p3.pnm", IMG_PNM }, { "card-p6.pnm", IMG_PNM }, { "card1.bmp", IMG_BMP },
            { "card8.bmp", IMG_BMP }, { "card24.bmp", IMG_BMP }, { "card-os2.bmp", IMG_BMP }, { "card-rle8.bmp", IMG_BMP },
            { "card-rle4.bmp", IMG_BMP }, { "card-v1.pict", IMG_PICT }, { "card-v2.pict", IMG_PICT },
            { "card-v2x.pict", IMG_PICT }, { "card-wide.pict", IMG_PICT }, { "card8t.bmp", IMG_BMP },
            { "card-rle8t.bmp", IMG_BMP }, { "card-v2t.pict", IMG_PICT }
        };
        unsigned k;
        for (k = 0; k < sizeof all / sizeof all[0]; k++) {
            robust(all[k].name, all[k].format, IMG_GRAY);
            robust(all[k].name, all[k].format, IMG_RGB);
        }
    }
    printf(failures ? "%d failures\n" : "images: all passed\n", failures);
    return failures != 0;
}
