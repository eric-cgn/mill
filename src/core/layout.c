#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#include "layout.h"

#define MARGIN 8
#define INDENT 24
#define BULLET 0xA5  /* Mac Roman bullet */
#define MAX_COLS 64
#define WIDE 30000   /* "no wrapping" when measuring */

/* HTML font sizes 1..7 in points, one to one, for fixed text too ([0] is unused) */
static const short SIZES[8] = { 9, 9, 10, 12, 14, 18, 24, 36 };

/* A size or distance at the page's zoom (zn over 9), in whole pixels; one that's there stays at least 1 */
static short zoom_px(short zn, long v)
{
    long r;
    if (zn == 9 || v == 0) return (short)v;
    r = (v * zn + (v < 0 ? -4 : 4)) / 9;
    return (short)(r == 0 ? (v < 0 ? -1 : 1) : r);
}
#define ZS(S, v) zoom_px((S)->zn, (v))

enum { ALIGN_LEFT, ALIGN_CENTER, ALIGN_RIGHT };
/* Measuring lays content out and throws it away: at width 0 (every break taken) for
   its narrowest, and unwrapped for its widest */
enum { LAYOUT, MEASURE_MIN, MEASURE_MAX };

typedef struct {
    short font, size_index;
    unsigned char face;
    unsigned char color;    /* FONT COLOR, an index into the page's colors (0: its text or link color) */
    short link;
    char pre, align, hidden;
    char dark;              /* on a dark background: text goes white */
    unsigned char back;     /* the BGCOLOR of the cell it's in, an index into the page's colors (0: the page's) */
} Ctx;

/* A table measured for an enclosing table: its narrowest and widest, and each cell's (two
   shorts a cell, or NULL without the memory), for when it's laid out */
typedef struct { long node; short min, max; short *cells; long ncells; } Measured;

/* What's been measured in a style: the width of a space, and the height of a line */
#define STYLES 8
typedef struct { MStyle s; short space, asc, desc, lead; char has_space, has_line, has_adds, adds; } Styled;

/* A word's width in a style, from the page's text: measured once, then looked up in the
   pair of slots its letters and style pick (a new word takes the older one's place). A
   table's cells are laid out three times, narrowest, widest, and for real, and words repeat. */
#define WORDS 512
typedef struct { long text; short len, width; MStyle s; } Word;

typedef struct {
    Measured *tables; long n, cap, step;
    int shown;              /* the progress last reported */
    int stopped;            /* progress said to stop */
    Styled styles[STYLES], *last; int nstyles, next_style;
    struct { const char *face; short font; } faces[4]; int nfaces;     /* FONT FACE= lists looked up */
    Word *words;            /* WORDS of them, or NULL without the memory: then measured each time */
} Shared;

/* A floating image (ALIGN=LEFT or RIGHT): text keeps to the side of edge until y reaches bottom */
#define MAX_FLOATS 8
typedef struct { long bottom; short edge; char right; } Float;
typedef struct { long node; Ctx c; } Waiting;   /* a float met mid-line, placed once the line ends */

typedef struct {
    Layout *L;
    const Doc *d;
    const Metrics *m;
    Shared *sh;             /* measured tables, so nested ones are measured once */
    long y, top;            /* pen; top of the current box, where gaps collapse */
    short left, right;      /* current block margins */
    short x;                /* pen within the current line */
    short zn;               /* zoom: distances are times zn over 9 */
    short zt;               /* and text sizes times zt over 9 (zn is 9 when only the text is scaled) */
    short lead;             /* a tab began the line: where its first text starts, from the margin */
    long line_first;        /* first run of the current line */
    long pending_gap;
    int space;              /* a collapsed space is waiting before the next word */
    char fresh;             /* the next word starts a run of its own (a DD beside its DT) */
    int brk;                /* the line may break here without a space (after an image) */
    char align;
    char marker[20]; short marker_len;  /* list marker waiting for its item's first line */
    char marker_shape;      /* ...a drawn bullet instead of marker's text: 1 + MARK_DISC, _CIRCLE, or _SQUARE */
    char lstyle;            /* this list's TYPE: OL '1' 'a' 'A' 'i' 'I'; UL 'd' disc, 'c' circle, 's' square */
    short basefont;         /* BASEFONT SIZE, what FONT SIZE=+n and -n count from (3) */
    int measure;
    char lazy;              /* measuring for the widest: the line's last run has grown by words whose widths were
                               added up, and is measured whole when it's done (settle) */
    short extent;           /* right edge of the widest line so far */
    Float fl[MAX_FLOATS]; int nfl;      /* this flow's floats (a table cell has its own) */
    Waiting wait[MAX_FLOATS]; int nwait;
    long before;            /* the sibling walked just before the node walk is given (-1: none), for a DD's DT */
    int oom;
} State;

/* ------------------------------------------------------------ buffers */

static char *copy_string(const char *s)
{
    size_t n = strlen(s) + 1;
    char *c = malloc(n);
    if (c) memcpy(c, s, n);
    return c;
}

/* The lists start with room for what the layout is likely to need (layout_doc_room). When
   one runs short, it grows by a fixed step, never by doubling. */
#define STEP_LINES 64
#define STEP_RUNS 64
#define STEP_GEN 256
#define STEP_LINKS 32
#define STEP_ANCHORS 16
#define STEP_BOXES 32
#define STEP_CELLS 16
#define STEP_COLORS 16

static int grow(void **p, long *cap, long need, long size, long step)
{
    long n;
    void *q;
    if (need <= *cap) return 0;
    n = *cap + step;
    if (n < need) n = need;
    if (!(q = realloc(*p, n * size))) return -1;
    *p = q;
    *cap = n;
    return 0;
}

__attribute__((optimize("O2"))) static MStyle style_of(const State *S, const Ctx *c)
{
    MStyle s;
    s.font = c->pre ? FONT_FIXED : c->font;
    /* PRE follows the ladder like other text: Mill's own text pages use SIZE=2, 10 points,
       where Courier and Mill Mono are 6 pixels a character, so 80 columns fit a Plus's window */
    s.size = zoom_px(S->zt, SIZES[c->size_index < 1 ? 1 : c->size_index > 7 ? 7 : c->size_index]);
    if (s.size < 9) s.size = 9;     /* zoomed out, text stops at 9 points, the smallest bitmap */
    s.face = c->face | (c->link ? FACE_UNDERLINE : 0) | (c->dark ? FACE_INVERSE : 0);
    return s;
}

/* ------------------------------------------------------------ measuring, remembered */

static int same_style(const MStyle *a, const MStyle *b)
{
    return a->font == b->font && a->size == b->size && a->face == b->face;
}

/* (mostly the style asked for last) */
static Styled *styled(State *S, const MStyle *s)
{
    Shared *sh = S->sh;
    Styled *y = sh->last;
    int i;
    if (y && same_style(&y->s, s)) return y;
    for (i = 0; i < sh->nstyles; i++) if (same_style(&sh->styles[i].s, s)) return sh->last = &sh->styles[i];
    y = sh->nstyles < STYLES ? &sh->styles[sh->nstyles++] : &sh->styles[sh->next_style++ % STYLES];
    y->s = *s;
    y->has_space = y->has_line = y->has_adds = 0;
    return sh->last = y;
}

static int adds_up(State *S, const MStyle *s)
{
    Styled *y;
    if (!S->m->adds_up) return 0;
    y = styled(S, s);
    if (!y->has_adds) {
        y->adds = S->m->adds_up(S->m->ctx, s) != 0;
        y->has_adds = 1;
    }
    return y->adds;
}

static short space_width(State *S, const MStyle *s)
{
    Styled *y = styled(S, s);
    if (!y->has_space) {
        y->space = (short)S->m->text_width(S->m->ctx, s, " ", 1);
        y->has_space = 1;
    }
    return y->space;
}

static void line_metrics(State *S, const MStyle *s, short *a, short *d, short *l)
{
    Styled *y = styled(S, s);
    if (!y->has_line) {
        S->m->font_metrics(S->m->ctx, s, &y->asc, &y->desc, &y->lead);
        y->has_line = 1;
    }
    *a = y->asc;
    *d = y->desc;
    *l = y->lead;
}

/* A word of the page's text (len bytes at text) */
/* (as the cache's words are short, compared here rather than with memcmp) */
static int same_text(const char *a, const char *b, short n)
{
    while (n-- > 0) if (*a++ != *b++) return 0;
    return 1;
}

__attribute__((optimize("O2"))) static long word_width(State *S, const MStyle *s, long text, long len)
{
    const char *t = S->d->text + text;
    const unsigned char *p = (const unsigned char *)t, *e = p + len;
    unsigned short h = (unsigned short)(len + s->font + s->size * 3 + s->face * 5);   /* 16 bits: quicker on a 68000 */
    long i;
    Word *w;
    if (!S->sh->words || len > 0x7FFF) return S->m->text_width(S->m->ctx, s, t, len);
    while (p < e) h = (unsigned short)((h << 5) + h + *p++);
    w = &S->sh->words[(h ^ h >> 7) & (WORDS - 2)];
    if (w->len == len && same_style(&w->s, s) && same_text(S->d->text + w->text, t, (short)len)) return w->width;
    if (w[1].len == len && same_style(&w[1].s, s) && same_text(S->d->text + w[1].text, t, (short)len)) return w[1].width;
    if ((i = S->m->text_width(S->m->ctx, s, t, len)) < -32768 || i > 32767) return i;
    w[1] = w[0];            /* the pair's older word makes way */
    w->width = (short)i;
    w->text = text;
    w->len = (short)len;
    w->s = *s;
    return w->width;
}

short layout_shift(short size, unsigned char face)
{
    if (face & FACE_SUP) return (short)(size * 2 / 5);
    if (face & FACE_SUB) return (short)-(size / 4 + 1);
    return 0;
}

static Run *add_run(State *S, const Ctx *c)
{
    Run *r;
    if (grow((void **)&S->L->runs, &S->L->cap_runs, S->L->nruns + 1, sizeof(Run), STEP_RUNS)) { S->oom = 1; return NULL; }
    r = &S->L->runs[S->L->nruns++];
    memset(r, 0, sizeof *r);
    r->color = c->color;
    r->back = c->back;
    return r;
}

static long add_gen(State *S, const char *s, long len)
{
    long at = S->L->gen_len;
    if (grow((void **)&S->L->gen, &S->L->cap_gen, at + len, 1, STEP_GEN)) { S->oom = 1; return 0; }
    memcpy(S->L->gen + at, s, len);
    S->L->gen_len += len;
    return at;
}

