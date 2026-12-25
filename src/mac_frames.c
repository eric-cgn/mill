/* Frames, in a segment of its own (mill.segmap) that only a window with frames or IFRAMEs
   loads, and that goes again once no window has any: a FRAMESET made into frames, their
   sizes and borders, dragging a border, where a TARGET loads, Back and Forward a frame at a
   time, and IFRAMEs placed in their pages. What every page needs, the frame tree and the
   scroll bars, is in mac_main.c. */
#include <Multiverse.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "core/frameset.h"
#include "core/url.h"
#include "mac_page.h"

#define BORDER 4        /* a frame border's width, unless the FRAMESET says: a line each side, gray between */
#define FRAME_MIN 16    /* how small dragging a border can make a frame */
#define ITEMS 48        /* the most frames a FRAMESET page has */
#define DEPTH 3         /* how deep frames go in frames, for the stack: a page that names itself as a frame stops there */

short frames_in_use;

static char *copy_of(const char *s)
{
    char *c;
    if (!s || !(c = malloc(strlen(s) + 1))) return NULL;
    return strcpy(c, s);
}

/* "0" or "no": FRAMEBORDER's way of saying none */
static Boolean says_no(const char *v)
{
    return v && (!strcmp(v, "0") || (v[0] | 32) == 'n');
}

static short number(const char *v, short none)
{
    long n;
    if (!v || *v < '0' || *v > '9') return none;
    n = atol(v);
    return (short)(n > 100 ? 100 : n);
}

/* ------------------------------------------------------------ making frames */

/* A FRAME's own settings: its page's scrolling and margins, its name, its address */
static Boolean frame_from(Frame *f, const Doc *d, const Node *n, const char *base)
{
    const char *v;
    char url[300];
    Page *p = page_new(f);
    if (!p) return false;
    v = html_attr(d, n, "scrolling");
    if (v && ((v[0] | 32) == 'y')) p->scrolling = SCROLL_YES;
    else if (v && ((v[0] | 32) == 'n')) p->scrolling = SCROLL_NO;
    p->margin_w = number(html_attr(d, n, "marginwidth"), -1);
    p->margin_h = number(html_attr(d, n, "marginheight"), -1);
    if (p->margin_w >= 0 || p->margin_h >= 0) {
        /* one given: the other is the usual 8 */
        p->margins = true;
        if (p->margin_w < 0) p->margin_w = 8;
        if (p->margin_h < 0) p->margin_h = 8;
    }
    f->name = copy_of(html_attr(d, n, "name"));
    f->noresize = html_attr(d, n, "noresize") != NULL;
    f->no_border = says_no(html_attr(d, n, "frameborder"));
    if ((v = html_attr(d, n, "src")) && !url_resolve(base, v, url, sizeof url)) f->src = copy_of(url);
    return true;
}

/* The frames of a FRAMESET from items[at] on, in f: its kids, and theirs. The index after them. */
static int make_kids(Frame *f, const Doc *d, const FrameItem *items, int at, int count, const char *base)
{
    const FrameItem *it = &items[at];
    const Node *n = NODE(d, it->node);
    const char *v;
    short k;
    int next = at + 1;
    f->cols = it->cols;
    f->sizes = copy_of(html_attr(d, n, it->cols ? "cols" : "rows"));
    /* the borders: BORDER (Netscape's) or FRAMESPACING (Microsoft's), none with FRAMEBORDER=0, else the parent's */
    f->border = f->parent ? f->parent->border : BORDER;
    if ((v = html_attr(d, n, "border")) || (v = html_attr(d, n, "framespacing"))) f->border = number(v, BORDER) > 12 ? 12 : number(v, BORDER);
    if (says_no(html_attr(d, n, "frameborder"))) f->border = 0;
    if (!it->nkids) return next;
    if (!(f->kids = calloc(it->nkids, sizeof(Frame)))) return count;
    f->nkids = it->nkids;
    for (k = 0; k < it->nkids && next < count; k++) {
        Frame *kid = &f->kids[k];
        const Node *kn = NODE(d, items[next].node);
        kid->parent = f;
        if (kn->tag == TAG_FRAMESET) next = make_kids(kid, d, items, next, count, base);
        else {
            if (!frame_from(kid, d, kn, base)) { f->nkids = k; return count; }
            next++;
        }
    }
    f->nkids = k;
    return next;
}

