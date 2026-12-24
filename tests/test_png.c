/* Host tests for the Image Formats Plug-In's PNG decoder (plugins/images/png.c): every file
   in tests/fixtures/png (made by its make.py, which checks each against PIL) decoded a byte at a time, a few bytes at a time,
   and all at once, with CRCs checked and not, and compared with its .ref.gz: every gray,
   every pixel's opacity, and each pixel given exactly once. Then the same again with the
   sink asking for RGB, against its .rgb.gz, where a color image must give RGB and a gray
   one grays. Then broken, cut short, too large, and starved of memory, which must end
   cleanly. The grays are written to tests/out/png-NAME.pgm, and the RGB to
   tests/out/png-NAME.ppm, for looking at. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../plugins/images/images.h"
#include "../src/core/inflate.h"

/* Inflate: Mill's own, called directly here (a Plug-In calls it through the host) */
static void *t_gz_begin(void *ref, const GzMem *mem, int raw, gz_out out, void *out_ref)
{
    (void)ref;
    return gz_begin_with(mem, raw, out, out_ref);
}
static const GzCalls test_gz = { NULL, t_gz_begin, gz_data, gz_unused, gz_end };

static int failures = 0, checks = 0;
#define CHECK(cond) do { checks++; if (!(cond)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); failures++; } } while (0)

/* ---- a sink that keeps the image at its own size ---- */

typedef struct {
    short w, h, sizes, photo;
    int want;                           /* the kind it asks for, IMG_GRAY or IMG_RGB */
    int kinds;                          /* the kinds of rows that came, a bit for each */
    unsigned char *gray, *op, *count;   /* count: how many times each pixel was given */
    unsigned char *rgb;                 /* three bytes a pixel, a gray's three the same */
    int mask;                           /* -1 until the first rows: whether it gave opacity */
    long rects;
    long allocs, fail_at;               /* fail the fail_at'th allocation (0: never) */
    long live, peak;                    /* bytes the decoder has */
} Sink;

static int s_start(void *ref, short w, short h, int photo, short *dw, short *dh, int *kind)
{
    Sink *s = ref;
    *kind = s->want;
    if (w < 1 || h < 1) return IMG_BAD;
    s->sizes++;
    CHECK(s->sizes == 1);
    if (s->sizes > 1) return IMG_BAD;
    *dw = s->w = w; *dh = s->h = h; s->photo = (short)photo;
    s->gray = malloc((long)w * h);
    s->rgb = malloc(3L * w * h);
    s->op = malloc((long)w * h);
    s->count = calloc((long)w * h, 1);
    memset(s->gray, 255, (long)w * h);
    memset(s->rgb, 255, 3L * w * h);
    memset(s->op, 1, (long)w * h);
    return 0;
}

static int s_scale(void *ref, short w, short h)
{
    (void)ref; (void)w; (void)h;
    CHECK(0);       /* PNG never shrinks */
    return IMG_BAD;
}

static void s_rows(void *ref, short x, short y, short w, short h, int kind, const unsigned char *px, const unsigned char *opaque)
{
    Sink *s = ref;
    short i, j;
    CHECK(s->gray != NULL);
    CHECK(kind == IMG_GRAY || kind == IMG_RGB);
    if (!s->gray) return;
    s->kinds |= 1 << kind;
    if (s->mask < 0) s->mask = opaque != NULL;
    CHECK(s->mask == (opaque != NULL));
    s->rects++;
    for (j = 0; j < h; j++)
        for (i = 0; i < w; i++) {
            long at = (long)(y + j) * s->w + x + i, k = (long)j * w + i;
            unsigned char *c = s->rgb + 3 * at;
            if (x + i < 0 || x + i >= s->w || y + j < 0 || y + j >= s->h) { CHECK(0); continue; }
            if (kind == IMG_RGB) {
                c[0] = px[3 * k]; c[1] = px[3 * k + 1]; c[2] = px[3 * k + 2];
                s->gray[at] = IMG_LUM(c[0], c[1], c[2]);
            } else c[0] = c[1] = c[2] = s->gray[at] = px[k];
            s->op[at] = opaque ? opaque[k] : 1;
            if (s->count[at] < 255) s->count[at]++;
        }
}

typedef struct { long n; } Head;

static void *s_alloc(void *ref, long n)
{
    Sink *s = ref;
    Head *h;
    if (++s->allocs == s->fail_at) return NULL;
    if (!(h = malloc(sizeof(Head) + n))) return NULL;
    h->n = n;
    s->live += n;
    if (s->live > s->peak) s->peak = s->live;
    return h + 1;
}