static void add_box(State *S, long y, short x, short w, short h, short thick, unsigned char color)
{
    Box *b;
    if (grow((void **)&S->L->boxes, &S->L->cap_boxes, S->L->nboxes + 1, sizeof(Box), STEP_BOXES)) { S->oom = 1; return; }
    b = &S->L->boxes[S->L->nboxes++];
    b->y = y; b->x = x; b->w = w; b->h = h; b->thick = (signed char)thick; b->color = color;
}

static void reach(State *S)
{
    if (S->x > S->extent) S->extent = S->x;
}

/* ------------------------------------------------------------ lines */

/* Measuring for the widest, every paragraph is a line, and each word would have its run
   measured again, whole, from the paragraph's start. Instead the words' widths are added up
   while the run grows, and it's measured whole once, when it's done: before anything else is
   placed or the line ends. So the widest line is what it would have been, word by word: a
   run's width only grows as words are added, and a sum stays far from the right edge, WIDE,
   where a line would wrap (see add_word). */
static void settle(State *S)
{
    Run *p;
    MStyle s;
    if (!S->lazy) return;
    S->lazy = 0;
    p = &S->L->runs[S->L->nruns - 1];
    s.font = p->font; s.size = p->size; s.face = p->face;
    p->width = (short)S->m->text_width(S->m->ctx, &s, S->d->text + p->text, p->len);
    S->x = p->x + p->width;
    reach(S);
}

static void apply_gap(State *S)
{
    if (S->pending_gap && S->y > S->top) S->y += S->pending_gap;
    S->pending_gap = 0;
}

/* Where the next line will go: past any gap waiting before it */
__attribute__((optimize("O2"))) static long next_y(const State *S)
{
    return S->pending_gap && S->y > S->top ? S->y + S->pending_gap : S->y;
}

/* The margins of the line at the pen, narrowed by the floats beside it */
__attribute__((optimize("O2"))) static short line_left(const State *S)
{
    long y;
    short l = S->left;
    int i;
    if (!S->nfl) return l;
    y = next_y(S);
    for (i = 0; i < S->nfl; i++) if (!S->fl[i].right && S->fl[i].bottom > y && S->fl[i].edge > l) l = S->fl[i].edge;
    return l;
}

__attribute__((optimize("O2"))) static short line_right(const State *S)
{
    long y;
    short r = S->right;
    int i;
    if (!S->nfl) return r;
    y = next_y(S);
    for (i = 0; i < S->nfl; i++) if (S->fl[i].right && S->fl[i].bottom > y && S->fl[i].edge < r) r = S->fl[i].edge;
    return r;
}

/* Move the pen below floats: on the left, the right, or both (side 'l', 'r', 'a') */
__attribute__((optimize("O2"))) static void clear_floats(State *S, char side)
{
    int i;
    for (i = 0; i < S->nfl; i++)
        if ((side == 'a' || (side == 'r') == S->fl[i].right) && S->fl[i].bottom > next_y(S)) { apply_gap(S); S->y = S->fl[i].bottom; }
}

/* An image's HSPACE or VSPACE, in pixels: 0 if it's missing or out of range */
static short space_attr(const State *S, long node, const char *name)
{
    const char *v = html_attr(S->d, NODE(S->d, node), name);
    short n = v ? (short)atol(v) : 0;
    return n < 0 || n > 64 ? 0 : ZS(S, n);
}

static void place_float(State *S, long node, const Ctx *c);

__attribute__((optimize("O2"))) static void finish_line(State *S, int force, const Ctx *c)
{
    short left = line_left(S), right = line_right(S);
    Layout *L = S->L;
    long count, i;
    short asc = 0, desc = 0, lead = 0, used, shift = 0;
    MLine *ln;
    settle(S);
    count = L->nruns - S->line_first;
    if (count == 0 && !force) return;
    if (count == 0) {
        MStyle s = style_of(S, c);
        line_metrics(S, &s, &asc, &desc, &lead);
    }
    for (i = S->line_first; i < L->nruns; i++) {
        Run *r = &L->runs[i];
        short a, d, l, up_by;
        MStyle s;
        if (r->kind == RUN_RULE) { short m = ZS(S, 4), up = (r->size + 1) / 2, dn = r->size / 2; if (asc < m) asc = m; if (desc < m) desc = m; if (asc < up) asc = up; if (desc < dn) desc = dn; continue; }
        if (r->kind == RUN_IMAGE || r->kind == RUN_CONTROL || r->kind == RUN_FRAME) {
            /* An image keeps its VSPACE clear above and below it. A control keeps a pixel of
               white below it, so the next line doesn't touch it. */
            short above = r->kind != RUN_CONTROL ? space_attr(S, r->text, "vspace") : 0, below = r->kind != RUN_CONTROL ? above : 1;
            if (r->font + above > asc) asc = r->font + above;
            if (r->size - r->font + below > desc) desc = r->size - r->font + below;
            continue;
        }
        s.font = r->font; s.size = r->size; s.face = r->kind == RUN_MARK ? 0 : r->face;
        line_metrics(S, &s, &a, &d, &l);
        up_by = layout_shift(r->size, r->face);     /* SUP and SUB take more of the line above or below */
        if (up_by > 0) a += up_by; else d -= up_by;
        if (a > asc) asc = a;
        if (d > desc) desc = d;
        if (l > lead) lead = l;
    }
    apply_gap(S);
    if (S->measure) {
        /* measuring: only how wide it was matters (and how tall, for tallest); the line and
           its runs are thrown away now rather than when the measuring ends */
        short h = asc + desc + lead;
        if (h > L->tallest) L->tallest = h;
        S->y += h;
        L->nruns = S->line_first;
    } else {
        used = S->x - left;
        if (S->align == ALIGN_CENTER) shift = (right - left - used) / 2;
        else if (S->align == ALIGN_RIGHT) shift = right - left - used;
        if (shift > 0) for (i = S->line_first; i < L->nruns; i++) if (L->runs[i].kind != RUN_RULE) L->runs[i].x += shift;
        if (grow((void **)&L->lines, &L->cap_lines, L->nlines + 1, sizeof(MLine), STEP_LINES)) { S->oom = 1; return; }
        ln = &L->lines[L->nlines++];
        ln->y = S->y;
        ln->ascent = asc;
        ln->height = asc + desc + lead;
        ln->first = S->line_first;
        ln->count = count;
        if (ln->height > L->tallest) L->tallest = ln->height;
        S->y += ln->height;
    }
    S->line_first = L->nruns;
    S->space = 0;
    S->brk = 0;
    /* floats met during the line take their place now, below it */
    for (i = 0; i < S->nwait; i++) place_float(S, S->wait[i].node, &S->wait[i].c);
    S->nwait = 0;
    S->x = line_left(S);
    S->lead = 0;
}

static void block_break(State *S, long gap, const Ctx *c)
{
    finish_line(S, 0, c);
    if (gap > S->pending_gap) S->pending_gap = gap;
    S->space = 0;
}

static short gap_for(State *S, const Ctx *c)
{
    short a, d, l;
    MStyle s = style_of(S, c);
    line_metrics(S, &s, &a, &d, &l);
    return (a + d + l) * 2 / 3;
}

/* A list marker hangs to the left of its item's first line */
static void place_marker(State *S, const Ctx *c)
{
    MStyle s = style_of(S, c);
    Run *r;
    long w;
    if (!S->marker_len) return;
    if (S->marker_shape) {
        /* about a third of the text's size, an odd number of pixels (a pixel in the middle), 3 at least, in a column where
           a bullet character stood; all three shapes the same width */
        short bw = (short)S->m->text_width(S->m->ctx, &s, "\245", 1), dm = (short)(2 * (((s.size * 36 - 100) / 2 + 50) / 100) + 1);
        if (dm < 3) dm = 3;
        if (!(r = add_run(S, c))) return;
        r->kind = RUN_MARK;
        r->x = line_left(S) - bw - ZS(S, 6) + (bw - dm) / 2;
        r->width = dm;
        r->font = s.font; r->size = s.size;
        r->face = (unsigned char)(S->marker_shape - 1);
        S->marker_len = S->marker_shape = 0;
        return;
    }
    w = S->m->text_width(S->m->ctx, &s, S->marker, S->marker_len);
    if (!(r = add_run(S, c))) return;
    r->kind = RUN_GEN;
    r->text = add_gen(S, S->marker, S->marker_len);
    r->len = S->marker_len;
    r->x = line_left(S) - (short)w - ZS(S, 6);
    r->width = (short)w;
    r->font = s.font; r->size = s.size; r->face = s.face & ~FACE_UNDERLINE;
    S->marker_len = 0;
}

/* Room for something w wide at the pen: wraps first if it doesn't fit and the line
   may break here. Returns the space to leave before it, in st (c's style, or NULL). */
__attribute__((optimize("O2"))) static long make_room(State *S, const Ctx *c, const MStyle *st, long w)
{
    long sp = 0;
    int i;
    if (S->L->nruns == S->line_first) {
        /* a line not yet begun starts at the margin, which a list, a quote, or a float may
           have moved; if what comes first won't fit beside the floats, it goes below them */
        for (i = 0; i < MAX_FLOATS && S->nfl && !c->pre && w > line_right(S) - line_left(S); i++) {
            long below = -1, y = next_y(S);
            int k;
            for (k = 0; k < S->nfl; k++) if (S->fl[k].bottom > y && (below < 0 || S->fl[k].bottom < below)) below = S->fl[k].bottom;
            if (below < 0) break;
            apply_gap(S);
            S->y = below;
        }
        S->x = line_left(S) + S->lead;
        S->lead = 0;
    }
    if (S->space && S->x > line_left(S)) {
        MStyle s;
        if (!st) { s = style_of(S, c); st = &s; }
        sp = space_width(S, st);
    }
    if (!c->pre && (S->space || S->brk) && S->x + sp + w > line_right(S) && S->x > line_left(S)) {
        finish_line(S, 0, c);
        sp = 0;
    }
    if (S->L->nruns == S->line_first) place_marker(S, c);
    return sp;
}

/* Add one word (no spaces, unless pre) of text in style st (c's) at the pen, wrapping first
   if it doesn't fit */