/* How many frames f is in */
static short depth_of(const Frame *f)
{
    short n = 0;
    while (f) {
        n++;
        f = f->parent ? f->parent : f->holder ? f->holder->frame : NULL;
    }
    return n;
}

/* The largest page in f, which the keys scroll first */
static Page *largest(Frame *f, long *area)
{
    Page *best = NULL, *p;
    long a;
    short i;
    if (!f->kids) {
        *area = (long)(f->r.right - f->r.left) * (f->r.bottom - f->r.top);
        return f->page;
    }
    *area = -1;
    for (i = 0; i < f->nkids; i++)
        if ((p = largest(&f->kids[i], &a)) && a > *area) { *area = a; best = p; }
    return best;
}

/* Whether page p is in frame f */
static Boolean within(Frame *f, Page *p)
{
    short i;
    if (f->page == p) return true;
    if (f->page) for (i = 0; i < f->page->niframes; i++) if (within(&f->page->iframes[i], p)) return true;
    for (i = 0; i < f->nkids; i++) if (within(&f->kids[i], p)) return true;
    return false;
}

/* The page just read (pg) is a FRAMESET: its frames take its place in its frame, empty for
   now (frames_load_kids loads them), and its own document goes. False if it isn't one. */
Boolean frames_build(void)
{
    FrameItem *items;
    Frame *f = pg->frame;
    char title[sizeof pg->doc.title];
    long fs;
    int n;
    Boolean chosen;
    frames_in_use = 1;
    if (depth_of(f) > DEPTH || (fs = frameset_of(&pg->doc)) < 0) return false;
    if (!(items = malloc(ITEMS * sizeof(FrameItem)))) return false;
    n = frameset_items(&pg->doc, fs, items, ITEMS);
    chosen = within(f, br->cur);
    make_kids(f, &pg->doc, items, 0, n, pg->page_url);
    free(items);
    if (!f->kids) { free(f->sizes); f->sizes = NULL; return false; }
    /* the FRAMESET's own document goes; its address and title stay, for the window */
    strcpy(title, pg->doc.title);
    page_drop();
    strcpy(pg->doc.title, title);
    pg->scroll_x = pg->scroll_y = 0;
    place_frame(f, &f->r);
    if (chosen) {
        long a;
        Page *p = largest(f, &a);
        br->cur = p ? p : pg;
    }
    return true;
}

/* Let go of a frame's rows or columns and its page's IFRAMEs, and what's in them; the frame
   is its page's again */
static void free_frame(Frame *f)
{
    frames_free(f);
    if (f->page) page_free(f->page);
    free(f->sizes);
    free(f->name);
    free(f->src);
}

void frames_free(Frame *f)
{
    Page *cur = br->cur;
    short i;
    Boolean gone = cur != f->page && within(f, cur);
    if (f->kids) {
        for (i = 0; i < f->nkids; i++) free_frame(&f->kids[i]);
        free(f->kids);
        f->kids = NULL;
        f->nkids = 0;
        free(f->sizes);
        f->sizes = NULL;
    }
    if (f->page && f->page->iframes) {
        Page *p = f->page;
        for (i = 0; i < p->niframes; i++) free_frame(&p->iframes[i]);
        free(p->iframes);
        p->iframes = NULL;
        p->niframes = 0;
    }
    if (gone) br->cur = f->page ? f->page : &br->top;
    if (f->page) place_frame(f, &f->r);
}

