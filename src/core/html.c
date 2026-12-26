#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "charset.h"
#include "html.h"

static const char *const TAG_NAMES[TAG_COUNT] = {
    "", "",
    "HTML", "HEAD", "TITLE", "BODY", "META", "SCRIPT", "STYLE",
    "P", "BR", "HR", "DIV", "CENTER", "BLOCKQUOTE", "PRE", "ADDRESS",
    "H1", "H2", "H3", "H4", "H5", "H6",
    "UL", "OL", "LI", "DL", "DT", "DD", "DIR", "MENU",
    "A", "B", "STRONG", "I", "EM", "U", "TT", "CODE", "KBD", "SAMP", "VAR",
    "CITE", "DFN", "BIG", "SMALL", "SUB", "SUP", "STRIKE", "FONT", "BASEFONT", "NOBR",
    "IMG", "MAP", "AREA",
    "TABLE", "CAPTION", "TR", "TD", "TH",
    "FORM", "INPUT", "SELECT", "OPTION", "TEXTAREA",
    "BASE", "LINK", "NOSCRIPT", "ISINDEX",
    "FRAMESET", "FRAME", "NOFRAMES", "IFRAME",
};

static int upper(int c) { return c >= 'a' && c <= 'z' ? c - 32 : c; }

int html_tag(const char *name, int len)
{
    int t, i;
    if (len == 1 && upper(name[0]) == 'S') return TAG_STRIKE;     /* S, as Netscape and IE read it */
    for (t = TAG_HTML; t < TAG_COUNT; t++) {
        const char *n = TAG_NAMES[t];
        for (i = 0; i < len && n[i] && upper(name[i]) == n[i]; i++) {}
        if (i == len && !n[i]) return t;
    }
    return TAG_UNKNOWN;
}

static int is_void(int t)
{
    switch (t) {
    case TAG_BR: case TAG_HR: case TAG_IMG: case TAG_META: case TAG_BASE: case TAG_LINK:
    case TAG_INPUT: case TAG_AREA: case TAG_BASEFONT: case TAG_FRAME: return 1;
    }
    return 0;
}

/* Starting one of these ends an open paragraph */
static int ends_p(int t)
{
    switch (t) {
    case TAG_P: case TAG_H1: case TAG_H2: case TAG_H3: case TAG_H4: case TAG_H5: case TAG_H6:
    case TAG_UL: case TAG_OL: case TAG_DL: case TAG_PRE: case TAG_DIV: case TAG_CENTER:
    case TAG_BLOCKQUOTE: case TAG_TABLE: case TAG_HR: case TAG_FORM: case TAG_ADDRESS: case TAG_DIR: case TAG_MENU:
        return 1;
    }
    return 0;
}

/* ------------------------------------------------------------ the page's memory */

/* The nodes and the attributes are kept in chunks that are made one at a time as the
   parse needs them, and never move, grow, or shrink. A directory of the chunks finds
   them. It's small, a pointer for each chunk, and it grows by DIR_STEP pointers. */
#define DIR_STEP 16

static int dir_room(void ***dir, long *entries, long need)
{
    void **q;
    if (need <= *entries) return 0;
    if (!(q = realloc(*dir, (*entries + DIR_STEP) * sizeof(void *)))) return -1;
    *dir = q;
    *entries += DIR_STEP;
    return 0;
}

static long add_node(Doc *d, int tag, long parent)
{
    Node *n;
    long i = d->nnodes;
    if (!(i & (NODE_CHUNK - 1))) {
        long c = i >> NODE_SHIFT;
        if (dir_room((void ***)&d->nodes, &d->node_dir, c + 1)) return -1;
        if (!(d->nodes[c] = malloc(NODE_CHUNK * sizeof(Node)))) return -1;
    }
    n = NODE_AT(d, i);
    n->tag = tag;
    n->parent = parent;
    n->first = n->last = n->next = -1;
    n->text = n->len = 0;
    n->attrs = -1;
    if (parent >= 0) {
        Node *p = NODE_AT(d, parent);
        if (p->last >= 0) NODE_AT(d, p->last)->next = i; else p->first = i;
        p->last = i;
    }
    d->nnodes++;
    return i;
}