static void s_release(void *ref, void *p)
{
    Sink *s = ref;
    Head *h = (Head *)p - 1;
    s->live -= h->n;
    free(h);
}

static void s_clear(Sink *s)
{
    int want = s->want;
    free(s->gray); free(s->op); free(s->count); free(s->rgb);
    memset(s, 0, sizeof *s);
    s->mask = -1;
    s->want = want;
}

/* Decode d in pieces of piece bytes: the last png_data's answer */
static int decode(const unsigned char *d, long len, long piece, int crc, Sink *s)
{
    ImgSink k;
    void *dec;
    long pos = 0, fail = s->fail_at;
    int r = IMG_MORE;
    s_clear(s);
    s->fail_at = fail;
    k.ref = s; k.start = s_start; k.scale = s_scale; k.rows = s_rows; k.alloc = s_alloc; k.release = s_release;
    k.draw_pict = NULL;
    k.flags = crc ? IMG_CHECK_CRC : 0;
    k.gz = &test_gz;
    if (!(dec = img_begin(IMG_PNG, &k))) return IMG_NO_MEMORY;
    while (pos < len && r == IMG_MORE) {
        long n = len - pos < piece ? len - pos : piece;
        r = img_data(dec, d + pos, n);
        pos += n;
    }
    if (r == IMG_MORE) r = img_data(dec, d + pos, 0);
    img_end(dec);
    CHECK(s->live == 0);
    return r;
}

/* ---- files ---- */

static unsigned char *slurp(const char *name, long *len)
{
    char path[256];
    FILE *f;
    unsigned char *b;
    snprintf(path, sizeof path, "tests/fixtures/png/%s", name);
    if (!(f = fopen(path, "rb"))) { printf("FAIL: no %s\n", path); failures++; return NULL; }
    fseek(f, 0, SEEK_END);
    *len = ftell(f);
    fseek(f, 0, SEEK_SET);
    b = malloc(*len + 1);
    if (fread(b, 1, *len, f) != (size_t)*len) *len = 0;
    fclose(f);
    return b;
}

/* A .ref.gz, unpacked with Mill's own inflate */
typedef struct { unsigned char *b; long n, room; } Buf;

static int grow(void *ref, const unsigned char *p, long n)
{
    Buf *b = ref;
    if (b->n + n > b->room) { b->room = (b->n + n) * 2; b->b = realloc(b->b, b->room); }
    memcpy(b->b + b->n, p, n);
    b->n += n;
    return 0;
}

/* A .ref.gz's grays and opacity, and its .rgb.gz's red, green, and blue */
typedef struct { int w, h, mask; unsigned char *gray, *op, *rgb, *all, *all_rgb; } Ref;

static unsigned char *unpack(const char *file, Buf *b, int *w, int *h, int *mask)
{
    long len;
    unsigned char *z;
    void *g;
    int k;
    if (!(z = slurp(file, &len))) return NULL;
    g = gz_begin(grow, b);
    k = gz_data(g, z, len);
    gz_end(g);
    free(z);
    if (k != 1 || sscanf((char *)b->b, "%d %d %d", w, h, mask) != 3) { free(b->b); return NULL; }
    return (unsigned char *)memchr(b->b, '\n', b->n) + 1;
}

static int load_ref(const char *name, Ref *r)
{
    char file[128];
    Buf b = { NULL, 0, 0 }, c = { NULL, 0, 0 };
    int w, h, mask;
    snprintf(file, sizeof file, "%s.ref.gz", name);
    if (!(r->gray = unpack(file, &b, &r->w, &r->h, &r->mask))) return -1;
    r->all = b.b;
    r->op = r->gray + (long)r->w * r->h;
    snprintf(file, sizeof file, "%s.rgb.gz", name);
    if (!(r->rgb = unpack(file, &c, &w, &h, &mask)) || w != r->w || h != r->h || mask != r->mask) { free(b.b); free(c.b); return -1; }
    r->all_rgb = c.b;
    return 0;
}

static void free_ref(Ref *r) { free(r->all); free(r->all_rgb); }

static void save(const Sink *s, const char *name)
{
    char path[256];
    FILE *f;
    int rgb = s->want == IMG_RGB;
    snprintf(path, sizeof path, "tests/out/png-%s.%s", name, rgb ? "ppm" : "pgm");
    if (!s->gray || !(f = fopen(path, "wb"))) return;
    fprintf(f, "P%d\n%d %d\n255\n", rgb ? 6 : 5, s->w, s->h);
    fwrite(rgb ? s->rgb : s->gray, 1, (long)s->w * s->h * (rgb ? 3 : 1), f);
    fclose(f);
}