/* ------------------------------------------------------------ where frames are */

/* The page whose frame holds p, or an IFRAME's in it; NULL for a border or the toolbar. A
   frame's scroll bars reach a pixel past it, onto the line around it. */
Page *frames_page_at(Point p)
{
    Frame *f = &br->root;
    Page *at;
    short i;
    for (;;) {
        Rect r = f->r;
        InsetRect(&r, -1, -1);
        if (!PtInRect(p, &r)) return NULL;
        if (!f->kids) break;
        for (i = 0; i < f->nkids && !PtInRect(p, &f->kids[i].r); i++) {}
        if (i == f->nkids)      /* on the line around one, or between them */
            for (i = 0; i < f->nkids; i++) {
                r = f->kids[i].r;
                InsetRect(&r, -1, -1);
                if (PtInRect(p, &r)) break;
            }
        if (i == f->nkids) return NULL;
        f = &f->kids[i];
    }
    if (!(at = f->page)) return NULL;
    for (i = 0; i < at->niframes; i++) {
        Frame *in = &at->iframes[i];
        Rect r;
        if (in->page && SectRect(&in->r, &at->shown_r, &r) && PtInRect(p, &r)) { at = in->page; i = -1; }
    }
    return at;
}

/* A frame that scrolls only when it must (SCROLLING=AUTO), just laid out: a scroll bar if its
   page is taller than it, or none if it's shorter now. True if that changed, and the page has
   to be laid out again for its new width. */
Boolean frames_rebar(void)
{
    if ((pg->lay.height > pg->view_r.bottom - pg->view_r.top) == pg->vbar) return false;
    if (!pg->vbar && !pg->vscroll && !(pg->vscroll = new_bar())) return false;
    pg->vbar = !pg->vbar;
    page_geometry();
    show_scroll_bar(pg->vscroll, pg->vbar);
    return true;
}

/* SCROLLING=YES: both scroll bars always; NO: neither */
void frames_fixed_bars(void)
{
    pg->vbar = pg->hbar = pg->scrolling == SCROLL_YES;
    if (pg->vbar && !pg->vscroll) pg->vscroll = new_bar();
    if (pg->hbar && !pg->hscroll) pg->hscroll = new_bar();
}

/* Where each of a FRAMESET's rows or columns starts, across or down, and its size; n of them */
static void slots(Frame *f, short *at, short *size, short *n)
{
    short sizes[FRAMESET_MAX], i, total, from;
    Rect r = f->r;
    total = f->cols ? r.right - r.left : r.bottom - r.top;
    *n = (short)frameset_sizes(f->sizes, 0, sizes, FRAMESET_MAX);
    total -= (*n - 1) * f->border;
    frameset_sizes(f->sizes, total < 0 ? 0 : total, sizes, FRAMESET_MAX);
    from = f->cols ? r.left : r.top;
    for (i = 0; i < *n; i++) {
        at[i] = from;
        size[i] = sizes[i];
        from += sizes[i] + f->border;
    }
}

static void slot_rect(Frame *f, short at, short size, Rect *r)
{
    *r = f->r;
    if (f->cols) { r->left = at; r->right = at + size; }
    else { r->top = at; r->bottom = at + size; }
}

/* A FRAMESET's rows or columns, placed in it */
void frames_split(Frame *f)
{
    short at[FRAMESET_MAX], size[FRAMESET_MAX], n, i;
    slots(f, at, size, &n);
    for (i = 0; i < f->nkids && i < n; i++) {
        Rect r;
        slot_rect(f, at[i], size[i], &r);
        place_frame(&f->kids[i], &r);
    }
}