/* The text has room made for it once, before the parse (html_text_bound), so it never
   grows. Running out would mean the bound is wrong, and the page stops there. */
static int add_text(Doc *d, const char *s, long len)
{
    if (d->text_len + len > d->cap_text) return -1;
    memcpy(d->text + d->text_len, s, len);
    d->text_len += len;
    return 0;
}

/* Room for one node's attributes, need bytes at most, all in one chunk: where they go,
   and in *at how Node.attrs finds them, or NULL when out of memory. They go on in the
   chunk being filled if they fit, else in a new chunk of ATTR_CHUNK bytes. Attributes
   longer than that get a chunk of their own, just their size, and the chunk being filled
   stays the one it was. */
static char *attr_room(Doc *d, long need, long *at)
{
    long c = d->attr_chunks;
    if (d->attr_fill >= 0 && need <= ATTR_CHUNK - d->attr_used) {
        *at = (d->attr_fill << ATTR_SHIFT) + d->attr_used;
        return d->attrs[d->attr_fill] + d->attr_used;
    }
    if (dir_room((void ***)&d->attrs, &d->attr_dir, c + 1)) return NULL;
    if (!(d->attrs[c] = malloc(need > ATTR_CHUNK ? need : ATTR_CHUNK))) return NULL;
    d->attr_chunks++;
    if (need <= ATTR_CHUNK) { d->attr_fill = c; d->attr_used = 0; }
    *at = c << ATTR_SHIFT;
    return d->attrs[c];
}

/* Decode entities and the page's charset in src[0..len) into Mac Roman in out (at most
   len bytes); returns length. */
static int page_charset;    /* CHARSET_MAC, CHARSET_LATIN1, or CHARSET_UTF8 */

__attribute__((optimize("O2"))) static long decode(const char *src, long len, char *out)
{
    long i = 0, n = 0;
    while (i < len) {
        unsigned char c = (unsigned char)src[i];
        if (c == '&') {
            long j = i + 1;
            while (j < len && j - i < 10 && src[j] != ';' && src[j] != '&' && src[j] != ' ' && src[j] != '<') j++;
            if (j > i + 1) {
                unsigned char m = entity_to_mac(src + i + 1, (int)(j - i - 1));
                if (m) {
                    out[n++] = (char)m;
                    i = (j < len && src[j] == ';') ? j + 1 : j;
                    continue;
                }
            }
        }
        if (c >= 0x80 && page_charset == CHARSET_UTF8) {
            long u;
            int k = utf8_char((const unsigned char *)src + i, len - i, &u);
            if (k) {
                unsigned char m = unicode_to_mac(u);
                if (m) out[n++] = (char)m;
                i += k;
                continue;
            }
        }
        out[n++] = page_charset == CHARSET_MAC ? (char)c : (char)latin1_to_mac(c);
        i++;
    }
    return n;
}

/* ------------------------------------------------------------ the parser */

typedef struct {
    Doc *doc;
    long stack[64];
    short tags[64];     /* each open node's tag, so closing tags needn't look up the nodes */
    int depth;
} Parser;

static long current(Parser *p) { return p->stack[p->depth - 1]; }

static int open_index(Parser *p, int tag)
{
    int i;
    for (i = p->depth - 1; i > 0; i--)
        if (p->tags[i] == tag) return i;
    return -1;
}

static void close_to(Parser *p, int index) { if (index > 0) p->depth = index; }

/* Close tag if it's open, but not past a containing element of the stop kind */
static void close_within(Parser *p, int tag, int stop1, int stop2)
{
    int i;
    for (i = p->depth - 1; i > 0; i--) {
        int t = p->tags[i];
        if (t == tag) { p->depth = i; return; }
        if (t == stop1 || t == stop2) return;
    }
}

static int start_tag(Parser *p, int tag, const char *attrs, long attrs_len);
static void end_tag(Parser *p, int tag);

/* ISINDEX, as browsers drew it: a rule, the prompt, a text field, and a rule, in a form
   (with ISINDEX's ACTION, else this page) whose field is named isindex, so it sends just
   the words typed */