/* Whether the sink has exactly what ref says, each pixel given once: its grays, or its red,
   green, and blue when the sink asked for RGB */
static int same(const Sink *s, const Ref *r, const char *name, long piece)
{
    long i, n = (long)r->w * r->h, bad = 0, twice = 0;
    int rgb = s->want == IMG_RGB;
    if (s->w != r->w || s->h != r->h) { printf("  %s: %dx%d, not %dx%d\n", name, s->w, s->h, r->w, r->h); return 0; }
    if ((s->mask > 0) != r->mask) { printf("  %s: mask %d, not %d\n", name, s->mask, r->mask); return 0; }
    for (i = 0; i < n; i++) {
        /* where the page shows through, the pixel doesn't matter */
        int differs = rgb ? memcmp(s->rgb + 3 * i, r->rgb + 3 * i, 3) != 0 : s->gray[i] != r->gray[i];
        if ((differs && (!r->mask || r->op[i])) || (r->mask && s->op[i] != r->op[i])) {
            if (!bad && rgb)
                printf("  %s (RGB, pieces of %ld): (%ld, %ld) %d %d %d op %d, not %d %d %d %d\n", name, piece, i % r->w, i / r->w,
                       s->rgb[3 * i], s->rgb[3 * i + 1], s->rgb[3 * i + 2], s->op[i], r->rgb[3 * i], r->rgb[3 * i + 1], r->rgb[3 * i + 2], r->op[i]);
            else if (!bad)
                printf("  %s (pieces of %ld): (%ld, %ld) gray %d op %d, not %d %d\n", name, piece, i % r->w, i / r->w,
                       s->gray[i], s->op[i], r->gray[i], r->op[i]);
            bad++;
        }
        if (s->count[i] != 1) twice++;
    }
    if (twice) printf("  %s: %ld pixels not given exactly once\n", name, twice);
    return !bad && !twice;
}

/* ---- the tests ---- */

static const long PIECES[] = { 1, 7, 509, 1L << 30 };

/* The kind of rows a file must give when the sink asks for want: a truecolor or palette
   image gives what's asked for, and a gray one always grays (IHDR's color type, at byte 25) */
static int kind_for(const unsigned char *d, int want)
{
    return d[25] == 0 || d[25] == 4 ? IMG_GRAY : want;
}

/* crcs: 2 to decode with CRCs checked as well as not, 1 for not only */
static void test_ok(const char *name, const char *refname, const unsigned char *d, long len, int crcs)
{
    Ref r;
    Sink s;
    size_t k;
    int crc, want;
    memset(&s, 0, sizeof s);
    s.mask = -1;
    if (load_ref(refname, &r)) { CHECK(0); return; }
    for (want = IMG_GRAY; want <= IMG_RGB; want++) {
        s.want = want;
        for (crc = 0; crc < crcs; crc++)
            for (k = 0; k < sizeof PIECES / sizeof PIECES[0]; k++) {
                int got = decode(d, len, PIECES[k], crc, &s);
                if (got != IMG_DONE) printf("  %s: %d\n", name, got);
                CHECK(got == IMG_DONE);
                CHECK(s.sizes == 1);
                CHECK(s.kinds == 1 << kind_for(d, want));
                CHECK(same(&s, &r, name, PIECES[k]));
            }
        save(&s, name);
    }
    s.want = IMG_GRAY;
    s_clear(&s);
    free_ref(&r);
}

/* Every allocation failing in turn, for grays and for RGB: IMG_NO_MEMORY, nothing left
   allocated */
static void test_memory(const char *name, const unsigned char *d, long len, int want)
{
    Sink s;
    long k, total;
    memset(&s, 0, sizeof s);
    s.mask = -1;
    s.want = want;
    decode(d, len, 1L << 30, 0, &s);
    total = s.allocs;
    for (k = 1; k <= total; k++) {
        int r;
        s.fail_at = k;
        r = decode(d, len, 509, 0, &s);
        if (r != IMG_NO_MEMORY) printf("  %s: allocation %ld failing: %d\n", name, k, r);
        CHECK(r == IMG_NO_MEMORY);
    }
    s_clear(&s);
}