/* The borders between a FRAMESET's rows or columns, and any of them it has no frame for */
void frames_draw_borders(Frame *f)
{
    short at[FRAMESET_MAX], size[FRAMESET_MAX], n, i;
    slots(f, at, size, &n);
    for (i = 0; i < n; i++) {
        Rect r;
        if (i >= f->nkids) { slot_rect(f, at[i], size[i], &r); EraseRect(&r); }
        if (i == n - 1 || !f->border) continue;
        slot_rect(f, at[i] + size[i], f->border, &r);
        if (i + 1 < f->nkids && f->kids[i].no_border && f->kids[i + 1].no_border) { EraseRect(&r); continue; }  /* FRAMEBORDER=0 on both */
        FillRect(&r, &qd.gray);
        if (f->cols) {
            MoveTo(r.left, r.top); LineTo(r.left, r.bottom - 1);
            MoveTo(r.right - 1, r.top); LineTo(r.right - 1, r.bottom - 1);
        } else {
            MoveTo(r.left, r.top); LineTo(r.right - 1, r.top);
            MoveTo(r.left, r.bottom - 1); LineTo(r.right - 1, r.bottom - 1);
        }
    }
}

static void relayout_all(Frame *f)
{
    short i;
    if (f->kids) { for (i = 0; i < f->nkids; i++) relayout_all(&f->kids[i]); return; }
    if (f->page) relayout_page(f->page);
}

/* A gray bar where a border being dragged would go */
static void drag_bar(Frame *f, short at, short w)
{
    Rect r;
    slot_rect(f, at, w < 2 ? 2 : w, &r);
    PenMode(patXor);
    PenPat(&qd.gray);
    PaintRect(&r);
    PenNormal();
}

/* A click on a border: dragged, unless a frame beside it has NORESIZE, and the frames on
   both sides laid out again for their new sizes. True if p was on a border. */
Boolean frames_border_click(Frame *f, Point p)
{
    short at[FRAMESET_MAX], size[FRAMESET_MAX], n, i, k, low, high, now, start;
    Rect r;
    frames_in_use = 1;
    if (!f->kids) return false;
    slots(f, at, size, &n);
    for (i = 0; i < f->nkids; i++) {
        slot_rect(f, at[i], size[i], &r);
        InsetRect(&r, -1, -1);
        if (PtInRect(p, &r) && f->kids[i].kids) return frames_border_click(&f->kids[i], p);
    }
    for (i = 0; i + 1 < n && i + 1 < f->nkids; i++) {
        slot_rect(f, at[i] + size[i], f->border, &r);
        if (PtInRect(p, &r)) break;
    }
    if (i + 1 >= n || i + 1 >= f->nkids) return false;
    if (f->kids[i].noresize || f->kids[i + 1].noresize || !f->border || (f->kids[i].no_border && f->kids[i + 1].no_border)) return true;
    low = at[i] + FRAME_MIN;
    high = at[i + 1] + size[i + 1] - FRAME_MIN - f->border;
    if (high < low) return true;
    start = now = at[i] + size[i];
    {
        Point m;
        short grab = (f->cols ? p.h : p.v) - now;
        drag_bar(f, now, f->border);
        while (StillDown()) {
            short to;
            GetMouse(&m);
            to = (f->cols ? m.h : m.v) - grab;
            if (to < low) to = low;
            if (to > high) to = high;
            if (to == now) continue;
            drag_bar(f, now, f->border);
            now = to;
            drag_bar(f, now, f->border);
        }
        drag_bar(f, now, f->border);
    }
    if (now == start) return true;
    /* the sizes are pixels from now on, scaled to fit if the window changes size */
    size[i] += now - start;
    size[i + 1] -= now - start;
    {
        char spec[FRAMESET_MAX * 7];
        long o = 0;
        for (k = 0; k < n; k++) o += sprintf(spec + o, "%s%d", k ? "," : "", size[k]);
        free(f->sizes);
        f->sizes = copy_of(spec);
    }
    place_frame(f, &f->r);
    relayout_all(&f->kids[i]);
    relayout_all(&f->kids[i + 1]);
    InvalRect(&f->r);
    return true;
}

/* ------------------------------------------------------------ loading frames */