static int isindex(Parser *p, const char *attrs, long attrs_len)
{
    static const char dflt[] = "This is a searchable index. Enter search keywords: ";
    char prompt[256];
    const char *v;
    long form, node, n;
    if (start_tag(p, TAG_HR, "", 0) || start_tag(p, TAG_FORM, attrs, attrs_len)) return -1;
    form = p->doc->nnodes - 1;
    v = html_attr(p->doc, NODE_AT(p->doc, form), "prompt");
    snprintf(prompt, sizeof prompt, "%s", v ? v : dflt);
    n = strlen(prompt);
    if ((node = add_node(p->doc, TAG_TEXT, form)) < 0 || add_text(p->doc, prompt, n)) return -1;
    NODE_AT(p->doc, node)->text = p->doc->text_len - n;   /* only once the text is there */
    NODE_AT(p->doc, node)->len = n;
    if (start_tag(p, TAG_INPUT, "name=isindex", 12)) return -1;
    end_tag(p, TAG_FORM);
    return start_tag(p, TAG_HR, "", 0);
}

/* A tag's attributes as name=value pairs: names lowercased, values decoded, each followed
   by a 0, and a 0 after them all, written to out. Without out, it finds how much room they
   need at most (each value as long as it is raw). How many bytes, or 0 if there are none. */
static long attr_pairs(const char *attrs, long attrs_len, char *out)
{
    long i = 0, n = 0;
    while (i < attrs_len) {
        long ns, ne, vs, ve, k;
        char q;
        while (i < attrs_len && (attrs[i] == ' ' || attrs[i] == '\t' || attrs[i] == '\n' || attrs[i] == '\r' || attrs[i] == '/')) i++;
        ns = i;
        while (i < attrs_len && attrs[i] != '=' && attrs[i] != ' ' && attrs[i] != '\t' && attrs[i] != '\n' && attrs[i] != '\r') i++;
        ne = i;
        if (ne == ns) { i++; continue; }
        while (i < attrs_len && (attrs[i] == ' ' || attrs[i] == '\n' || attrs[i] == '\r' || attrs[i] == '\t')) i++;
        vs = ve = i;
        if (i < attrs_len && attrs[i] == '=') {
            i++;
            while (i < attrs_len && (attrs[i] == ' ' || attrs[i] == '\n' || attrs[i] == '\r')) i++;
            q = (i < attrs_len && (attrs[i] == '"' || attrs[i] == '\'')) ? attrs[i++] : 0;
            vs = i;
            while (i < attrs_len && (q ? attrs[i] != q : attrs[i] != ' ' && attrs[i] != '\t' && attrs[i] != '\n' && attrs[i] != '\r')) i++;
            ve = i;
            if (q && i < attrs_len) i++;
        }
        if (!out) { n += (ne - ns) + (ve - vs) + 2; continue; }
        for (k = ns; k < ne; k++) out[n++] = attrs[k] >= 'A' && attrs[k] <= 'Z' ? attrs[k] + 32 : attrs[k];
        out[n++] = 0;
        n += decode(attrs + vs, ve - vs, out + n);
        out[n++] = 0;
    }
    if (!n) return 0;
    if (out) out[n] = 0;
    return n + 1;
}

/* A tag's attributes onto node. They never take more than twice their raw length and one
   more. Each pair takes a byte of name or more and the byte before it: a tag's attributes
   start with the space, tab, line break, or slash that ended its name, and the next pair
   starts after such a byte or after the quote that ended a value. It gives its name, its
   value (decoding only shortens it), and two 0s, which is no more than twice what it took,
   and a 0 ends them all. (ISINDEX's own "name=isindex" has no byte before it, but it's
   longer than two.) When the chunk being filled has that much room, they go straight
   there. Else a first pass finds just how much room they need, and they go where
   attr_room finds it. */
static int put_attrs(Parser *p, long node, const char *attrs, long attrs_len)
{
    Doc *d = p->doc;
    long need = 2 * attrs_len + 1, at, used;
    char *out;
    if ((d->attr_fill < 0 || need > ATTR_CHUNK - d->attr_used) && !(need = attr_pairs(attrs, attrs_len, NULL))) return 0;
    if (!(out = attr_room(d, need, &at))) return -1;
    if (!(used = attr_pairs(attrs, attrs_len, out))) return 0;     /* none after all: nothing was kept */
    if (d->attr_fill >= 0 && out == d->attrs[d->attr_fill] + d->attr_used) d->attr_used += used;
    else if (used < need) {
        /* a chunk of its own: what it didn't use goes back, which never moves it */
        char *q = realloc(out, used);
        if (q) d->attrs[at >> ATTR_SHIFT] = q;
    }
    NODE_AT(d, node)->attrs = at;
    return 0;
}