__attribute__((optimize("O2"))) static void add_word(State *S, const Ctx *c, const MStyle *st, long text, long len)
{
    const MStyle s = *st;
    long w = word_width(S, &s, text, len), sp;
    Run *r;
    /* a run whose width is a sum is measured before a word could take the line near WIDE */
    if (S->lazy && S->x + space_width(S, &s) + w >= WIDE / 2) settle(S);
    sp = make_room(S, c, &s, w);
    /* extend the previous run when it's the same style and the text continues after one space */
    if (S->L->nruns > S->line_first && !S->fresh) {
        Run *p = &S->L->runs[S->L->nruns - 1];
        if (p->kind == RUN_TEXT && p->font == s.font && p->size == s.size && p->face == s.face && p->link == c->link &&
            p->color == c->color &&
            ((sp && p->text + p->len + 1 == text && S->d->text[p->text + p->len] == ' ') || (!sp && p->text + p->len == text)) &&
            p->len + len + 1 < 30000) {
            p->len = (short)(text + len - p->text);
            S->space = S->brk = 0;
            if (adds_up(S, &s)) {
                /* as wide as it was, the space, and the word: what measuring it whole would say */
                p->width = (short)(p->width + sp + w);
                S->x = p->x + p->width;
                reach(S);
                return;
            }
            if (S->measure == MEASURE_MAX && S->x + sp + w < WIDE / 2) {
                /* added up for now (see settle) */
                S->x += (short)(sp + w);
                p->width = S->x - p->x;
                S->lazy = 1;
                return;
            }
            /* measured whole, as it will be drawn: a scaled font's widths add up differently word by word */
            S->lazy = 0;
            p->width = (short)S->m->text_width(S->m->ctx, &s, S->d->text + p->text, p->len);
            S->x = p->x + p->width;
            reach(S);
            return;
        }
    }
    settle(S);
    S->fresh = 0;
    if (!(r = add_run(S, c))) return;
    r->kind = RUN_TEXT;
    r->text = text;
    r->len = (short)len;
    r->x = S->x + (short)sp;
    r->width = (short)w;
    r->font = s.font; r->size = s.size; r->face = s.face;
    r->link = c->link;
    S->x += (short)(sp + w);
    S->space = 0;
    S->brk = 0;
    reach(S);
}

static int is_space(char ch) { return ch == ' ' || ch == '\n' || ch == '\r' || ch == '\t'; }

__attribute__((optimize("O2"))) static void flow_text(State *S, const Ctx *c, long off, long len)
{
    const char *t = S->d->text;
    long i = off, end = off + len;
    MStyle s = style_of(S, c);      /* the same for every word */
    if (c->pre) {
        while (i < end) {
            long j = i;
            while (j < end && t[j] != '\n' && t[j] != '\r') j++;
            /* a tab moves the pen to the next stop, every 8 spaces of the run's font from where the
               line starts; no tab glyph is drawn (HTML 3.2) */
            long a = i;
            while (a < j) {
                long b = a;
                while (b < j && t[b] != '\t') b++;
                if (b > a) add_word(S, c, &s, a, b - a);
                if (b < j) {
                    settle(S);
                    long tab = 8 * space_width(S, &s);
                    if (tab < 1) tab = 1;
                    long origin = line_left(S);
                    long begun = S->L->nruns > S->line_first;
                    long at = begun ? S->x : origin + S->lead;
                    long next = origin + ((at - origin) / tab + 1) * tab;
                    if (begun) S->x = (short)next;
                    else S->lead = (short)(next - origin);      /* the line has no run yet: make_room places it */
                    S->space = 0;
                    reach(S);
                }
                a = b + 1;
            }
            if (j < end) {
                if (t[j] == '\r' && j + 1 < end && t[j + 1] == '\n') j++;
                finish_line(S, 1, c);
            }
            i = j + 1;
        }
        return;
    }
    while (i < end) {
        long j;
        if (is_space(t[i])) { S->space = 1; i++; continue; }
        j = i;
        while (j < end && !is_space(t[j])) j++;
        add_word(S, c, &s, i, j - i);
        i = j;
    }
}

/* ------------------------------------------------------------ elements */

/* The first name in a FACE list that the System has, else the proportional font */
static int font_from_face(const Metrics *m, const char *face)
{
    char word[40];
    const char *p = face;
    while (*p) {
        int n = 0, f;
        while (*p == ' ' || *p == ',') p++;
        while (*p && *p != ',' && n < 39) word[n++] = *p++;
        while (n > 0 && word[n - 1] == ' ') n--;
        word[n] = 0;
        if (n && m->font_by_name && (f = m->font_by_name(m->ctx, word)) >= 0) return f;
        while (*p && *p != ',') p++;
    }
    return FONT_PROP;
}

static char align_attr(const char *v, char dflt)
{
    if (!v) return dflt;
    if ((v[0] | 32) == 'c' || (v[0] | 32) == 'm') return ALIGN_CENTER;
    if ((v[0] | 32) == 'r') return ALIGN_RIGHT;
    if ((v[0] | 32) == 'l') return ALIGN_LEFT;
    return dflt;
}

static int eq_ci(const char *a, const char *b)
{
    while (*a && *b && (*a | 32) == (*b | 32)) { a++; b++; }
    return !*a && !*b;
}

static void walk(State *S, long node, Ctx c);

/* An OL's TYPE (1, a, A, i, I; case counts), or what it was; a UL's (disc, circle, square) */
static char ol_style(const char *v, char was)
{
    return v && v[0] && strchr("1aAiI", v[0]) ? v[0] : was;
}

static char ul_style(const char *v, char was)
{
    char ch = v ? (char)(v[0] | 32) : 0;
    return ch == 'd' || ch == 'c' || ch == 's' ? ch : was;
}

/* The marker for item number num in an OL: 1., a., A., i., or I. Numbers a letter or a
   Roman numeral can't show (under 1, or Roman over 3999) are digits. Returns its length. */
static short number_text(char *out, long num, char type)
{
    char t[16];
    short n = 0, k;
    if (num >= 1 && (type == 'a' || type == 'A')) {
        long q = num;
        while (q > 0 && n < 6) { q--; t[n++] = (char)((type == 'a' ? 'a' : 'A') + q % 26); q /= 26; }
        for (k = 0; k < n / 2; k++) { char c = t[k]; t[k] = t[n - 1 - k]; t[n - 1 - k] = c; }
    } else if (num >= 1 && num <= 3999 && (type == 'i' || type == 'I')) {
        static const short V[13] = { 1000, 900, 500, 400, 100, 90, 50, 40, 10, 9, 5, 4, 1 };
        static const char R[] = "m\0cm\0d\0cd\0c\0xc\0l\0xl\0x\0ix\0v\0iv\0i";   /* what V's values are in, packed (no pointers, no globals) */
        const char *p = R;
        int i;
        long q = num;
        for (i = 0; i < 13; i++, p += strlen(p) + 1)
            while (q >= V[i]) {
                const char *u = p;
                for (; *u; u++) t[n++] = type == 'I' ? (char)(*u - 32) : *u;
                q -= V[i];
            }
    } else {
        char rev[12];
        long q = num < 0 ? -num : num;
        short len = 0;
        if (q == 0) rev[len++] = '0';
        while (q > 0 && len < 11) { rev[len++] = (char)('0' + q % 10); q /= 10; }
        n = 0;
        if (num < 0) out[n++] = '-';
        while (len > 0) out[n++] = rev[--len];
        out[n++] = '.';
        return n;
    }
    for (k = 0; k < n; k++) out[k] = t[k];
    out[n++] = '.';
    return n;
}

static int is_compact(const Doc *d, const Node *n) { return html_attr(d, n, "compact") != NULL; }

static void children(State *S, long node, const Ctx *c)
{
    long k, before = -1;
    for (k = NODE_AT(S->d, node)->first; k >= 0 && !S->oom; before = k, k = NODE_AT(S->d, k)->next) {
        S->before = before;
        walk(S, k, *c);
    }
}

/* Lay out a node's children in a box of their own (a table cell, a caption) starting
   at y; returns where they end */
static long flow_in(State *S, long node, const Ctx *c, short left, short right, char align, long y)
{
    State C;
    settle(S);
    C = *S;
    C.left = C.x = left;
    C.right = right;
    C.align = align;
    C.y = C.top = y;
    C.pending_gap = 0;
    C.line_first = S->L->nruns;
    C.space = C.brk = 0;
    C.lead = 0;
    C.marker_len = 0;
    C.extent = 0;
    C.nfl = C.nwait = 0;
    children(&C, node, c);
    finish_line(&C, 0, c);
    if (C.oom) S->oom = 1;
    if (C.extent > S->extent) S->extent = C.extent;
    clear_floats(&C, 'a');  /* the box holds its floats */
    return C.y;
}

/* A node's content width: its widest unbreakable piece, or its unwrapped width */
static short measure(State *S, long node, const Ctx *c, int mode)
{
    Layout *L = S->L;
    long runs = L->nruns, lines = L->nlines, gen = L->gen_len, boxes = L->nboxes;
    State M = *S;
    M.measure = mode;
    M.extent = 0;
    flow_in(&M, node, c, 0, mode == MEASURE_MIN ? 0 : WIDE, ALIGN_LEFT, 0);
    if (M.oom) S->oom = 1;
    L->nruns = runs; L->nlines = lines; L->gen_len = gen; L->nboxes = boxes;
    return M.extent;
}

/* ------------------------------------------------------------ images */

/* An image's size on the page, border included, and its border */
static void image_box(State *S, long node, const Ctx *c, short *total_w, short *total_h, short *border)
{
    const Doc *d = S->d;
    const Node *n = NODE(d, node);
    const char *alt = html_attr(d, n, "alt"), *v;
    short w = -1, h = -1, nw = 0, nh = 0, a, de, l;
    int frame = n->tag == TAG_IFRAME;
    int known = !frame && S->m->image_size && S->m->image_size(S->m->ctx, node, &nw, &nh);
    MStyle s = style_of(S, c);

    if ((v = html_attr(d, n, "width"))) {
        w = (short)atol(v);
        if (strchr(v, '%')) w = S->measure ? 1 : (short)((long)w * (S->right - S->left) / 100);
        else w = ZS(S, w);
    }
    if ((v = html_attr(d, n, "height")) && !strchr(v, '%')) h = ZS(S, (short)atol(v));
    nw = ZS(S, nw);             /* the image is kept at its normal size, and drawn stretched */
    nh = ZS(S, nh);
    if (known) {
        if (w < 0 && h < 0) { w = nw; h = nh; }
        else if (w < 0) w = nh ? (short)((long)nw * h / nh) : nw;
        else if (h < 0) h = nw ? (short)((long)nh * w / nw) : nh;
    }
    line_metrics(S, &s, &a, &de, &l);
    if (frame) {
        /* an IFRAME's size is its own, not its page's */
        if (w < 0) w = ZS(S, 300);
        if (h < 0) h = ZS(S, 150);
    }
    if (w < 0 || h < 0) {
        /* not here yet and no size given: a frame around the placeholder icon (11 x 9)
           and the ALT text, or a small square */
        if (alt && *alt) {
            if (w < 0) w = (short)S->m->text_width(S->m->ctx, &s, alt, strlen(alt)) + ZS(S, 8 + 14);
            if (h < 0) h = a + de + ZS(S, 4) < ZS(S, 13) ? ZS(S, 13) : a + de + ZS(S, 4);
        } else {
            if (w < 0) w = ZS(S, 16);
            if (h < 0) h = ZS(S, 16);
        }
    }
    if (w < 1) w = 1;
    if (h < 1) h = 1;
    v = html_attr(d, n, frame ? "frameborder" : "border");
    if (frame) *border = v && (!strcmp(v, "0") || (v[0] | 32) == 'n') ? 0 : 1;
    else *border = v ? (short)atol(v) : (c->link ? 1 : 0);
    if (*border < 0 || *border > 8) *border = 1;
    *border = ZS(S, *border);
    *total_w = w + 2 * *border;
    *total_h = h + 2 * *border;
}