static Boolean load_leaves(Frame *f, const char *from)
{
    short i;
    if (f->kids) {
        for (i = 0; i < f->nkids; i++) if (!load_leaves(&f->kids[i], from)) return false;
        return true;
    }
    if (!f->page || !f->src) return true;
    pg = f->page;
    {
        char url[300];
        strcpy(url, f->src);
        load(url, false, from, NULL, NULL);
    }
    return !stopped;
}

/* Each frame's page of the FRAMESET just shown in f, one after another, each with its images
   and IFRAMEs before the next. Stop stops them all. */
void frames_load_kids(Frame *f)
{
    Page *was = pg;
    char from[300];
    strcpy(from, f->page ? f->page->page_url : "");
    load_leaves(f, from[0] ? from : NULL);
    pg = was;
}

/* ------------------------------------------------------------ IFRAMEs */

/* The page's IFRAMEs, each a frame with a page of its own, empty for now */
void frames_find_iframes(void)
{
    long i, n = 0;
    short k = 0;
    frames_in_use = 1;
    if (depth_of(pg->frame) > DEPTH) return;
    for (i = 0; i < pg->doc.nnodes; i++) if (NODE(&pg->doc, i)->tag == TAG_IFRAME) n++;
    if (!n || n > 100 || !(pg->iframes = calloc(n, sizeof(Frame)))) return;
    for (i = 0; i < pg->doc.nnodes && k < n; i++) {
        Frame *f = &pg->iframes[k];
        if (NODE(&pg->doc, i)->tag != TAG_IFRAME) continue;
        f->holder = pg;
        f->node = i;
        SetRect(&f->r, -32000, -32000, -32000, -32000);
        if (!frame_from(f, &pg->doc, NODE(&pg->doc, i), pg->page_url)) break;
        k++;
    }
    pg->niframes = k;
}

static Frame *iframe_of(Page *p, long node)
{
    short i;
    for (i = 0; i < p->niframes; i++) if (p->iframes[i].node == node) return &p->iframes[i];
    return NULL;
}

/* Where the IFRAME of run r is, inside its border, in the window, as its page (pg) is scrolled
   now, its line's top being top */
static void inside(const Run *r, short top, Rect *in)
{
    short left = pg->view_r.left - (short)pg->scroll_x;
    SetRect(in, left + r->x + r->face, top + r->face, left + r->x + r->width - r->face, top + r->size - r->face);
}

/* An IFRAME's frame placed at in, its page's view cut by the page it's in */
static void place_iframe(Frame *f, const Rect *in)
{
    Page *holder = f->holder;
    place_frame(f, in);
    if (f->page) SectRect(&f->page->view_r, &holder->shown_r, &f->page->shown_r);
}

/* Once the page (pg) is laid out: each IFRAME's frame sized as the layout made it, and its
   page laid out again if its width changed */
void frames_place_iframes(void)
{
    Page *holder = pg;
    long i, k;
    for (i = 0; i < holder->lay.nlines; i++) {
        const MLine *ln = &holder->lay.lines[i];
        for (k = ln->first; k < ln->first + ln->count; k++) {
            const Run *r = &holder->lay.runs[k];
            Frame *f;
            Rect in;
            short was;
            if (r->kind != RUN_FRAME || !(f = iframe_of(holder, r->text)) || !f->page) continue;
            was = f->page->view_r.right - f->page->view_r.left;
            inside(r, holder->view_r.top + (short)(ln->y - holder->scroll_y) + ln->ascent - r->font, &in);
            place_iframe(f, &in);
            if (f->page->have_page && f->page->view_r.right - f->page->view_r.left != was) relayout_page(f->page);
            pg = holder;
        }
    }
}