static int start_tag(Parser *p, int tag, const char *attrs, long attrs_len)
{
    long node;
    if (tag == TAG_HTML || tag == TAG_HEAD) return 0;  /* structure is implied */
    /* BODY's is too, but its attributes (the page's colors) go on the page's root, once */
    if (tag == TAG_BODY) return NODE_AT(p->doc, 0)->attrs < 0 && attrs_len > 0 ? put_attrs(p, 0, attrs, attrs_len) : 0;
    if (tag == TAG_ISINDEX) return isindex(p, attrs, attrs_len);
    if (ends_p(tag)) close_within(p, TAG_P, TAG_TD, TAG_TH);
    switch (tag) {
    case TAG_LI: close_within(p, TAG_LI, TAG_UL, TAG_OL); break;
    case TAG_DT: case TAG_DD: close_within(p, TAG_DT, TAG_DL, -1); close_within(p, TAG_DD, TAG_DL, -1); break;
    case TAG_TR: close_within(p, TAG_TD, TAG_TABLE, -1); close_within(p, TAG_TH, TAG_TABLE, -1);
                 close_within(p, TAG_TR, TAG_TABLE, -1); break;
    case TAG_TD: case TAG_TH: close_within(p, TAG_TD, TAG_TABLE, -1); close_within(p, TAG_TH, TAG_TABLE, -1); break;
    case TAG_OPTION: close_within(p, TAG_OPTION, TAG_SELECT, -1); break;
    case TAG_A: close_within(p, TAG_A, -1, -1); break;  /* anchors don't nest */
    }
    if ((node = add_node(p->doc, tag, current(p))) < 0) return -1;
    if (attrs_len > 0 && put_attrs(p, node, attrs, attrs_len)) return -1;
    if (!is_void(tag) && p->depth < 64) { p->tags[p->depth] = tag; p->stack[p->depth++] = node; }
    return 0;
}

static void end_tag(Parser *p, int tag)
{
    int i;
    if (tag == TAG_HTML || tag == TAG_HEAD || tag == TAG_BODY || is_void(tag)) return;
    if (tag == TAG_TD || tag == TAG_TH || tag == TAG_TR || tag == TAG_LI) {
        close_within(p, tag, TAG_TABLE, tag == TAG_LI ? TAG_UL : -1);
        return;
    }
    if ((i = open_index(p, tag)) > 0) close_to(p, i);
}

static int text(Parser *p, const char *s, long len)
{
    Doc *d = p->doc;
    long node, n;
    if (len <= 0) return 0;
    /* decoded straight onto the end of the page's text, as it never gets longer */
    if (d->text_len + len > d->cap_text) return -1;
    n = decode(s, len, d->text + d->text_len);
    if ((node = add_node(d, TAG_TEXT, current(p))) < 0) return -1;
    NODE_AT(d, node)->text = d->text_len;
    NODE_AT(d, node)->len = n;
    d->text_len += n;
    return 0;
}

/* Give back the room the text, the last chunk of nodes, and the chunk of attributes
   being filled didn't use, once the parse is over. Shrinking stays in place, so nothing
   moves or is copied. */
static void fit(Doc *d)
{
    void *q;
    long last = (d->nnodes - 1) >> NODE_SHIFT;
    if (d->text && (q = realloc(d->text, d->text_len + 1))) { d->text = q; d->cap_text = d->text_len; }
    if (d->nnodes & (NODE_CHUNK - 1) && (q = realloc(d->nodes[last], (d->nnodes & (NODE_CHUNK - 1)) * sizeof(Node)))) d->nodes[last] = q;
    if (d->attr_fill >= 0 && (q = realloc(d->attrs[d->attr_fill], d->attr_used))) d->attrs[d->attr_fill] = q;
}