static void test_cut(const char *name, const unsigned char *d, long len, int interlaced, int want)
{
    Ref r;
    Sink s;
    long y, x, whole = 0;
    long n = want == IMG_RGB ? 3 : 1;
    memset(&s, 0, sizeof s);
    s.mask = -1;
    s.want = want;
    if (load_ref("broken", &r)) { CHECK(0); return; }
    CHECK(decode(d, len, 509, 0, &s) == IMG_DONE);
    CHECK(s.w == r.w && s.h == r.h);
    if (!interlaced && s.gray) {
        const unsigned char *got = n == 3 ? s.rgb : s.gray, *ref = n == 3 ? r.rgb : r.gray;
        for (y = 0; y < r.h; y++) {
            int same_row = 1, white = 1;
            for (x = 0; x < r.w * n; x++) {
                if (got[y * r.w * n + x] != ref[y * r.w * n + x]) same_row = 0;
                if (got[y * r.w * n + x] != 255) white = 0;
            }
            CHECK(same_row || white);
            whole += same_row;
        }
        CHECK(whole > 0);
        printf("  %s%s: %ld of %d rows\n", name, n == 3 ? " (RGB)" : "", whole, r.h);
    }
    if (interlaced && s.count) for (x = 0; x < (long)r.w * r.h; x++) CHECK(s.count[x] == 1);
    save(&s, name);
    s.want = IMG_GRAY;
    s_clear(&s);
    free_ref(&r);
}

int main(void)
{
    FILE *f = fopen("tests/fixtures/png/list.txt", "r");
    char line[200], name[100], kind[20], ref[100];
    int files = 0;
    if (!f) { printf("FAIL: no tests/fixtures/png/list.txt\n"); return 1; }
    while (fgets(line, sizeof line, f)) {
        char file[128];
        long len;
        unsigned char *d;
        Sink s;
        if (sscanf(line, "%99s %19s %99s", name, kind, ref) != 3) continue;
        snprintf(file, sizeof file, "%s.png", name);
        if (!(d = slurp(file, &len))) continue;
        files++;
        memset(&s, 0, sizeof s);
        s.mask = -1;
        if (!strcmp(kind, "ok")) {
            test_ok(name, ref, d, len, 2);
            test_memory(name, d, len, IMG_GRAY);
            test_memory(name, d, len, IMG_RGB);
            if (!strncmp(name, "big-", 4)) {
                decode(d, len, 1024, 0, &s);
                printf("  %s: %ld bytes at most, %ld rects\n", name, s.peak, s.rects);
                s.want = IMG_RGB;
                decode(d, len, 1024, 0, &s);
                printf("  %s (RGB): %ld bytes at most, %ld rects\n", name, s.peak, s.rects);
                s.want = IMG_GRAY;
            }
        } else if (!strcmp(kind, "bad")) {
            size_t k;
            for (k = 0; k < 2 * sizeof PIECES / sizeof PIECES[0]; k++) {
                int r;
                s.want = k & 1 ? IMG_RGB : IMG_GRAY;
                r = decode(d, len, PIECES[k / 2], 0, &s);
                if (r != IMG_BAD) printf("  %s: %d\n", name, r);
                CHECK(r == IMG_BAD);
            }
            s.want = IMG_GRAY;
        } else if (!strcmp(kind, "crc")) {
            test_ok(name, ref, d, len, 1);
            CHECK(decode(d, len, 7, 1, &s) == IMG_BAD);
        } else if (!strcmp(kind, "cut")) {
            test_cut(name, d, len, strstr(name, "-i") != NULL, IMG_GRAY);
            test_cut(name, d, len, strstr(name, "-i") != NULL, IMG_RGB);
        } else if (!strcmp(kind, "large")) {
            CHECK(decode(d, len, 509, 0, &s) == IMG_TOO_LARGE);
            s.want = IMG_RGB;
            CHECK(decode(d, len, 509, 0, &s) == IMG_TOO_LARGE);
            s.want = IMG_GRAY;
        } else if (!strcmp(kind, "any")) {
            size_t k;
            for (k = 0; k < sizeof PIECES / sizeof PIECES[0]; k++) {
                s.want = IMG_GRAY;
                decode(d, len, PIECES[k], 1, &s), decode(d, len, PIECES[k], 0, &s);
                s.want = IMG_RGB;
                decode(d, len, PIECES[k], 1, &s), decode(d, len, PIECES[k], 0, &s);
            }
            s.want = IMG_GRAY;
        }
        s_clear(&s);
        free(d);
    }
    fclose(f);
    printf("%d files, %d checks: %s (%d failed)\n", files, checks, failures ? "FAILED" : "ok", failures);
    return failures != 0;
}