/* The page's IFRAMEs, out of the way until it draws them again where they are now */
void frames_park_iframes(Page *p)
{
    short i;
    for (i = 0; i < p->niframes; i++) {
        Page *in = p->iframes[i].page;
        SetRect(&p->iframes[i].r, -32000, -32000, -32000, -32000);
        if (!in) continue;
        SetRect(&in->shown_r, 0, 0, 0, 0);
        if (in->vscroll) SetRect(&(*in->vscroll)->contrlRect, -32000, -32000, -32000 + SCROLL, -32000 + 32);
        if (in->hscroll) SetRect(&(*in->hscroll)->contrlRect, -32000, -32000, -32000 + 32, -32000 + SCROLL);
    }
}

/* Draw the IFRAME of run r, its line's top at top, in the page being drawn (pg): its border,
   and its own page in it, with its scroll bars */
void frames_draw_iframe(const Run *r, short top)
{
    Page *holder = pg;
    Frame *f = iframe_of(holder, r->text);
    Rect in;
    inside(r, top, &in);
    if (r->face) {
        Rect box = in;
        InsetRect(&box, -r->face, -r->face);
        PenSize(r->face, r->face);
        FrameRect(&box);
        PenNormal();
    }
    if (!f || !f->page || printing) return;
    place_iframe(f, &in);
    pg = f->page;
    draw_page_in(pg);
    page_bars_draw(pg);
    pg = holder;
}

/* The page's IFRAMEs' pages, one after another, after its own images */
void frames_load_iframes(void)
{
    Page *holder = pg;
    char from[300];
    short i;
    strcpy(from, holder->page_url);
    for (i = 0; i < holder->niframes && !stopped; i++) {
        Frame *f = &holder->iframes[i];
        char url[300];
        if (!f->page || !f->src) continue;
        strcpy(url, f->src);
        pg = f->page;
        load(url, false, from, NULL, NULL);
        pg = holder;
    }
}

/* ------------------------------------------------------------ TARGET */

/* The frame named name, in f or in what's in it */
static Frame *named(Frame *f, const char *name)
{
    Frame *found;
    short i;
    if (f->name && !strcmp(f->name, name)) return f;
    for (i = 0; i < f->nkids; i++) if ((found = named(&f->kids[i], name))) return found;
    if (f->page) for (i = 0; i < f->page->niframes; i++) if ((found = named(&f->page->iframes[i], name))) return found;
    return NULL;
}

/* A frame's page to load into: a FRAMESET of its page's own gets one, which takes the place
   of its rows or columns once it loads */
static Page *page_of(Frame *f)
{
    if (f == &br->root) return &br->top;
    return f->page ? f->page : page_new(f);
}

/* The A a run is part of, or -1 */
static long link_node(const Doc *d, const Run *r)
{
    long n = -1, i;
    if (r->kind == RUN_IMAGE || r->kind == RUN_FRAME) n = r->text;
    else if (r->kind == RUN_TEXT)
        for (i = 0; i < d->nnodes; i++) {
            const Node *t = NODE(d, i);
            if (t->tag == TAG_TEXT && r->text >= t->text && r->text < t->text + t->len) { n = i; break; }
        }
    while (n > 0 && NODE(d, n)->tag != TAG_A) n = NODE(d, n)->parent;
    return n > 0 ? n : -1;
}

/* Where a link (run r) or a form or an AREA (node) on the page being worked on loads, by its
   TARGET or else the page's BASE TARGET: the page of the frame it names (pg for its own),
   or NULL for a new window, for _blank or a name no frame has */
Page *frames_target(const Run *r, long node)
{
    const Doc *d = &pg->doc;
    const char *t = NULL;
    char name[64];
    Frame *f = pg->frame, *to;
    long i;
    frames_in_use = 1;
    if (r) node = link_node(d, r);
    if (node >= 0) t = html_attr(d, NODE(d, node), "target");
    for (i = 0; !t && i < d->nnodes; i++)
        if (NODE(d, i)->tag == TAG_BASE) t = html_attr(d, NODE(d, i), "target");
    if (!t || !*t) return pg;
    snprintf(name, sizeof name, "%s", t);
    if (!strcmp(name, "_self")) return pg;
    if (!strcmp(name, "_top")) return &br->top;
    if (!strcmp(name, "_blank")) return NULL;
    if (!strcmp(name, "_parent")) {
        if (f->holder) return f->holder;
        return f->parent ? page_of(f->parent) : pg;
    }
    if ((to = named(&br->root, name))) return page_of(to);
    return NULL;
}