static void set_title(Doc *d, const char *s, long len)
{
    char buf[256];
    long n, i, o = 0;
    int space = 1;
    if (len > 255) len = 255;
    n = decode(s, len, buf);
    for (i = 0; i < n && o < 127; i++) {
        char c = buf[i];
        if (c == ' ' || c == '\n' || c == '\r' || c == '\t') { if (!space) d->title[o++] = ' '; space = 1; }
        else { d->title[o++] = c; space = 0; }
    }
    while (o > 0 && d->title[o - 1] == ' ') o--;
    d->title[o] = 0;
}

/* Where what (upper case, starting with '<') starts in s[from..len), without case, or len */
static long find_ci(const char *s, long from, long len, const char *what)
{
    const char *p = s + from, *last = s + len - strlen(what), *w, *q;
    for (;; p++) {
        while (p <= last && *p != '<') p++;
        if (p > last) return len;
        for (q = p + 1, w = what + 1; *w && upper(*q) == *w; q++, w++) {}
        if (!*w) return p - s;
    }
}

/* Whether name[0..n) is what, an upper-case tag name, without case */
static int named(const char *name, long n, const char *what)
{
    long k;
    for (k = 0; k < n && what[k] && upper(name[k]) == what[k]; k++) {}
    return k == n && !what[k];
}

/* The most text a page can make, which is the room the parse makes for it at the start.
   This loop splits the page into tags and text just as html_parse_charset does: the same
   test for where a tag starts, the same ends for comments and for <! and <?, the same
   quotes inside a tag, and the same raw text after SCRIPT, STYLE, TITLE, TEXTAREA, IFRAME
   and NOFRAMES. It
   counts every byte of text between tags and all of a TEXTAREA's, and 255 for each
   ISINDEX. The parse adds text in two places only. text() takes a stretch of the page
   between tags, or a TEXTAREA's (less at most a line break), and decodes it into at most
   as many bytes: an entity of two or more bytes becomes one, a UTF-8 sequence becomes one
   or none, and any other byte stays one. isindex() adds its prompt, which snprintf holds
   to 255 bytes. Comments and SCRIPT, STYLE, and TITLE make no text. Each time text() asks
   for room, what came before it decoded to no more than it counted, so it never asks for
   more than this. tests/test_core.c (test_parse_room) checks it on the fixtures, on pages
   made to need the most, and on random pages. */
long html_text_bound(const char *src, long len)
{
    /* the bytes inside a tag that matter: its end, and quotes */
    static const unsigned char in_tag[256] = { ['>'] = 1, ['"'] = 1, ['\''] = 1 };
    const unsigned char *p = (const unsigned char *)src, *e = p + len, *t, *name;
    long n = 0;
    while (p < e) {
        int closing;
        unsigned char c1;
        long name_len;
        const char *end_with = NULL;
        int area = 0;
        for (t = p; t < e && *t != '<'; t++) {}
        n += t - p;
        if ((p = t) >= e) break;
        if (p + 1 >= e) { n++; break; }
        c1 = p[1];
        if (!((c1 | 32) >= 'a' && (c1 | 32) <= 'z') && c1 != '/' && c1 != '!' && c1 != '?') { n++; p++; continue; }
        if (c1 == '!' && p + 3 < e && p[2] == '-' && p[3] == '-') {
            for (t = p + 4; t + 2 < e && !(t[0] == '-' && t[1] == '-' && t[2] == '>'); t++) {}
            p = t + 2 < e ? t + 3 : e;
            continue;
        }
        if (c1 == '!' || c1 == '?') {
            for (t = p + 2; t < e && *t != '>'; t++) {}
            p = t < e ? t + 1 : e;
            continue;
        }
        closing = c1 == '/';
        name = t = p + 1 + closing;
        while (t < e && *t != '>' && *t != ' ' && *t != '\t' && *t != '\n' && *t != '\r' && *t != '/') t++;
        name_len = t - name;
        /* to the '>' that isn't in quotes: a quoted stretch is skipped whole */
        for (;;) {
            unsigned char q;
            while (t < e && !in_tag[*t]) t++;
            if (t >= e || *t == '>') break;
            for (q = *t++; t < e && *t != q; t++) {}
            if (t < e) t++;
        }
        p = t < e ? t + 1 : e;
        if (closing || name_len < 5 || name_len > 8) continue;
        if (named((const char *)name, name_len, "ISINDEX")) { n += 255; continue; }
        if (named((const char *)name, name_len, "SCRIPT")) end_with = "</SCRIPT";
        else if (named((const char *)name, name_len, "STYLE")) end_with = "</STYLE";
        else if (named((const char *)name, name_len, "TITLE")) end_with = "</TITLE";
        else if (named((const char *)name, name_len, "TEXTAREA")) { end_with = "</TEXTAREA"; area = 1; }
        else if (named((const char *)name, name_len, "IFRAME")) end_with = "</IFRAME";
        else if (named((const char *)name, name_len, "NOFRAMES")) end_with = "</NOFRAMES";
        if (!end_with) continue;
        t = (const unsigned char *)src + find_ci(src, (const char *)p - src, len, end_with);
        if (area) n += t - p;   /* a TEXTAREA's is text */
        while (t < e && *t != '>') t++;
        p = t < e ? t + 1 : e;
    }
    return n;
}