static void image(State *S, long node, const Ctx *c)
{
    const Doc *d = S->d;
    const char *v = html_attr(d, NODE(d, node), "align");
    short border, hspace = space_attr(S, node, "hspace"), vspace = space_attr(S, node, "vspace"), asc, a, de, l, total_w, total_h, outer_h;
    MStyle s = style_of(S, c);
    long sp;
    Run *r;

    /* ALIGN=LEFT and RIGHT float to the margin, with text alongside: placed now if the
       line is empty, else once it ends. Measuring, they're just their width. */
    if (v && ((v[0] | 32) == 'l' || (v[0] | 32) == 'r') && !S->measure) {
        if (S->L->nruns == S->line_first) place_float(S, node, c);
        else if (S->nwait < MAX_FLOATS) { S->wait[S->nwait].node = node; S->wait[S->nwait].c = *c; S->nwait++; }
        return;
    }
    image_box(S, node, c, &total_w, &total_h, &border);

    /* Where it sits against the text. ALIGN places the image together with the VSPACE above
       and below it, as Netscape does. The bottom of all that goes on the baseline unless ALIGN
       says otherwise. The run keeps the image's own height above the baseline, and
       finish_line adds the VSPACE back when it sizes the line. */
    line_metrics(S, &s, &a, &de, &l);
    outer_h = total_h + 2 * vspace;
    asc = outer_h;
    if (v) {
        if ((v[0] | 32) == 'm' || (v[0] | 32) == 'a') asc = (outer_h + a) / 2;
        else if ((v[0] | 32) == 't' || (v[0] | 32) == 'l' || (v[0] | 32) == 'r') asc = a;
    }
    asc -= vspace;

    sp = make_room(S, c, &s, total_w + 2 * hspace);
    if (!(r = add_run(S, c))) return;
    r->kind = NODE(d, node)->tag == TAG_IFRAME ? RUN_FRAME : RUN_IMAGE;
    r->text = node;
    r->x = S->x + (short)sp + hspace;
    r->width = total_w;
    r->size = total_h;
    r->font = asc;
    r->face = (unsigned char)border;
    r->link = c->link;
    S->x += (short)sp + total_w + 2 * hspace;
    S->space = 0;
    S->brk = 1;
    reach(S);
}

/* Put a floating image at the margin, at the top of the next line, as a line of its own;
   the lines beside it keep to its side until they're past its bottom */
static void place_float(State *S, long node, const Ctx *c)
{
    const Doc *d = S->d;
    const char *v = html_attr(d, NODE(d, node), "align");
    int right = v && (v[0] | 32) == 'r', i, k;
    short border, total_w, total_h, x, hspace = space_attr(S, node, "hspace"), vspace = space_attr(S, node, "vspace");
    long y;
    Run *r;
    MLine *ln;
    image_box(S, node, c, &total_w, &total_h, &border);
    apply_gap(S);
    y = S->y;
    x = right ? line_right(S) - hspace - total_w : line_left(S) + hspace;
    if (!(r = add_run(S, c))) return;
    r->kind = NODE(d, node)->tag == TAG_IFRAME ? RUN_FRAME : RUN_IMAGE;
    r->text = node;
    r->x = x;
    r->width = total_w;
    r->size = total_h;
    r->font = total_h;  /* drawn from its line's top */
    r->face = (unsigned char)border;
    r->link = c->link;
    if (grow((void **)&S->L->lines, &S->L->cap_lines, S->L->nlines + 1, sizeof(MLine), STEP_LINES)) { S->oom = 1; return; }
    ln = &S->L->lines[S->L->nlines++];
    ln->y = y + vspace;
    ln->ascent = total_h;
    ln->height = total_h;
    ln->first = S->L->nruns - 1;
    ln->count = 1;
    if (total_h > S->L->tallest) S->L->tallest = total_h;
    S->line_first = S->L->nruns;
    /* drop floats already passed, to make room in the list */
    for (i = k = 0; i < S->nfl; i++) if (S->fl[i].bottom > y) S->fl[k++] = S->fl[i];
    S->nfl = k;
    if (S->nfl < MAX_FLOATS) {
        S->fl[S->nfl].bottom = y + total_h + 2 * vspace;
        S->fl[S->nfl].edge = right ? x - hspace : x + total_w + hspace;
        S->fl[S->nfl].right = (char)right;
        S->nfl++;
    }
    if (x + total_w + hspace > S->extent) S->extent = x + total_w + hspace;
    S->x = line_left(S);
}

/* ------------------------------------------------------------ form controls */

static void control(State *S, long node, const Ctx *c)
{
    const Doc *d = S->d;
    const Node *n = NODE(d, node);
    const char *type = html_attr(d, n, "type");
    short w, h, asc;
    long sp;
    Run *r;
    if (n->tag == TAG_INPUT && type && eq_ci(type, "hidden")) return;
    if (!S->m->control_size || !S->m->control_size(S->m->ctx, node, &w, &h, &asc)) {
        if (S->m->control_size) return;
        w = 80; h = 16; asc = 12;  /* no platform to ask (tests) */
    }
    sp = make_room(S, c, NULL, w);
    if (!(r = add_run(S, c))) return;
    r->kind = RUN_CONTROL;
    r->text = node;
    r->x = S->x + (short)sp;
    r->width = w;
    r->size = h;
    r->font = asc;
    S->x += (short)sp + w;
    S->space = 0;
    S->brk = 1;
    reach(S);
}

/* ------------------------------------------------------------ tables */

typedef struct {
    long node, tr;
    short row, col, cspan, rspan, min, max;
    long h;
    short minh;                  /* HEIGHT in pixels (HTML 3.2 has it on a cell): its row is at least this tall */
    long lines, boxes, anchors;  /* where its content starts in the Layout's arrays */
    char dark, fill;             /* text white; and a fill: 0 none, 1 black, -1 white */
    unsigned char color;         /* its BGCOLOR, an index into the page's colors (0: none) */
} Cell;

typedef struct {
    Cell *cells; long ncells, cap;
    short ncols, nrows;
    long caption;
    short busy[MAX_COLS];        /* rows still covered by a ROWSPAN from above */
    short cmin[MAX_COLS], cmax[MAX_COLS], cw[MAX_COLS], pct[MAX_COLS], cx[MAX_COLS + 1];
    char fixed[MAX_COLS];
} Grid;

/* The most cells collect can find in a table: its TD and TH, in rows where collect looks */
static long count_cells(const Doc *d, long parent)
{
    long k, j, n = 0;
    const Node *kn, *jn;
    for (k = NODE_AT(d, parent)->first; k >= 0; k = kn->next) {
        kn = NODE_AT(d, k);
        if (kn->tag != TAG_TR) {
            if (kn->tag != TAG_TEXT && kn->tag != TAG_TABLE && kn->tag != TAG_CAPTION && kn->first >= 0) n += count_cells(d, k);
            continue;
        }
        for (j = kn->first; j >= 0; j = jn->next) {
            jn = NODE_AT(d, j);
            if (jn->tag == TAG_TD || jn->tag == TAG_TH) n++;
        }
    }
    return n;
}

static void collect(State *S, Grid *g, long parent)
{
    const Doc *d = S->d;
    const Node *kn, *cn;
    long k, j;
    for (k = NODE_AT(d, parent)->first; k >= 0 && !S->oom; k = kn->next) {
        short t, col = 0;
        long i;
        kn = NODE_AT(d, k);
        t = kn->tag;
        if (t == TAG_CAPTION) { if (g->caption < 0) g->caption = k; continue; }
        if (t != TAG_TR) {
            /* rows inside something else, a FORM say */
            if (t != TAG_TEXT && t != TAG_TABLE && kn->first >= 0) collect(S, g, k);
            continue;
        }
        for (j = kn->first; j >= 0; j = cn->next) {
            const char *v;
            short cs, rs;
            Cell *cl;
            cn = NODE_AT(d, j);
            if (cn->tag != TAG_TD && cn->tag != TAG_TH) continue;
            while (col < MAX_COLS && g->busy[col] > 0) col++;
            if (col >= MAX_COLS) break;
            cs = (v = html_attr(d, cn, "colspan")) ? (short)atoi(v) : 1;
            rs = (v = html_attr(d, cn, "rowspan")) ? (short)atoi(v) : 1;
            if (cs < 1) cs = 1;
            if (rs < 1) rs = 1;
            if (rs > 256) rs = 256;
            if (col + cs > MAX_COLS) cs = MAX_COLS - col;
            if (grow((void **)&g->cells, &g->cap, g->ncells + 1, sizeof(Cell), STEP_CELLS)) { S->oom = 1; return; }
            cl = &g->cells[g->ncells++];
            memset(cl, 0, sizeof *cl);
            cl->node = j;
            cl->tr = k;
            cl->row = g->nrows;
            cl->col = col;
            cl->cspan = cs;
            cl->rspan = rs;
            for (i = col; i < col + cs; i++) g->busy[i] = rs;
            col += cs;
            if (col > g->ncols) g->ncols = col;
        }
        for (i = 0; i < MAX_COLS; i++) if (g->busy[i] > 0) g->busy[i]--;
        g->nrows++;
    }
}

/* A color as 0xRRGGBB, or -1 for none. Besides "#rrggbb" and HTML's sixteen names, it reads
   a broken value the way Netscape and Internet Explorer did (HTML5 calls this a legacy color
   value), since period pages were only ever checked in those two: "#rgb" is short for
   "#rrggbb", anything that isn't a hex digit counts as 0, and the digits split into thirds for
   red, green and blue. So "00 00 00" is black, and so is "#000000 ". */