/* ------------------------------------------------------------ Back and Forward */

/* Where the page being worked on is, for its history entries: a byte for each step from the
   window's frame to its own, a FRAMESET's row or column (1 on), or a page's IFRAME (0x81 on) */
void frames_where(char *out, int size)
{
    char rev[20];
    short n = 0, i;
    Frame *f = pg->frame;
    frames_in_use = 1;
    while (f && f != &br->root && n < (short)sizeof rev) {
        if (f->holder) {
            rev[n++] = (char)(0x81 + (f - f->holder->iframes));
            f = f->holder->frame;
        } else if (f->parent) {
            rev[n++] = (char)(1 + (f - f->parent->kids));
            f = f->parent;
        } else break;
    }
    if (n >= size) n = size - 1;
    for (i = 0; i < n; i++) out[i] = rev[n - 1 - i];
    out[n] = 0;
}

static Frame *frame_of(const char *where)
{
    Frame *f = &br->root;
    for (; *where; where++) {
        unsigned char b = (unsigned char)*where;
        if (b & 0x80) {
            if (!f->page || (b & 0x7F) > f->page->niframes) return NULL;
            f = &f->page->iframes[(b & 0x7F) - 1];
        } else {
            if (b > f->nkids) return NULL;
            f = &f->kids[b - 1];
        }
    }
    return f;
}

/* The page of the frame where says, or NULL if there's no such frame now */
Page *frames_page_of(const char *where)
{
    Frame *f;
    frames_in_use = 1;
    return (f = frame_of(where)) ? page_of(f) : NULL;
}

/* The last history entry at or before i that went to the whole window, or -1 */
static short whole(short i)
{
    while (i >= 0 && *entry_where(br->history[i])) i--;
    return i;
}

/* Load each frame that entries from+1 to to went to as it was at entry at: its last entry
   by then after top, the window's own page, or else what its FRAMESET first gave it */
static void replay(short from, short to, short at, short top)
{
    short i, k;
    for (i = from + 1; i <= to && !stopped; i++) {
        const char *where = entry_where(br->history[i]), *url = NULL;
        Frame *f;
        Page *p;
        char go_to[300];
        for (k = from + 1; k < i; k++) if (!strcmp(entry_where(br->history[k]), where)) break;
        if (k < i || !*where) continue;    /* that frame's done already */
        for (k = at; k > top; k--) if (!strcmp(entry_where(br->history[k]), where)) { url = br->history[k]; break; }
        if (!(f = frame_of(where)) || !(p = page_of(f))) continue;
        if (!url) url = f->src;
        if (!url) continue;
        snprintf(go_to, sizeof go_to, "%s", url);
        pg = p;
        coming_back = true;
        load(go_to, false, NULL, NULL, NULL);
    }
}

/* Back or Forward to history entry to, when a frame went somewhere between: each frame that
   changed loads again as it was then. Going back past a page of the whole window loads it,
   and then its frames as they were. */
void frames_history(short to)
{
    short from = br->hist_pos, now = whole(from), then = whole(to);
    frames_in_use = 1;
    br->hist_pos = to;
    if (now != then && then >= 0) {
        char url[300];
        snprintf(url, sizeof url, "%s", br->history[then]);
        pg = &br->top;
        coming_back = true;
        load(url, false, NULL, NULL, NULL);
        if (!stopped) replay(then, to, to, then);
    } else {
        replay(from < to ? from : to, from < to ? to : from, to, then);
    }
}