int html_parse(Doc *doc, const char *src, long len)
{
    return html_parse_charset(doc, src, len, 0);
}

__attribute__((optimize("O2"))) int html_parse_charset(Doc *doc, const char *src, long len, int charset)
{
    Parser p;
    long i = 0, text_start = 0;
    memset(doc, 0, sizeof *doc);
    doc->attr_fill = -1;
    memset(&p, 0, sizeof p);
    p.doc = doc;
    page_charset = charset == CHARSET_GUESS ? charset_sniff(src, len) : charset;
    doc->charset = page_charset;
    if (add_node(doc, TAG_HTML, -1) < 0) return -1;
    p.stack[0] = 0;
    p.tags[0] = TAG_HTML;
    p.depth = 1;
    /* room for the most text the page can make, at once (it's trimmed to fit after) */
    {
        long most = html_text_bound(src, len);
        if (!(doc->text = malloc(most + 1))) return -1;
        doc->cap_text = most;
    }

    while (i < len) {
        long j, name_start;
        int closing, tag;
        if (src[i] != '<') { i++; continue; }
        /* is this a tag? '<' then a letter, '/', '!' or '?' */
        if (i + 1 >= len) { i++; continue; }
        {
            char c1 = src[i + 1];
            int letter = (c1 | 32) >= 'a' && (c1 | 32) <= 'z';
            if (!letter && c1 != '/' && c1 != '!' && c1 != '?') { i++; continue; }
        }
        if (text(&p, src + text_start, i - text_start)) goto oom;
        if (src[i + 1] == '!' && i + 3 < len && src[i + 2] == '-' && src[i + 3] == '-') {
            j = i + 4;
            while (j + 2 < len && !(src[j] == '-' && src[j + 1] == '-' && src[j + 2] == '>')) j++;
            i = text_start = (j + 2 < len) ? j + 3 : len;
            continue;
        }
        if (src[i + 1] == '!' || src[i + 1] == '?') {
            j = i + 2;
            while (j < len && src[j] != '>') j++;
            i = text_start = j < len ? j + 1 : len;
            continue;
        }
        closing = src[i + 1] == '/';
        name_start = i + 1 + closing;
        j = name_start;
        while (j < len && src[j] != '>' && src[j] != ' ' && src[j] != '\t' && src[j] != '\n' && src[j] != '\r' && src[j] != '/') j++;
        tag = html_tag(src + name_start, (int)(j - name_start));
        {
            long attrs = j;
            char q = 0;
            while (j < len && (q || src[j] != '>')) {
                if (!q && (src[j] == '"' || src[j] == '\'')) q = src[j];
                else if (q && src[j] == q) q = 0;
                j++;
            }
            if (!closing && tag != TAG_UNKNOWN) {
                if (start_tag(&p, tag, src + attrs, j - attrs)) goto oom;
            } else if (closing && tag != TAG_UNKNOWN) {
                end_tag(&p, tag);
            }
        }
        i = text_start = j < len ? j + 1 : len;
        /* Raw text: SCRIPT and STYLE contents are skipped, TITLE's kept as the title, and
           a TEXTAREA's kept as its text (less the line break after the tag). IFRAME and
           NOFRAMES contents are skipped too, since they're only for browsers without frames.
           Parsed as markup, a P in them would close the paragraph around them and let the
           rest of their text out onto the page. */
        if (!closing && (tag == TAG_SCRIPT || tag == TAG_STYLE || tag == TAG_TITLE || tag == TAG_TEXTAREA ||
                         tag == TAG_IFRAME || tag == TAG_NOFRAMES)) {
            long end = find_ci(src, i, len, tag == TAG_SCRIPT ? "</SCRIPT" : tag == TAG_STYLE ? "</STYLE" :
                               tag == TAG_TITLE ? "</TITLE" : tag == TAG_TEXTAREA ? "</TEXTAREA" :
                               tag == TAG_IFRAME ? "</IFRAME" : "</NOFRAMES");
            if (tag == TAG_TITLE) set_title(doc, src + i, end - i);
            if (tag == TAG_TEXTAREA) {
                long from = i;
                if (from < end && src[from] == '\r') from++;
                if (from < end && src[from] == '\n') from++;
                if (text(&p, src + from, end - from)) goto oom;
            }
            end_tag(&p, tag);
            j = end;
            while (j < len && src[j] != '>') j++;
            i = text_start = j < len ? j + 1 : len;
        }
    }
    if (text(&p, src + text_start, len - text_start)) goto oom;
    fit(doc);
    return 0;
oom:
    fit(doc);   /* what was read so far is a whole page in itself */
    return -1;
}