static int hex_digit(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static long layout_color(const char *v)
{
    static const struct { const char *name; long rgb; } NAMES[] = {
        { "black", 0x000000 }, { "silver", 0xC0C0C0 }, { "gray", 0x808080 }, { "white", 0xFFFFFF },
        { "maroon", 0x800000 }, { "red", 0xFF0000 }, { "purple", 0x800080 }, { "fuchsia", 0xFF00FF },
        { "green", 0x008000 }, { "lime", 0x00FF00 }, { "olive", 0x808000 }, { "yellow", 0xFFFF00 },
        { "navy", 0x000080 }, { "blue", 0x0000FF }, { "teal", 0x008080 }, { "aqua", 0x00FFFF },
    };
    char t[24], hex[3][8];
    int i, k, n, part, skip;
    long rgb = 0;
    if (!v) return -1;
    while (*v == ' ' || *v == '\t' || *v == '\n' || *v == '\r') v++;
    for (n = (int)strlen(v); n > 0 && (v[n - 1] == ' ' || v[n - 1] == '\t' || v[n - 1] == '\n' || v[n - 1] == '\r'); n--) {}
    if (!n) return -1;
    if (n < (int)sizeof t) {
        memcpy(t, v, n);
        t[n] = 0;
        if (eq_ci(t, "transparent")) return -1;
        for (i = 0; i < (int)(sizeof NAMES / sizeof NAMES[0]); i++) if (eq_ci(t, NAMES[i].name)) return NAMES[i].rgb;
    }
    if (n == 4 && v[0] == '#' && hex_digit(v[1]) >= 0 && hex_digit(v[2]) >= 0 && hex_digit(v[3]) >= 0) {
        for (i = 1; i < 4; i++) rgb = rgb << 8 | hex_digit(v[i]) * 17;
        return rgb;
    }
    if (*v == '#') v++, n--;
    if (n > 128) n = 128;
    /* each third is n / 3 digits, rounded up, of which only the last 8 count */
    part = (n + 2) / 3;
    if (!part) part = 1;
    skip = part > 8 ? part - 8 : 0;
    for (k = 0; k < 3; k++)
        for (i = skip; i < part; i++) {
            int at = k * part + i;
            char c = at < n ? v[at] : '0';
            hex[k][i - skip] = hex_digit(c) >= 0 ? c : '0';
        }
    part -= skip;
    /* leading zeros common to all three go, then each keeps its first two digits */
    for (skip = 0; part - skip > 2 && hex[0][skip] == '0' && hex[1][skip] == '0' && hex[2][skip] == '0'; skip++) {}
    for (k = 0; k < 3; k++)
        rgb = rgb << 8 | (part - skip > 1 ? hex_digit(hex[k][skip]) * 16 + hex_digit(hex[k][skip + 1]) : hex_digit(hex[k][skip]));
    return rgb;
}

/* Whether a BGCOLOR is under half bright: 1 dark, 0 light, -1 none or unknown */
static int dark_color(const char *v)
{
    long rgb = layout_color(v);
    if (rgb < 0) return -1;
    /* brightness as the eye sees it: green counts most, blue least */
    return ((rgb >> 16 & 255) * 299 + (rgb >> 8 & 255) * 587 + (rgb & 255) * 114) / 1000 < 128;
}

/* A color's index in the page's colors (layout.h, PageColors), added if it's new: 0 for none,
   for one Mill doesn't know, and past the 255th */
static unsigned char color_index(State *S, const char *v)
{
    PageColors *pc = &S->L->col;
    long rgb = layout_color(v), i;
    if (rgb < 0) return 0;
    for (i = 1; i < pc->n; i++) if (pc->rgb[i] == rgb) return (unsigned char)i;
    if (pc->n >= 256 || grow((void **)&pc->rgb, &pc->cap, pc->n ? pc->n + 1 : 2, sizeof(long), STEP_COLORS)) return 0;
    if (!pc->n) pc->n = 1;
    pc->rgb[pc->n] = rgb;
    return (unsigned char)pc->n++;
}

static Ctx cell_ctx(const Node *cn, Ctx c)
{
    if (cn->tag == TAG_TH) c.face |= FACE_BOLD;
    return c;
}

/* A cell's attribute, or its row's */
static const char *cell_attr(const Doc *d, const Cell *cl, const char *name)
{
    const char *v = html_attr(d, NODE(d, cl->node), name);
    return v ? v : html_attr(d, NODE(d, cl->tr), name);
}

static void table_attrs(const State *S, const Doc *d, const Node *n, short *border, short *pad, short *spacing)
{
    const char *v;
    *border = (v = html_attr(d, n, "border")) ? (*v ? (short)atoi(v) : 1) : 0;
    *pad = (v = html_attr(d, n, "cellpadding")) ? (short)atoi(v) : 1;
    *spacing = (v = html_attr(d, n, "cellspacing")) ? (short)atoi(v) : 2;
    if (*border < 0 || *border > 16) *border = 1;
    if (*pad < 0 || *pad > 64) *pad = 1;
    if (*spacing < 0 || *spacing > 64) *spacing = 2;
    *border = ZS(S, *border);
    *pad = ZS(S, *pad);
    *spacing = ZS(S, *spacing);
}

/* Spread a spanning cell's need over its columns */
static void spread(short *cols, short n, short need)
{
    short have = 0, i, extra;
    for (i = 0; i < n; i++) have += cols[i];
    if (have >= need) return;
    extra = need - have;
    for (i = 0; i < n; i++) cols[i] += extra / n + (i == n - 1 ? extra % n : 0);
}

static Measured *memo(Shared *sh, long node);

/* Collect the cells and measure each column's narrowest and widest. A table measured
   before, for an enclosing one, has its cells' sizes kept: else, with keep, they're kept
   in a new array there. */
static int build_grid(State *S, long node, const Ctx *c, Grid *g, short pad, short spacing, short **keep)
{
    const Doc *d = S->d;
    const Measured *mm = memo(S->sh, node);
    const short *known;
    long i;
    short k;
    memset(g, 0, sizeof *g);
    g->caption = -1;
    if ((g->cap = count_cells(d, node)) > 0 && !(g->cells = malloc(g->cap * sizeof(Cell)))) g->cap = 0;
    collect(S, g, node);
    known = mm && mm->cells && mm->ncells == g->ncells ? mm->cells : NULL;
    if (keep && !known && g->ncells) *keep = malloc(g->ncells * 2 * sizeof(short));
    for (i = 0; i < g->ncells && !S->oom; i++) {
        Cell *cl = &g->cells[i];
        const Node *cn = NODE(d, cl->node);
        Ctx cc = cell_ctx(cn, *c);
        const char *v;
        if (cl->row + cl->rspan > g->nrows) cl->rspan = g->nrows - cl->row;
        if (known) {
            cl->max = known[2 * i];
            cl->min = known[2 * i + 1];
        } else {
            cl->max = measure(S, cl->node, &cc, MEASURE_MAX) + 2 * pad;
            cl->min = html_attr(d, cn, "nowrap") ? cl->max : measure(S, cl->node, &cc, MEASURE_MIN) + 2 * pad;
            if (keep && *keep) { (*keep)[2 * i] = cl->max; (*keep)[2 * i + 1] = cl->min; }
        }
        if ((v = html_attr(d, cn, "width")) && cl->cspan == 1) {
            short w = (short)atoi(v);
            if (!strchr(v, '%')) w = ZS(S, w);
            if (strchr(v, '%')) {
                if (w > g->pct[cl->col]) g->pct[cl->col] = w;
            } else if (w > 0) {
                cl->max = w > cl->min ? w : cl->min;
                g->fixed[cl->col] = 1;
            }
        }
    }
    for (i = 0; i < g->ncells; i++) {
        Cell *cl = &g->cells[i];
        if (cl->cspan != 1) continue;
        if (cl->min > g->cmin[cl->col]) g->cmin[cl->col] = cl->min;
        if (cl->max > g->cmax[cl->col]) g->cmax[cl->col] = cl->max;
    }
    for (i = 0; i < g->ncells; i++) {
        Cell *cl = &g->cells[i];
        if (cl->cspan == 1) continue;
        spread(g->cmin + cl->col, cl->cspan, cl->min - (cl->cspan - 1) * spacing);
        spread(g->cmax + cl->col, cl->cspan, cl->max - (cl->cspan - 1) * spacing);
    }
    for (k = 0; k < g->ncols; k++) if (g->cmax[k] < g->cmin[k]) g->cmax[k] = g->cmin[k];
    return S->oom ? -1 : 0;
}

static void sums(const Grid *g, long *smin, long *smax)
{
    short k;
    *smin = *smax = 0;
    for (k = 0; k < g->ncols; k++) { *smin += g->cmin[k]; *smax += g->cmax[k]; }
}

/* Column widths for a table "inner" wide, Netscape's way: every column gets its
   narrowest, then the room left goes in proportion to how much more each wants */
static void distribute(Grid *g, long inner)
{
    long smin, smax, used = 0, weight = 0;
    short k, last = g->ncols - 1;
    int any_free = 0;
    sums(g, &smin, &smax);
    for (k = 0; k < g->ncols; k++) if (!g->fixed[k]) any_free = 1;
    if (inner >= smax) {
        /* more room than wanted: the extra goes to the columns without a set width */
        long extra = inner - smax;
        for (k = 0; k < g->ncols; k++) if (!any_free || !g->fixed[k]) weight += g->cmax[k] + 1;
        for (k = 0; k < g->ncols; k++) {
            long share = (!any_free || !g->fixed[k]) && weight ? extra * (g->cmax[k] + 1) / weight : 0;
            g->cw[k] = g->cmax[k] + (short)share;
        }
    } else if (inner <= smin || smax == smin) {
        for (k = 0; k < g->ncols; k++) g->cw[k] = g->cmin[k];
    } else {
        /* short of room: columns with a set width keep it if the others can still have
           their narrowest, and those others share what's left */
        long fixed_w = 0, free_min = 0, free_max = 0, room, want;
        for (k = 0; k < g->ncols; k++) {
            if (g->fixed[k]) fixed_w += g->cmax[k];
            else { free_min += g->cmin[k]; free_max += g->cmax[k]; }
        }
        if (any_free && fixed_w && inner >= fixed_w + free_min) {
            room = inner - fixed_w - free_min;
            want = free_max - free_min;
            for (k = 0; k < g->ncols; k++)
                g->cw[k] = g->fixed[k] ? g->cmax[k]
                         : g->cmin[k] + (short)(want ? (long)(g->cmax[k] - g->cmin[k]) * room / want : 0);
        } else {
            room = inner - smin;
            want = smax - smin;
            for (k = 0; k < g->ncols; k++) g->cw[k] = g->cmin[k] + (short)((long)(g->cmax[k] - g->cmin[k]) * room / want);
        }
    }
    for (k = 0; k < g->ncols; k++) used += g->cw[k];
    if (inner > used && last >= 0 && inner > smin) g->cw[last] += (short)(inner - used);
}

static Measured *memo(Shared *sh, long node)
{
    long i;
    for (i = 0; i < sh->n; i++) if (sh->tables[i].node == node) return &sh->tables[i];
    return NULL;
}

static void table(State *S, long node, Ctx c)
{
    Layout *L = S->L;
    const Doc *d = S->d;
    const Node *n = NODE(d, node);
    Grid *g;
    short border, pad, spacing, avail = S->right - S->left, overhead, k, r, wpx = -1, target, tx;
    long smin, smax, i, ty, *rh, *ry;
    const char *v;
    int wpct = 0, caption_below = 0;

    table_attrs(S, d, n, &border, &pad, &spacing);
    if ((v = html_attr(d, n, "width"))) { wpct = strchr(v, '%') != NULL; wpx = (short)atoi(v); if (!wpct) wpx = ZS(S, wpx); }
    block_break(S, 0, &c);

    if (S->measure) {
        /* an enclosing table wants this one's narrowest and widest */
        Measured *mm = memo(S->sh, node);
        short w;
        if (!mm) {
            Measured m;
            if (!(g = malloc(sizeof *g))) { S->oom = 1; return; }
            m.cells = NULL;
            if (build_grid(S, node, &c, g, pad, spacing, &m.cells)) { free(m.cells); free(g->cells); free(g); return; }
            overhead = 2 * border + (g->ncols + 1) * spacing;
            sums(g, &smin, &smax);
            m.node = node;
            m.min = (short)(smin + overhead);
            m.max = (short)(smax + overhead);
            m.ncells = g->ncells;
            if (wpx > 0 && !wpct && wpx > m.min) m.max = wpx;
            free(g->cells);
            free(g);
            if (grow((void **)&S->sh->tables, &S->sh->cap, S->sh->n + 1, sizeof(Measured), S->sh->step)) { free(m.cells); S->oom = 1; return; }
            S->sh->tables[S->sh->n++] = m;
            mm = &S->sh->tables[S->sh->n - 1];
        }
        w = S->measure == MEASURE_MIN ? mm->min : mm->max;
        if (S->left + w > S->extent) S->extent = S->left + w;
        return;
    }

    if (!(g = malloc(sizeof *g))) { S->oom = 1; return; }
    if (build_grid(S, node, &c, g, pad, spacing, NULL) || !g->ncells) { free(g->cells); free(g); return; }
    overhead = 2 * border + (g->ncols + 1) * spacing;
    sums(g, &smin, &smax);

    /* the table's width: what it asks for, but never wider than the window unless its
       content can't be squeezed (fixed widths were set for bigger screens than these) */
    if (wpx > 0) target = wpct ? (short)((long)avail * (wpx > 100 ? 100 : wpx) / 100) : (wpx < avail ? wpx : avail);
    else target = smax + overhead < avail ? (short)(smax + overhead) : avail;
    if (target < smin + overhead) target = (short)(smin + overhead);
    for (k = 0; k < g->ncols; k++) {
        if (g->pct[k]) {
            short want = (short)((long)(target - overhead) * g->pct[k] / 100);
            if (want > g->cmax[k]) g->cmax[k] = want;
            g->fixed[k] = 1;
        }
    }
    distribute(g, target - overhead);

    tx = S->left;
    {
        char al = align_attr(html_attr(d, n, "align"), S->align);
        if (al == ALIGN_CENTER && target < avail) tx += (avail - target) / 2;
        if (al == ALIGN_RIGHT && target < avail) tx += avail - target;
    }
    g->cx[0] = tx + border + spacing;
    for (k = 0; k < g->ncols; k++) g->cx[k + 1] = g->cx[k] + g->cw[k] + spacing;

    apply_gap(S);
    /* CAPTION ALIGN=BOTTOM goes below the table */
    {
        const char *ca = g->caption >= 0 ? html_attr(d, NODE(d, g->caption), "align") : NULL;
        caption_below = ca && (ca[0] | 32) == 'b';
    }
    if (g->caption >= 0 && !caption_below) S->y = flow_in(S, g->caption, &c, tx, tx + target, ALIGN_CENTER, S->y);

    /* each cell once, at the top of a box of its own; moved into place below */
    /* a cell's BGCOLOR is its own, its row's, or its table's; without one, it shows what's under it */
    {
        const char *tv = html_attr(d, NODE(d, node), "bgcolor");
        int td = dark_color(tv);
        unsigned char tc = color_index(S, tv);
        for (i = 0; i < g->ncells; i++) {
            Cell *cl = &g->cells[i];
            const char *cv = cell_attr(d, cl, "bgcolor");
            int dk = dark_color(cv);
            cl->color = dk < 0 ? tc : color_index(S, cv);
            if (dk < 0) dk = td;
            cl->dark = dk < 0 ? c.dark : (char)dk;
            cl->fill = dk < 0 ? 0 : dk ? 1 : c.dark ? -1 : 0;
        }
    }
    for (i = 0; i < g->ncells && !S->oom; i++) {
        Cell *cl = &g->cells[i];
        const Node *cn = NODE(d, cl->node);
        Ctx cc = cell_ctx(cn, c);
        cc.dark = cl->dark;
        if (cl->color) cc.back = cl->color;
        char al = align_attr(cell_attr(d, cl, "align"), cn->tag == TAG_TH ? ALIGN_CENTER : ALIGN_LEFT);
        cl->lines = L->nlines;
        cl->boxes = L->nboxes;
        cl->anchors = L->nanchors;
        cl->h = flow_in(S, cl->node, &cc, g->cx[cl->col] + pad, g->cx[cl->col + cl->cspan] - spacing - pad, al, pad) + pad;
        {
            const char *hv = cell_attr(d, cl, "height");
            cl->minh = hv && !strchr(hv, '%') && atoi(hv) > 0 ? ZS(S, atoi(hv) > 2000 ? 2000 : atoi(hv)) : 0;
        }
    }

    rh = calloc(g->nrows + 1, sizeof(long));
    ry = calloc(g->nrows + 1, sizeof(long));
    if (!rh || !ry) { free(rh); free(ry); free(g->cells); free(g); S->oom = 1; return; }
    for (i = 0; i < g->ncells; i++) {
        Cell *cl = &g->cells[i];
        long ch = cl->h > cl->minh ? cl->h : cl->minh;
        if (cl->rspan == 1 && ch > rh[cl->row]) rh[cl->row] = ch;
    }
    for (i = 0; i < g->ncells; i++) {
        Cell *cl = &g->cells[i];
        long have = (cl->rspan - 1) * spacing, ch = cl->h > cl->minh ? cl->h : cl->minh;
        if (cl->rspan == 1) continue;
        for (r = cl->row; r < cl->row + cl->rspan; r++) have += rh[r];
        if (ch > have) rh[cl->row + cl->rspan - 1] += ch - have;
    }
    ty = S->y;
    ry[0] = ty + border + spacing;
    for (r = 0; r < g->nrows; r++) ry[r + 1] = ry[r] + rh[r] + spacing;

    for (i = 0; i < g->ncells; i++) {
        Cell *cl = &g->cells[i];
        const char *va = cell_attr(d, cl, "valign");
        long boxh = ry[cl->row + cl->rspan] - spacing - ry[cl->row], shift = ry[cl->row], j;
        long end_lines = i + 1 < g->ncells ? g->cells[i + 1].lines : L->nlines;
        long end_boxes = i + 1 < g->ncells ? g->cells[i + 1].boxes : L->nboxes;
        long end_anchors = i + 1 < g->ncells ? g->cells[i + 1].anchors : L->nanchors;
        if (!va || (va[0] | 32) == 'm' || (va[0] | 32) == 'c') shift += (boxh - cl->h) / 2;
        else if ((va[0] | 32) == 'b') shift += boxh - cl->h;
        for (j = cl->lines; j < end_lines; j++) L->lines[j].y += shift;
        for (j = cl->boxes; j < end_boxes; j++) L->boxes[j].y += shift;
        for (j = cl->anchors; j < end_anchors; j++) L->anchors[j].y += shift;
    }
    /* fills and borders after the shifting, so they stay where they're put */
    for (i = 0; i < g->ncells; i++) {
        Cell *cl = &g->cells[i];
        /* every cell with a BGCOLOR is filled with it in color; at 1 bit, only a dark one,
           or a light one inside a dark one */
        if (cl->fill || cl->color)
            add_box(S, ry[cl->row], g->cx[cl->col], g->cx[cl->col + cl->cspan] - spacing - g->cx[cl->col],
                    (short)(ry[cl->row + cl->rspan] - spacing - ry[cl->row]), cl->fill > 0 ? 0 : cl->fill < 0 ? -1 : -2, cl->color);
    }
    for (i = 0; border && i < g->ncells; i++) {
        Cell *cl = &g->cells[i];
        add_box(S, ry[cl->row], g->cx[cl->col], g->cx[cl->col + cl->cspan] - spacing - g->cx[cl->col],
                (short)(ry[cl->row + cl->rspan] - spacing - ry[cl->row]), 1, 0);
    }
    if (border) add_box(S, ty, tx, target, (short)(ry[g->nrows] - ty + border), border, 0);

    S->y = ry[g->nrows] + border;
    if (caption_below) S->y = flow_in(S, g->caption, &c, tx, tx + target, ALIGN_CENTER, S->y);
    S->x = S->left;
    S->line_first = L->nruns;
    S->space = S->brk = 0;
    if (tx + target > S->extent) S->extent = tx + target;
    free(rh);
    free(ry);
    free(g->cells);
    free(g);
}

/* ------------------------------------------------------------ the tree */

/* (without scalar replacement of c, which GCC would keep field by field and write back
   for every call: smaller, and as fast) */
__attribute__((optimize("no-tree-sra"))) static void walk(State *S, long node, Ctx c)
{
    const Doc *d = S->d;
    const Node *n = NODE_AT(d, node);
    const char *v;
    long before = S->before;    /* (before walking anything inside, which changes it) */
    short save_left = S->left, save_right = S->right;
    char save_align = S->align, save_lstyle = S->lstyle;
    int block = 0;

    if (S->sh->stopped || S->oom) return;  /* out of memory: the page ends here */
    if (n->tag != TAG_TEXT) settle(S);
    if (S->m->progress && d->nnodes > 0 && node * 100 / d->nnodes > S->sh->shown) {
        /* nodes are in page order, so how far through them is how far along */
        S->sh->shown = (int)(node * 100 / d->nnodes);
        if (S->m->progress(S->m->ctx, S->sh->shown)) { S->sh->stopped = 1; return; }
    }
    if (n->tag == TAG_TEXT) { if (!c.hidden) flow_text(S, &c, n->text, n->len); return; }

    switch (n->tag) {
    case TAG_TITLE: case TAG_SCRIPT: case TAG_STYLE: case TAG_META: case TAG_BASE: case TAG_LINK:
    case TAG_MAP: case TAG_HEAD: case TAG_FRAMESET: case TAG_FRAME: case TAG_NOFRAMES:
        return;
    case TAG_INPUT: case TAG_SELECT: case TAG_TEXTAREA: case TAG_BUTTON:
        control(S, node, &c);
        return;
    case TAG_B: case TAG_STRONG: c.face |= FACE_BOLD; break;
    case TAG_I: case TAG_EM: case TAG_CITE: case TAG_VAR: case TAG_DFN: c.face |= FACE_ITALIC; break;
    case TAG_U: c.face |= FACE_UNDERLINE; break;
    case TAG_TT: case TAG_CODE: case TAG_KBD: case TAG_SAMP: c.font = FONT_FIXED; break;
    case TAG_STRIKE: c.face |= FACE_STRIKE; break;
    case TAG_BIG: c.size_index++; break;
    case TAG_SMALL: c.size_index--; break;
    case TAG_SUB: c.size_index--; c.face = (unsigned char)((c.face & ~FACE_SUP) | FACE_SUB); break;
    case TAG_SUP: c.size_index--; c.face = (unsigned char)((c.face & ~FACE_SUB) | FACE_SUP); break;
    case TAG_BASEFONT:
        if ((v = html_attr(d, n, "size")) && atoi(v) > 0) S->basefont = atoi(v) > 7 ? 7 : (short)atoi(v);
        return;
    case TAG_FONT:
        if ((v = html_attr(d, n, "size"))) {
            int rel = (v[0] == '+' || v[0] == '-'), num = atoi(v[0] == '+' ? v + 1 : v), sz = rel ? S->basefont + num : num;
            c.size_index = sz < 1 ? 1 : sz > 7 ? 7 : sz;
        }
        if ((v = html_attr(d, n, "face"))) {
            /* the same few lists over and over, and each name asked for is a search of the fonts */
            Shared *sh = S->sh;
            int i;
            for (i = 0; i < sh->nfaces && strcmp(sh->faces[i].face, v); i++) {}
            if (i == sh->nfaces) {
                i = sh->nfaces < 4 ? sh->nfaces++ : 3;
                sh->faces[i].face = v;
                sh->faces[i].font = (short)font_from_face(S->m, v);
            }
            c.font = sh->faces[i].font;
        }
        if ((v = html_attr(d, n, "color"))) {
            unsigned char k = color_index(S, v);
            if (k) c.color = k;
        }
        break;
    case TAG_A:
        if (S->measure) break;  /* measuring: nothing to record */
        if ((v = html_attr(d, n, "name"))) {
            Layout *L = S->L;
            if (grow((void **)&L->anchors, &L->cap_anchors, L->nanchors + 1, sizeof(Anchor), STEP_ANCHORS) ||
                !(L->anchors[L->nanchors].name = copy_string(v))) {
                S->oom = 1;
                return;
            }
            L->anchors[L->nanchors].y = S->y + S->pending_gap;
            L->nanchors++;
        }
        if ((v = html_attr(d, n, "href"))) {
            Layout *L = S->L;
            if (grow((void **)&L->links, &L->cap_links, L->nlinks + 1, sizeof(char *), STEP_LINKS) ||
                !(L->links[L->nlinks] = copy_string(v))) {
                S->oom = 1;
                return;
            }
            c.link = (short)++L->nlinks;
            c.color = 0;    /* a link's color, unless a FONT inside it says */
        }
        break;
    case TAG_BR:
        finish_line(S, 1, &c);
        if ((v = html_attr(d, n, "clear")) && ((v[0] | 32) == 'l' || (v[0] | 32) == 'r' || (v[0] | 32) == 'a'))
            clear_floats(S, (char)(v[0] | 32));
        return;
    case TAG_HR:
        block_break(S, gap_for(S, &c) / 2, &c);
        {
            Run *r;
            if (S->L->nruns == S->line_first && (r = add_run(S, &c))) {
                /* HTML 3.2: SIZE is the thickness in pixels (1), WIDTH pixels or a percent of the line (all of
                   it), ALIGN left, center (when narrower than the line), or right, NOSHADE a solid bar.
                   size is the thickness, face 1 for NOSHADE. */
                short full = line_right(S) - line_left(S), w = full, thick = 1, off;
                const char *v;
                char al = ALIGN_CENTER;
                if ((v = html_attr(d, n, "size")) && atoi(v) > 0) thick = (short)(atoi(v) > 200 ? 200 : atoi(v));
                if ((v = html_attr(d, n, "width")) && atoi(v) > 0) {
                    w = strchr(v, '%') ? (short)((long)full * (atoi(v) > 100 ? 100 : atoi(v)) / 100) : ZS(S, atoi(v));
                    if (w > full) w = full;
                }
                al = align_attr(html_attr(d, n, "align"), ALIGN_CENTER);
                off = al == ALIGN_LEFT ? 0 : al == ALIGN_RIGHT ? full - w : (full - w) / 2;
                r->kind = RUN_RULE;
                r->x = line_left(S) + off;
                r->width = S->measure ? 0 : w;
                r->size = ZS(S, thick);
                r->face = html_attr(d, n, "noshade") ? 1 : 0;
                finish_line(S, 1, &c);
            }
        }
        block_break(S, gap_for(S, &c) / 2, &c);
        return;
    case TAG_IMG: case TAG_IFRAME:
        image(S, node, &c);
        return;
    case TAG_P: case TAG_DIV: case TAG_ADDRESS:
        block = 1;
        block_break(S, n->tag == TAG_DIV ? 0 : gap_for(S, &c), &c);
        S->align = align_attr(html_attr(d, n, "align"), S->align);
        if (n->tag == TAG_ADDRESS) c.face |= FACE_ITALIC;
        break;
    case TAG_CENTER:
        block = 1;
        block_break(S, 0, &c);
        S->align = ALIGN_CENTER;
        break;
    case TAG_H1: case TAG_H2: case TAG_H3: case TAG_H4: case TAG_H5: case TAG_H6:
        block = 1;
        c.size_index = 6 - (n->tag - TAG_H1);
        c.face |= FACE_BOLD;
        block_break(S, gap_for(S, &c), &c);
        S->align = align_attr(html_attr(d, n, "align"), S->align);
        break;
    case TAG_BLOCKQUOTE:
        block = 1;
        block_break(S, gap_for(S, &c), &c);
        S->left += ZS(S, INDENT);
        S->right -= ZS(S, INDENT);
        break;
    case TAG_PRE:
        block = 1;
        block_break(S, gap_for(S, &c), &c);
        c.pre = 1;
        break;
    case TAG_UL: case TAG_OL: case TAG_DIR: case TAG_MENU: case TAG_DL: {
        int nested = 0, compact = is_compact(d, n);
        long p;
        for (p = n->parent; p >= 0; p = NODE(d, p)->parent)
            if (NODE(d, p)->tag == TAG_UL || NODE(d, p)->tag == TAG_OL || NODE(d, p)->tag == TAG_DL) nested = 1;
        block = 1;
        block_break(S, nested || compact ? 0 : gap_for(S, &c), &c);
        if (n->tag != TAG_DL) {
            /* room for the markers: a Roman numeral is wider than the usual indent */
            const char *t = n->tag == TAG_OL ? html_attr(d, n, "type") : NULL;
            short ind = t && (*t == 'i' || *t == 'I') ? 40 : INDENT;
            S->left += ZS(S, compact ? ind - 8 : ind);
        }
        if (n->tag == TAG_OL) {
            long k, num = (v = html_attr(d, n, "start")) ? atol(v) : 1, prev = -1;
            S->lstyle = ol_style(html_attr(d, n, "type"), '1');
            for (k = n->first; k >= 0 && !S->oom; prev = k, k = NODE(d, k)->next) {
                if (NODE(d, k)->tag == TAG_LI) {
                    /* TYPE and VALUE on an item hold for it and the items after it */
                    S->lstyle = ol_style(html_attr(d, NODE(d, k), "type"), S->lstyle);
                    if ((v = html_attr(d, NODE(d, k), "value")) && *v) num = atol(v);
                    S->marker_len = number_text(S->marker, num++, S->lstyle);
                    S->marker_shape = 0;
                    block_break(S, 0, &c);
                    children(S, k, &c);
                } else {
                    S->before = prev;
                    walk(S, k, c);
                }
            }
            block_break(S, nested || compact ? 0 : gap_for(S, &c), &c);
            S->left = save_left; S->right = save_right; S->align = save_align; S->lstyle = save_lstyle;
            return;
        }
        if (n->tag != TAG_DL) S->lstyle = ul_style(html_attr(d, n, "type"), 'd');
        break;
    }
    case TAG_LI:
        block_break(S, 0, &c);
        if ((v = html_attr(d, n, "type"))) S->lstyle = ul_style(v, S->lstyle);
        S->marker_shape = (char)(1 + (S->lstyle == 'c' ? MARK_CIRCLE : S->lstyle == 's' ? MARK_SQUARE : MARK_DISC));
        S->marker_len = 1;
        break;
    case TAG_DT:
        block_break(S, 0, &c);
        break;
    case TAG_DD: {
        /* DL COMPACT: the definition starts beside a term that's shorter than the indent */
        const Node *dl = n->parent >= 0 ? NODE(d, n->parent) : NULL;
        short ind = ZS(S, INDENT);
        if (dl && dl->tag == TAG_DL && is_compact(d, dl) && before >= 0 && NODE(d, before)->tag == TAG_DT &&
            S->L->nruns > S->line_first && S->x + ZS(S, 4) <= S->left + ind) {
            S->left += ind;
            S->x = S->left;
            S->space = 0;
            S->fresh = 1;
        } else {
            block_break(S, 0, &c);
            S->left += ind;
        }
        block = 1;
        break;
    }
    case TAG_TABLE:
        /* tables start below floats rather than squeeze in beside them */
        finish_line(S, 0, &c);
        clear_floats(S, 'a');
        table(S, node, c);
        return;
    /* rows and cells outside any table: rows break lines, cells are separated by space */
    case TAG_CAPTION:
        block = 1;
        block_break(S, 0, &c);
        break;
    case TAG_TR:
        block_break(S, 0, &c);
        break;
    case TAG_TD: case TAG_TH:
        if (n->tag == TAG_TH) c.face |= FACE_BOLD;
        S->space = 1;
        children(S, node, &c);
        S->space = 1;
        return;
    case TAG_FORM:
        block = 1;
        block_break(S, 0, &c);
        break;
    }

    children(S, node, &c);

    if (block) {
        short g = (n->tag == TAG_DIV || n->tag == TAG_CENTER || n->tag == TAG_DD || n->tag == TAG_FORM ||
                   n->tag == TAG_CAPTION) ? 0 : gap_for(S, &c);
        if (n->tag == TAG_UL || n->tag == TAG_DIR || n->tag == TAG_MENU || n->tag == TAG_DL) {
            long p; int nested = is_compact(d, n);
            for (p = n->parent; p >= 0; p = NODE(d, p)->parent)
                if (NODE(d, p)->tag == TAG_UL || NODE(d, p)->tag == TAG_OL || NODE(d, p)->tag == TAG_DL) nested = 1;
            if (nested) g = 0;
        }
        block_break(S, g, &c);
        S->lstyle = save_lstyle;
        S->left = save_left;
        S->right = save_right;
        S->align = save_align;
    }
}

static int by_y(const void *a, const void *b)
{
    const MLine *p = a, *q = b;
    if (p->y != q->y) return p->y < q->y ? -1 : 1;
    return p->first < q->first ? -1 : p->first > q->first;
}

/* Give back what the lists grew beyond what they hold; shrinking stays in place */
static void fit(void **p, long *cap, long n, long size)
{
    void *q;
    if (*p && n > 0 && (q = realloc(*p, n * size))) { *p = q; *cap = n; }
}

/* How much of each list a page is likely to need, from one look at its nodes, for its
   first layout. Lines come from the text without the white space around it, as if it were
   set in a column half the width, and from what starts a line of its own. Each line
   likely has a run or more, and links and styles (B to NOBR) make more. Each table and
   cell may have a frame and a fill. Links and anchors are A's HREFs and NAMEs. Generated
   text is an OL item's number. Measuring tables keeps one entry for each TABLE. */
static void guess_room(const Doc *d, short width, short zoom, LayoutRoom *r)
{
    long i, vis = 0, styles = 0, starts = 0, cells = 0, tables = 0, href = 0, name = 0, numbered = 0;
    long col = (long)width * 9 / (zoom ? zoom : 9) / 2;
    /* a chunk at a time, as the nodes are in order */
    for (i = 0; i < d->nnodes; i += NODE_CHUNK) {
        const Node *n = d->nodes[i >> NODE_SHIFT], *end = n + (d->nnodes - i < NODE_CHUNK ? d->nnodes - i : NODE_CHUNK);
        for (; n < end; n++) {
            short t = n->tag;
            if (t == TAG_TEXT) {
                /* its length less the white space at its ends: none, for the white space
                   between tags, which is most of the text of some pages */
                const unsigned char *p = (const unsigned char *)d->text + n->text, *e = p + n->len;
                while (p < e && *p <= ' ') p++;
                while (e > p && e[-1] <= ' ') e--;
                vis += e - p;
            } else if (t == TAG_A) {
                if (html_attr(d, n, "href")) href++;
                if (html_attr(d, n, "name")) name++;
            } else if (t >= TAG_B && t <= TAG_NOBR) styles++;
            else if (t == TAG_TABLE) tables++;
            else if (t == TAG_TD || t == TAG_TH) cells++;
            else if (t == TAG_LI || t == TAG_BR || t == TAG_P || t == TAG_DT || t == TAG_DD || t == TAG_IMG ||
                     t == TAG_INPUT || t == TAG_SELECT || t == TAG_TEXTAREA || t == TAG_BUTTON) {
                starts++;
                if (t == TAG_LI && n->parent >= 0 && NODE_AT(d, n->parent)->tag == TAG_OL) numbered++;
            }
        }
    }
    if (col < 40) col = 40;
    r->n[ROOM_LINES] = vis * 6 / col + starts / 2 + starts % 2 + cells + 8;
    r->n[ROOM_RUNS] = r->n[ROOM_LINES] + r->n[ROOM_LINES] / 4 + (href + styles) / 2 + 8;
    r->n[ROOM_GEN] = numbered * 6;
    r->n[ROOM_LINKS] = href;
    r->n[ROOM_ANCHORS] = name;
    r->n[ROOM_BOXES] = cells + tables;
    r->n[ROOM_TABLES] = tables;
}

/* The Layout's lists, in LayoutRoom's order: where each one's pointer, count, and room are,
   and how big its entries are */
static const struct { unsigned char p, n, cap, size; } LISTS[6] = {
    { offsetof(Layout, lines), offsetof(Layout, nlines), offsetof(Layout, cap_lines), sizeof(MLine) },
    { offsetof(Layout, runs), offsetof(Layout, nruns), offsetof(Layout, cap_runs), sizeof(Run) },
    { offsetof(Layout, gen), offsetof(Layout, gen_len), offsetof(Layout, cap_gen), 1 },
    { offsetof(Layout, links), offsetof(Layout, nlinks), offsetof(Layout, cap_links), sizeof(char *) },
    { offsetof(Layout, anchors), offsetof(Layout, nanchors), offsetof(Layout, cap_anchors), sizeof(Anchor) },
    { offsetof(Layout, boxes), offsetof(Layout, nboxes), offsetof(Layout, cap_boxes), sizeof(Box) },
};
#define LIST_P(L, k) ((void **)((char *)(L) + LISTS[k].p))
#define LIST_N(L, k) ((long *)((char *)(L) + LISTS[k].n))
#define LIST_CAP(L, k) ((long *)((char *)(L) + LISTS[k].cap))

int layout_doc(Layout *L, const Doc *d, const Metrics *m, short width)
{
    return layout_doc_room(L, d, m, width, NULL);
}

int layout_doc_room(Layout *L, const Doc *d, const Metrics *m, short width, const LayoutRoom *room)
{
    State S;
    Shared sh;
    Ctx c;
    LayoutRoom r;
    long i, *want = r.n;
    int k;
    short mw, mh;
    memset(L, 0, sizeof *L);
    memset(&S, 0, sizeof S);
    memset(&sh, 0, sizeof sh);
    /* Room for each list at the start: what the page's last layout used, and a little more
       (the width may have changed), or else a guess from the page */
    if (room && (room->n[ROOM_LINES] || room->n[ROOM_RUNS])) {
        r = *room;
        for (k = 0; k < 6; k++) if (want[k]) want[k] += want[k] / 16 + 4;
    } else guess_room(d, width, m->zoom, &r);
    for (k = 0; k < 6; k++)
        if (want[k] > 0) {
            if (!(*LIST_P(L, k) = malloc(want[k] * LISTS[k].size))) S.oom = 1;
            else *LIST_CAP(L, k) = want[k];
        }
    sh.step = r.n[ROOM_TABLES] > 4 ? r.n[ROOM_TABLES] : 4;
    S.L = L; S.d = d; S.m = m; S.sh = &sh;
    S.basefont = 3;
    S.lstyle = 'd';
    S.before = -1;
    S.zt = m->zoom ? m->zoom : 9;
    S.zn = m->text_only ? 9 : S.zt;
    mw = ZS(&S, m->margins ? m->margin_w : MARGIN);
    mh = ZS(&S, m->margins ? m->margin_h : MARGIN);
    S.left = S.x = mw;
    S.right = width - mw;
    S.y = S.top = mh;
    memset(&c, 0, sizeof c);
    c.font = FONT_PROP;
    c.size_index = 3;
    L->width = width;
    /* BODY's colors, on the page's root (html.c) */
    L->col.text = color_index(&S, html_attr(d, NODE(d, 0), "text"));
    L->col.bg = color_index(&S, html_attr(d, NODE(d, 0), "bgcolor"));
    L->col.link = color_index(&S, html_attr(d, NODE(d, 0), "link"));
    L->col.vlink = color_index(&S, html_attr(d, NODE(d, 0), "vlink"));
    sh.words = calloc(WORDS, sizeof(Word));
    if (!S.oom) {
        walk(&S, 0, c);
        finish_line(&S, 0, &c);
    }
    for (i = 0; i < sh.n; i++) free(sh.tables[i].cells);
    free(sh.tables);
    free(sh.words);
    L->height = S.y;
    for (i = 0; i < L->nlines; i++)
        if (L->lines[i].y + L->lines[i].height > L->height) L->height = L->lines[i].y + L->lines[i].height;
    L->height += mh;
    if (L->nlines) qsort(L->lines, L->nlines, sizeof(MLine), by_y);
    for (k = 0; k < 6; k++) {
        L->used.n[k] = *LIST_N(L, k);
        fit(LIST_P(L, k), LIST_CAP(L, k), *LIST_N(L, k), LISTS[k].size);
    }
    L->used.n[ROOM_TABLES] = sh.n;
    fit((void **)&L->col.rgb, &L->col.cap, L->col.n, sizeof(long));
    return sh.stopped ? -2 : S.oom ? -1 : 0;
}

void layout_free(Layout *L)
{
    long i;
    for (i = 0; i < L->nlinks; i++) free(L->links[i]);
    for (i = 0; i < L->nanchors; i++) free(L->anchors[i].name);
    free(L->lines); free(L->runs); free(L->gen); free(L->links); free(L->anchors); free(L->boxes);
    free(L->col.rgb); free(L->col.seen);
    memset(L, 0, sizeof *L);
}

long layout_line_at(const Layout *L, long y)
{
    long lo = 0, hi = L->nlines;
    y -= L->tallest;
    while (lo < hi) {
        long mid = (lo + hi) / 2;
        if (L->lines[mid].y < y) lo = mid + 1; else hi = mid;
    }
    return lo;
}

const Run *layout_hit(const Layout *L, long y, short x)
{
    long i, k;
    for (i = layout_line_at(L, y); i < L->nlines && L->lines[i].y <= y; i++) {
        const MLine *ln = &L->lines[i];
        if (y >= ln->y + ln->height) continue;
        for (k = ln->first; k < ln->first + ln->count; k++) {
            const Run *r = &L->runs[k];
            if (x >= r->x && x < r->x + r->width) return r;
        }
    }
    return NULL;
}