void html_free(Doc *doc)
{
    long i;
    for (i = 0; i < (doc->nnodes + NODE_CHUNK - 1) >> NODE_SHIFT; i++) free(doc->nodes[i]);
    for (i = 0; i < doc->attr_chunks; i++) free(doc->attrs[i]);
    free(doc->nodes);
    free(doc->text);
    free(doc->attrs);
    memset(doc, 0, sizeof *doc);
}

const char *html_attr(const Doc *doc, const Node *n, const char *name)
{
    const char *a;
    if (n->attrs < 0) return NULL;
    a = ATTRS(doc, n->attrs);
    while (*a) {
        const char *v = a + strlen(a) + 1;
        if (!strcmp(a, name)) return v;
        a = v + strlen(v) + 1;
    }
    return NULL;
}

Node *html_node(const Doc *doc, long i) { return NODE_AT(doc, i); }

static int fold(int c) { return c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c; }

static int same_ci(const char *a, const char *b)
{
    while (*a && fold((unsigned char)*a) == fold((unsigned char)*b)) a++, b++;
    return !*a && !*b;
}

long html_accesskey(const Doc *doc, int key)
{
    long i, p;
    if (!(key = fold(key & 0xFF))) return -1;
    for (i = 0; i < doc->nnodes; i++) {
        const Node *n = NODE_AT(doc, i);
        const char *v;
        if (n->tag != TAG_A && n->tag != TAG_AREA && n->tag != TAG_INPUT && n->tag != TAG_SELECT && n->tag != TAG_TEXTAREA) continue;
        if (!(v = html_attr(doc, n, "accesskey")) || fold((unsigned char)*v) != key) continue;
        if (n->tag == TAG_A || n->tag == TAG_AREA) {
            if (!html_attr(doc, n, "href") || html_attr(doc, n, "nohref")) continue;
        } else if (html_attr(doc, n, "disabled") ||
                   (n->tag == TAG_INPUT && (v = html_attr(doc, n, "type")) && same_ci(v, "hidden"))) continue;
        /* Only a match pays for this walk up to the top */
        for (p = n->parent; p >= 0; p = NODE_AT(doc, p)->parent) {
            short t = NODE_AT(doc, p)->tag;
            if (t == TAG_HEAD || t == TAG_TITLE || t == TAG_SCRIPT || t == TAG_STYLE || t == TAG_NOFRAMES ||
                t == TAG_FRAMESET || t == TAG_IFRAME || (t == TAG_MAP && n->tag != TAG_AREA)) break;
        }
        if (p < 0) return i;
    }
    return -1;
}
