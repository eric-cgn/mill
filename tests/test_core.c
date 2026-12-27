/* Host tests for Mill's portable core, with fixed fake font metrics. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/core/auth.h"
#include "../src/core/httpauth.h"
#include "../src/core/charset.h"
#include "../src/core/cookie.h"
#include "../src/core/filetypes.h"
#include "../src/core/fmt.h"
#include "../src/core/fontsize.h"
#include "../src/core/form.h"
#include "../src/core/frameset.h"
#include "../src/core/html.h"
#include "../src/core/imagemap.h"
#include "../src/core/image.h"
#include "../src/core/inflate.h"
#include "../src/core/macenc.h"
#include "../src/core/pixels.h"
#include "../src/core/resume.h"
#include "../src/core/refresh.h"
#include "../src/core/layout.h"
#include "../src/core/update.h"
#include "../src/core/url.h"
#include "../src/core/fmt.h"

/* run.sh builds everything with malloc, calloc, and realloc renamed to these, so a test
   can make the core run out of memory: allocation number fail_at fails (counting from 0),
   and with fail_rest every one after it too, as a full heap would */
#undef malloc
#undef calloc
#undef realloc
void *malloc(size_t n);
void *calloc(size_t n, size_t size);
void *realloc(void *p, size_t n);
static long allocs, fail_at = -1;
static int fail_rest;
static int fails(void)
{
    long k = allocs++;
    return fail_at >= 0 && (k == fail_at || (fail_rest && k > fail_at));
}
void *t_malloc(size_t n) { return fails() ? NULL : malloc(n); }
void *t_calloc(size_t n, size_t size) { return fails() ? NULL : calloc(n, size); }
void *t_realloc(void *p, size_t n) { return fails() ? NULL : realloc(p, n); }

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); failures++; } } while (0)

static long fake_width(void *ctx, const MStyle *s, const char *t, long len) { (void)ctx; (void)t; return len * s->size / 2; }
static void fake_metrics(void *ctx, const MStyle *s, short *a, short *d, short *l) { (void)ctx; *a = s->size * 3 / 4; *d = s->size / 4; *l = 1; }
static Metrics M = { fake_width, fake_metrics, NULL, NULL, NULL, NULL, NULL, 0, 0, NULL, 0, 0, 0 };

static char *slurp(const char *path, long *len)
{
    FILE *f = fopen(path, "rb");
    char *b;
    if (!f) return NULL;
    fseek(f, 0, SEEK_END); *len = ftell(f); fseek(f, 0, SEEK_SET);
    b = malloc(*len + 1);
    if (fread(b, 1, *len, f) != (size_t)*len) { fclose(f); free(b); return NULL; }
    fclose(f);
    return b;
}

static void test_charset(void)
{
    CHECK(entity_to_mac("eacute", 6) == 0x8E);
    CHECK(entity_to_mac("#8217", 5) == 0xD5);
    CHECK(entity_to_mac("#x2014", 6) == 0xD1);
    CHECK(entity_to_mac("amp", 3) == '&');
    CHECK(entity_to_mac("bogus", 5) == 0);
    CHECK(latin1_to_mac(0xE9) == 0x8E);
    CHECK(latin1_to_mac('A') == 'A');
    CHECK(latin1_to_mac(0x93) == 0xD2 && latin1_to_mac(0x97) == 0xD1);  /* Windows-1252 quotes and dashes */
    CHECK(entity_to_mac("mdash", 5) == 0xD1 && entity_to_mac("hellip", 6) == 0xC9);
    CHECK(unicode_to_mac(0x142) == 'l' && unicode_to_mac(0x10D) == 'c');  /* l with stroke, c with caron */
    CHECK(unicode_to_mac(0xFB01) == 0xDE && unicode_to_mac(0x3C0) == 0xB9 && unicode_to_mac(0x200B) == 0);
    CHECK(unicode_to_mac(0x4E2D) == '?');
    {
        int c;
        long u;
        for (c = 0x80; c < 0x100; c++) CHECK(unicode_to_mac(mac_to_unicode((unsigned char)c)) == c);
        CHECK(utf8_char((const unsigned char *)"\xE2\x80\x94", 3, &u) == 3 && u == 0x2014);
        CHECK(utf8_char((const unsigned char *)"\xC0\xAF", 2, &u) == 0);       /* overlong */
        CHECK(utf8_char((const unsigned char *)"\xED\xA0\x80", 3, &u) == 0);  /* a surrogate */
        CHECK(utf8_char((const unsigned char *)"\xE2\x80", 2, &u) == 0);       /* cut short */
    }
    CHECK(charset_named("UTF-8", 5) == CHARSET_UTF8 && charset_named("iso-8859-1", 10) == CHARSET_LATIN1);
    CHECK(charset_named("shift_jis", 9) == CHARSET_GUESS);
    /* the character set a format's output type says (MillFormatParams.outType) */
    CHECK(charset_of_type("text/plain; charset=macintosh") == CHARSET_MAC);
    CHECK(charset_of_type("text/html;CHARSET=\"UTF-8\"") == CHARSET_UTF8);
    CHECK(charset_of_type("text/html; level=3; charset=iso-8859-1") == CHARSET_LATIN1);
    CHECK(charset_of_type("text/html") == CHARSET_GUESS && charset_of_type("") == CHARSET_GUESS && charset_of_type(NULL) == CHARSET_GUESS);
    CHECK(charset_of_type("text/plain; charset=") == CHARSET_GUESS && charset_of_type("text/plain; charset=koi8-r") == CHARSET_GUESS);
    CHECK(charset_sniff("caf\xC3\xA9", 5) == CHARSET_UTF8);
    CHECK(charset_sniff("caf\xE9", 4) == CHARSET_LATIN1);
    CHECK(charset_sniff("plain", 5) == CHARSET_LATIN1);
    CHECK(charset_sniff("<META HTTP-EQUIV=\"Content-Type\" CONTENT=\"text/html; charset=iso-8859-1\">caf\xC3\xA9", 76) == CHARSET_LATIN1);
    CHECK(charset_sniff("<meta charset=\"utf-8\">x", 24) == CHARSET_UTF8);
}

/* A UTF-8 page: its text in Mac Roman, and its forms answer in UTF-8 */
static void test_utf8(void)
{
    Doc d;
    Forms F;
    Submission sub;
    const char *html = "<TITLE>Caf\xC3\xA9 \xE2\x80\x94 \xC5\x81\xC3\xB3" "d\xC5\xBA</TITLE>"
                       "<FORM ACTION=/f><INPUT NAME=q VALUE=\"\xC3\xA9\xE2\x80\x99\"></FORM>";
    CHECK(html_parse(&d, html, strlen(html)) == 0);
    CHECK(d.charset == CHARSET_UTF8);
    CHECK(!strcmp(d.title, "Caf\x8E \xD1 L\x97" "dz"));  /* e acute, an em dash, and L and z without their marks */
    CHECK(forms_build(&F, &d) == 0);
    CHECK(forms_submit(&F, &d, F.fields[0].form, -1, 0, 0, &sub) == 0);
    if (strcmp(sub.data, "q=%C3%A9%E2%80%99")) { printf("FAIL utf-8 form data: %s\n", sub.data); failures++; }
    submission_free(&sub);
    forms_free(&F);
    html_free(&d);
}

/* DISABLED controls can't be changed and aren't sent */
static void test_disabled(void)
{
    Doc d;
    Forms F;
    Submission sub;
    const char *html = "<FORM ACTION=/f><INPUT NAME=a VALUE=1><INPUT NAME=b VALUE=2 DISABLED>"
                       "<INPUT TYPE=checkbox NAME=c VALUE=yes CHECKED DISABLED><INPUT TYPE=checkbox NAME=e VALUE=yes DISABLED></FORM>";
    CHECK(html_parse(&d, html, strlen(html)) == 0);
    CHECK(forms_build(&F, &d) == 0 && F.n == 4);
    CHECK(!F.fields[0].disabled && F.fields[1].disabled && F.fields[2].disabled);
    forms_click(&F, &d, 3);
    CHECK(!F.fields[3].checked);
    CHECK(forms_submit(&F, &d, F.fields[0].form, -1, 0, 0, &sub) == 0);
    if (strcmp(sub.data, "a=1")) { printf("FAIL disabled form data: %s\n", sub.data); failures++; }
    submission_free(&sub);
    forms_free(&F);
    html_free(&d);
}

static void test_parse(void)
{
    Doc d;
    const char *html = "<HTML><HEAD><TITLE> Caf&eacute;  News </TITLE><SCRIPT>if (a<b) x();</SCRIPT></HEAD>"
                       "<BODY><P>One<P>Two <A HREF=\"/a.html\" NAME=top>link</A><UL><LI>x<LI>y</UL></BODY></HTML>";
    long i, ps = 0, lis = 0, scripts_text = 0;
    CHECK(html_parse(&d, html, strlen(html)) == 0);
    CHECK(!strcmp(d.title, "Caf\x8E News"));
    for (i = 0; i < d.nnodes; i++) {
        if (NODE(&d, i)->tag == TAG_P) { ps++; CHECK(NODE(&d, NODE(&d, i)->parent)->tag != TAG_P); }
        if (NODE(&d, i)->tag == TAG_LI) lis++;
        if (NODE(&d, i)->tag == TAG_TEXT && memchr(d.text + NODE(&d, i)->text, '(', NODE(&d, i)->len)) scripts_text++;
        if (NODE(&d, i)->tag == TAG_A) CHECK(!strcmp(html_attr(&d, NODE(&d, i), "href"), "/a.html") && !strcmp(html_attr(&d, NODE(&d, i), "name"), "top"));
    }
    CHECK(ps == 2 && lis == 2 && scripts_text == 0);
    html_free(&d);
    /* a page made on a Mac keeps its Mac Roman letters; entities still work */
    CHECK(html_parse_charset(&d, "<TITLE>Caf\x8E &eacute;</TITLE>", 29, 1) == 0);
    CHECK(!strcmp(d.title, "Caf\x8E \x8E"));
    html_free(&d);
}

/* The parse makes room for the page's text once, at html_text_bound, and stops if the
   text would need more. Every fixture page, pages made to need the most for their length,
   and random pages, in each charset, parse whole and make no more text than that. */
static int parse_room_ok(const char *src, long len)
{
    static const int charsets[] = { CHARSET_GUESS, CHARSET_MAC, CHARSET_LATIN1, CHARSET_UTF8 };
    long bound = html_text_bound(src, len);
    int c, ok = 1;
    Doc d;
    for (c = 0; c < 4; c++) {
        if (html_parse_charset(&d, src, len, charsets[c]) || d.text_len > bound) ok = 0;
        html_free(&d);
    }
    return ok;
}

static void test_parse_room(void)
{
    static const char *const pages[] = {
        "tests/fixtures/colors.html", "tests/fixtures/front.html", "tests/fixtures/html32.html", "tests/fixtures/story.html",
        "tests/fixtures/tables-config.html", "tests/fixtures/tables-forum.html", "tests/fixtures/tables-nested.html",
        "tests/fixtures/tables-portal.html", "tests/fixtures/weather.html", "tests/fixtures/torture-nodes.html",
        "tests/fixtures/torture-attrs.html", "tests/fixtures/torture-edges.html",
    };
    static const char *const worst[] = {
        "<isindex>", "<ISINDEX PROMPT=\"&lt;&gt;\">x", "<a b c d e f g h>", "<a/b/c/d>", "<a b=\"\"c=\"\"d=''e>",
        "<a b= c= d=>", "<p =a = b>", "<a b=\"x>y\"c>", "<a b=\"unended", "<textarea>no end", "<title>x", "<<<<a<b<",
        "<!-- <a b=\" --><p c=\"x>y\">", "<a b=&amp;&lt;&#65;>", "<body a b><body c d>", "</a b c>", "<a\tb\nc\rd>", "<isindex a b c d><ISINDEX prompt=\"\">",
        "plain text and nothing else", "<", "a<", "a < b > c", "<1>2<", "<script>a<b \"</script>hello world",
        "<style>a<b '</style>more text here", "<title>a<b \"</title>the text after", "<textarea>x<y \"</textarea>more",
        "<textarea>\r\nall of this</textarea>", "<TEXTAREA>a</TEXTAREA b=\">\">c", "</script>text<script x='>'>s</SCRIPT>t",
        "<isindex prompt=\"" "0123456789012345678901234567890123456789012345678901234567890123456789012345678901234567890123456789"
        "0123456789012345678901234567890123456789012345678901234567890123456789012345678901234567890123456789"
        "0123456789012345678901234567890123456789012345678901234567890123456789012345678901234567890123456789\">",
        "<isindex><isindex><isindex><isindex><isindex><isindex>", "<scripts>x</scripts>y", "<!--x--y-->z<!-->w", "<!x>y<?z>w",
        "&amp;&lt;&gt;&eacute;\xC3\xA9\xE2\x80\x99", "<a href='x'\"y\">z", "<title>no end", "<script>no end",
        "<button>no end", "<button>a<b>b</b><img src=x><p>c</button>d", "<BUTTON x=\">\">a&amp;b</BUTTON>", "<button><textarea>x</textarea><isindex><script>y</button>z",
    };
    static const char *const pieces[] = {
        "<", ">", "/", "!", "?", "-", "--", "=", "\"", "'", " ", "\t", "\r\n", "a", "b", "p", "x", "&", ";", "&amp;", "&lt",
        "#", "\xC3\xA9", "\xE2\x80", "<script>", "</script>", "<style>", "</STYLE>", "<title>", "</title>", "<textarea>",
        "</textarea>", "<button>", "</button>", "<isindex>", "<ISINDEX prompt=", "<!--", "-->", "<a ", "<p>", "</a>", "<input ", "<br>",
    };
    static const char alphabet[] = "<<<>>/!?-=\"' \tabpIi&;#x";
    char page[400];
    unsigned long seed = 1;
    long i, k, len;
    int all = 1;
    for (i = 0; i < (long)(sizeof pages / sizeof pages[0]); i++) {
        char *src = slurp(pages[i], &len);
        CHECK(src != NULL);
        if (!src) continue;
        CHECK(parse_room_ok(src, len));
        free(src);
    }
    for (i = 0; i < (long)(sizeof worst / sizeof worst[0]); i++)
        if (!parse_room_ok(worst[i], strlen(worst[i]))) { printf("FAIL parse room: %s\n", worst[i]); failures++; }
    for (i = 0; i < 20000; i++) {
        len = 1 + i % 199;
        for (k = 0; k < len; k++) {
            seed = seed * 1103515245UL + 12345UL;
            page[k] = alphabet[(seed >> 16) % (sizeof alphabet - 1)];
        }
        if (!parse_room_ok(page, len)) all = 0;
    }
    /* pages made of pieces of tags, so the raw text tags and ISINDEX come up too */
    for (i = 0; i < 20000; i++) {
        long want = 1 + i % 60;
        len = 0;
        for (k = 0; k < want; k++) {
            const char *pc;
            long n;
            seed = seed * 1103515245UL + 12345UL;
            pc = pieces[(seed >> 16) % (sizeof pieces / sizeof pieces[0])];
            n = strlen(pc);
            if (len + n > (long)sizeof page) break;
            memcpy(page + len, pc, n);
            len += n;
        }
        if (!parse_room_ok(page, len)) all = 0;
    }
    CHECK(all);
}

/* Nodes and attributes go in chunks: many of them, attributes that fill a chunk to its
   end, and attributes too long for one, all read back as they were written */
static void test_parse_chunks(void)
{
    long n = 3000, i, len = 0, big = ATTR_CHUNK * 3;
    char *page = malloc(n * 40 + big + 100), v[16];
    Doc d;
    long tags = 0, ok = 1;
    CHECK(page != NULL);
    if (!page) return;
    for (i = 0; i < n; i++) {
        if (i == n / 2) {
            /* one tag whose value is longer than a chunk */
            len += sprintf(page + len, "<a href=\"");
            memset(page + len, 'x', big);
            len += big;
            len += sprintf(page + len, "\" name=big>t");
        }
        len += sprintf(page + len, "<a href=\"%ld\" NAME='n%ld'>t", i, i % 7);
    }
    CHECK(html_parse(&d, page, len) == 0);
    CHECK(d.nnodes > 2 * n && d.attr_chunks > 1);
    for (i = 0; i < d.nnodes; i++) {
        const char *h, *nm;
        if (NODE(&d, i)->tag != TAG_A) continue;
        h = html_attr(&d, NODE(&d, i), "href");
        nm = html_attr(&d, NODE(&d, i), "name");
        if (!h || !nm) { ok = 0; continue; }
        if (!strcmp(nm, "big")) { if ((long)strlen(h) != big || h[0] != 'x') ok = 0; continue; }
        sprintf(v, "%ld", tags);
        if (strcmp(h, v)) ok = 0;
        sprintf(v, "n%ld", tags % 7);
        if (strcmp(nm, v)) ok = 0;
        tags++;
    }
    CHECK(ok && tags == n);
    html_free(&d);
    free(page);
    /* pages whose nodes end just before, on, and just after the end of a chunk */
    {
        static const long counts[] = { 1, 2, 127, 128, 129, 255, 256, 257, 383, 384, 385, 1023, 1024, 1025 };
        char *p = malloc(1025 * 5);
        for (i = 0; p && i < (long)(sizeof counts / sizeof counts[0]); i++) {
            long k, len = 0;
            /* the root, then a text and a BR for each pair */
            for (k = 1; k < counts[i]; k++) len += sprintf(p + len, k % 2 ? "x" : "<BR>");
            CHECK(html_parse(&d, p, len) == 0 && d.nnodes == counts[i]);
            for (k = 1, ok = 1; k < d.nnodes; k++)
                if (NODE(&d, k)->tag != (k % 2 ? TAG_TEXT : TAG_BR) || NODE(&d, k)->parent != 0 ||
                    (k + 1 < d.nnodes && NODE(&d, k)->next != k + 1)) ok = 0;
            CHECK(ok && (d.nnodes < 2 || NODE(&d, 0)->last == d.nnodes - 1));
            html_free(&d);
        }
        free(p);
    }
}

static void test_layout(void)
{
    Doc d;
    Layout L;
    const char *html = "<H1>Title</H1><P>one two three four five six seven eight nine ten eleven twelve"
                       "<P>Read <A HREF=\"next.html\">more</A>.<PRE>a  b\nc</PRE><HR>";
    long i, links = 0;
    CHECK(html_parse(&d, html, strlen(html)) == 0);
    CHECK(layout_doc(&L, &d, &M, 120) == 0);
    for (i = 0; i < L.nruns; i++) {
        const Run *r = &L.runs[i];
        if (r->kind != RUN_RULE) CHECK(r->x >= 8 && r->x + r->width <= 120 - 8 + 40);  /* words wrap inside margins */
        if (r->link) links++;
    }
    CHECK(L.nlines >= 6);
    CHECK(L.nlinks == 1 && !strcmp(L.links[0], "next.html") && links == 1);
    CHECK(L.height > L.lines[L.nlines - 1].y);
    {
        /* the PRE keeps its two lines and its double space */
        int found = 0;
        for (i = 0; i < L.nruns; i++)
            if (L.runs[i].kind == RUN_TEXT && L.runs[i].len == 4 && !memcmp(d.text + L.runs[i].text, "a  b", 4)) found = 1;
        CHECK(found);
    }
    layout_free(&L);
    html_free(&d);
}

/* The run whose text starts with word, or NULL */
static const Run *find(const Layout *L, const Doc *d, const char *word)
{
    long i, n = strlen(word);
    for (i = 0; i < L->nruns; i++)
        if (L->runs[i].kind == RUN_TEXT && L->runs[i].len >= n && !memcmp(d->text + L->runs[i].text, word, n)) return &L->runs[i];
    return NULL;
}

static long run_y(const Layout *L, const Run *r)
{
    long i, k = r - L->runs;
    for (i = 0; i < L->nlines; i++) if (k >= L->lines[i].first && k < L->lines[i].first + L->lines[i].count) return L->lines[i].y;
    return -1;
}

/* A list right after a heading: every item's text starts at the list's margin */
static int progress_seen[3];   /* calls, last percent, out of order */
static int note_progress(void *ctx, int percent)
{
    (void)ctx;
    if (percent <= progress_seen[1] && progress_seen[0]) progress_seen[2]++;
    progress_seen[0]++;
    progress_seen[1] = percent;
    return 0;
}
static int stop_at_half(void *ctx, int percent) { (void)ctx; return percent >= 50; }

/* Progress goes up to near 100 in order; a nonzero return stops the layout */
static void test_progress(void)
{
    Doc d;
    Layout L;
    Metrics m = M;
    char html[4000];
    int i;
    html[0] = 0;
    for (i = 0; i < 100; i++) strcat(html, "<P>Lorem ipsum dolor sit amet.");
    CHECK(html_parse(&d, html, strlen(html)) == 0);
    m.progress = note_progress;
    CHECK(layout_doc(&L, &d, &m, 200) == 0);
    CHECK(progress_seen[0] > 10 && progress_seen[1] >= 90 && !progress_seen[2]);
    layout_free(&L);
    m.progress = stop_at_half;
    CHECK(layout_doc(&L, &d, &m, 200) == -2);
    layout_free(&L);
    html_free(&d);
}

/* A tab in PRE moves the pen to the next multiple of 8 spaces from the line's start; none is drawn */
static void test_pre_tabs(void)
{
    Doc d;
    Layout L;
    const char *html = "<PRE>a\tb\n12345678\tc\n\td</PRE>";
    long i, x_b = -1, x_c = -1, x_d = -1;
    CHECK(html_parse(&d, html, strlen(html)) == 0);
    CHECK(layout_doc(&L, &d, &M, 400) == 0);
    for (i = 0; i < L.nruns; i++) {
        const Run *r = &L.runs[i];
        if (r->kind != RUN_TEXT) continue;
        CHECK(!memchr(d.text + r->text, '\t', r->len));
        if (d.text[r->text] == 'b') x_b = r->x;
        if (d.text[r->text] == 'c') x_c = r->x;
        if (d.text[r->text] == 'd') x_d = r->x;
    }
    /* the fake font at 12 is 6 wide for a space: stops every 48 from the left margin, 8 */
    CHECK(x_b == 8 + 48);
    CHECK(x_c == 8 + 96);          /* "12345678" is 8 characters, 48 wide: the next stop is 96 */
    CHECK(x_d == 8 + 48);
    layout_free(&L);
    html_free(&d);
}

/* HTML sizes 1 to 7 are 9, 10, 12, 14, 18, 24, and 36 points, one to one, in PRE as elsewhere */
static void test_size_ladder(void)
{
    static const short pt[7] = { 9, 10, 12, 14, 18, 24, 36 };
    const char *html = "<FONT SIZE=1>a1</FONT><FONT SIZE=2>a2</FONT><FONT SIZE=3>a3</FONT><FONT SIZE=4>a4</FONT>"
                       "<FONT SIZE=5>a5</FONT><FONT SIZE=6>a6</FONT><FONT SIZE=7>a7</FONT>"
                       "<PRE><FONT SIZE=1>b1</FONT><FONT SIZE=2>b2</FONT><FONT SIZE=3>b3</FONT><FONT SIZE=4>b4</FONT>"
                       "<FONT SIZE=5>b5</FONT><FONT SIZE=6>b6</FONT><FONT SIZE=7>b7</FONT></PRE><PRE>b0</PRE>";
    Doc d;
    Layout L;
    const Run *a, *b;
    char w[3] = "a1";
    int k;
    CHECK(html_parse(&d, html, strlen(html)) == 0);
    CHECK(layout_doc(&L, &d, &M, 2000) == 0);
    for (k = 0; k < 7; k++) {
        w[0] = 'a'; w[1] = (char)('1' + k); a = find(&L, &d, w);
        w[0] = 'b'; b = find(&L, &d, w);
        CHECK(a && a->size == pt[k] && a->font == FONT_PROP);
        CHECK(b && b->size == pt[k] && b->font == FONT_FIXED);
    }
    b = find(&L, &d, "b0");
    CHECK(b && b->size == 12);                                  /* a bare PRE is size 3 */
    layout_free(&L);
    html_free(&d);
}

/* Zoom: sizes and distances scale by the same factor (the size ladder over 9), rounded */
static void test_zoom(void)
{
    Doc d;
    Layout L0, L2, L4;
    Metrics m = M;
    const char *html = "<P><FONT SIZE=1>nine</FONT> <FONT SIZE=7>big</FONT><PRE>pre</PRE><IMG SRC=a WIDTH=20 HEIGHT=10 BORDER=1 HSPACE=3>"
                       "<TABLE BORDER=2 CELLPADDING=3 CELLSPACING=1 WIDTH=200><TR><TD WIDTH=50>x</TABLE><UL><LI>item</UL>";
    long i;
    const Run *img0 = NULL, *img2 = NULL, *img4 = NULL;
    short nine0 = 0, nine2 = 0, nine4 = 0, big0 = 0, big4 = 0, pre0 = 0, pre4 = 0, x0 = 0, x2 = 0, x4 = 0;
    CHECK(html_parse(&d, html, strlen(html)) == 0);
    CHECK(layout_doc(&L0, &d, &m, 400) == 0);
    m.zoom = 18;
    CHECK(layout_doc(&L2, &d, &m, 400) == 0);
    m.zoom = 36;
    CHECK(layout_doc(&L4, &d, &m, 400) == 0);
    for (i = 0; i < L0.nruns; i++) {
        const Run *r = &L0.runs[i];
        if (r->kind == RUN_IMAGE) img0 = r;
        if (r->kind == RUN_TEXT && d.text[r->text] == 'n') { nine0 = r->size; x0 = r->x; }
        if (r->kind == RUN_TEXT && d.text[r->text] == 'b') big0 = r->size;
        if (r->kind == RUN_TEXT && d.text[r->text] == 'p') pre0 = r->size;
    }
    for (i = 0; i < L2.nruns; i++) {
        const Run *r = &L2.runs[i];
        if (r->kind == RUN_IMAGE) img2 = r;
        if (r->kind == RUN_TEXT && d.text[r->text] == 'n') { nine2 = r->size; x2 = r->x; }
    }
    for (i = 0; i < L4.nruns; i++) {
        const Run *r = &L4.runs[i];
        if (r->kind == RUN_IMAGE) img4 = r;
        if (r->kind == RUN_TEXT && d.text[r->text] == 'n') { nine4 = r->size; x4 = r->x; }
        if (r->kind == RUN_TEXT && d.text[r->text] == 'b') big4 = r->size;
        if (r->kind == RUN_TEXT && d.text[r->text] == 'p') pre4 = r->size;
    }
    CHECK(nine0 == 9 && nine2 == 18 && nine4 == 36);          /* HTML size 1: 9 points, times the factor */
    CHECK(big0 == 36 && big4 == 144);                          /* size 7 at step 6 is 144 */
    CHECK(pre0 == 12 && pre4 == 48);                          /* PRE is size 3 too */
    CHECK(x0 == 8 && x2 == 16 && x4 == 32);                   /* the page margin */
    CHECK(img0 && img2 && img4);
    if (img0 && img2 && img4) {                                /* width and height plus the border, scaled together */
        CHECK(img0->width == 22 && img0->size == 12);
        CHECK(img2->width == 44 && img2->size == 24);
        CHECK(img4->width == 88 && img4->size == 48);
    }
    CHECK(L2.height > L0.height && L4.height > L2.height);
    /* only the text: sizes scale, distances and images don't */
    layout_free(&L4);
    m.text_only = 1;
    CHECK(layout_doc(&L4, &d, &m, 400) == 0);
    img4 = NULL;
    for (i = 0; i < L4.nruns; i++) {
        const Run *r = &L4.runs[i];
        if (r->kind == RUN_IMAGE) img4 = r;
        if (r->kind == RUN_TEXT && d.text[r->text] == 'n') { nine4 = r->size; x4 = r->x; }
    }
    CHECK(nine4 == 36 && x4 == 8);
    CHECK(img4 && img4->width == 22 && img4->size == 12);
    layout_free(&L0); layout_free(&L2); layout_free(&L4);
    html_free(&d);
}

/* Zoomed out, below 9: sizes and distances shrink by the same factor, and text stops at 9 points */
static void test_zoom_out(void)
{
    Doc d;
    Layout L0, L5, L3;
    Metrics m = M;
    const char *html = "<H1>a</H1><H2>b</H2><H3>c</H3><P>xbody<P><FONT SIZE=1>nine</FONT><IMG SRC=a WIDTH=36 HEIGHT=18>";
    long i, k;
    const Layout *ls[3] = { &L0, &L5, &L3 };
    short h1[3] = { 0 }, h2[3] = { 0 }, h3[3] = { 0 }, nine[3] = { 0 }, body[3] = { 0 }, x[3] = { 0 }, iw[3] = { 0 }, ih[3] = { 0 };
    CHECK(html_parse(&d, html, strlen(html)) == 0);
    CHECK(layout_doc(&L0, &d, &m, 400) == 0);
    m.zoom = 5;
    CHECK(layout_doc(&L5, &d, &m, 400) == 0);
    m.zoom = 3;
    CHECK(layout_doc(&L3, &d, &m, 400) == 0);
    for (k = 0; k < 3; k++)
        for (i = 0; i < ls[k]->nruns; i++) {
            const Run *r = &ls[k]->runs[i];
            char ch = d.text[r->text];
            if (r->kind == RUN_IMAGE) { iw[k] = r->width; ih[k] = r->size; }
            if (r->kind != RUN_TEXT) continue;
            if (ch == 'a') h1[k] = r->size;
            if (ch == 'b') h2[k] = r->size;
            if (ch == 'c') h3[k] = r->size;
            if (ch == 'n') { nine[k] = r->size; x[k] = r->x; }
            if (ch == 'x') body[k] = r->size;
        }
    CHECK(h1[0] == 24 && h2[0] == 18 && h3[0] == 14 && body[0] == 12 && nine[0] == 9);
    CHECK(h1[1] == 13 && h2[1] == 10 && h3[1] == 9 && body[1] == 9 && nine[1] == 9);     /* 5/9, but not under 9 */
    CHECK(h1[2] == 9 && h2[2] == 9 && h3[2] == 9 && body[2] == 9 && nine[2] == 9);       /* a third: all at 9 */
    CHECK(x[0] == 8 && x[1] == 4 && x[2] == 3);                                          /* the page margin */
    CHECK(iw[0] == 36 && ih[0] == 18 && iw[1] == 20 && ih[1] == 10 && iw[2] == 12 && ih[2] == 6);
    CHECK(L5.height < L0.height && L3.height <= L5.height);
    layout_free(&L0); layout_free(&L5); layout_free(&L3);
    html_free(&d);
}

/* HR: SIZE, WIDTH (pixels or percent), ALIGN, NOSHADE; and a cell's HEIGHT as a row minimum; both scale with the zoom */
static void test_rule_and_cell_height(void)
{
    Doc d, t, u;
    Layout L, L2, A, B, C;
    Metrics m = M;
    const char *html = "<HR WIDTH=50% ALIGN=RIGHT SIZE=6 NOSHADE><HR WIDTH=100 SIZE=3><HR>";
    const char *tall = "<TABLE><TR><TD HEIGHT=60>x</TABLE>", *flat = "<TABLE><TR><TD>x</TABLE>";
    const Run *r[3];
    long i, n = 0;
    CHECK(html_parse(&d, html, strlen(html)) == 0);
    CHECK(layout_doc(&L, &d, &m, 400) == 0);
    for (i = 0; i < L.nruns && n < 3; i++) if (L.runs[i].kind == RUN_RULE) r[n++] = &L.runs[i];
    CHECK(n == 3);
    if (n == 3) {
        CHECK(r[0]->width == 192 && r[0]->x == 8 + 192 && r[0]->size == 6 && r[0]->face == 1);   /* half the line, at the right */
        CHECK(r[1]->width == 100 && r[1]->x == 8 + (384 - 100) / 2 && r[1]->size == 3 && r[1]->face == 0);   /* centered */
        CHECK(r[2]->width == 384 && r[2]->x == 8 && r[2]->size == 1);                                       /* the default */
    }
    m.zoom = 18;
    CHECK(layout_doc(&L2, &d, &m, 400) == 0);
    for (i = 0, n = 0; i < L2.nruns && n < 3; i++) if (L2.runs[i].kind == RUN_RULE) r[n++] = &L2.runs[i];
    if (n == 3) { CHECK(r[1]->width == 200 && r[1]->size == 6 && r[0]->size == 12); }
    CHECK(html_parse(&t, tall, strlen(tall)) == 0 && html_parse(&u, flat, strlen(flat)) == 0);
    m.zoom = 0;
    CHECK(layout_doc(&A, &t, &m, 400) == 0 && layout_doc(&B, &u, &m, 400) == 0);
    CHECK(A.height >= B.height + 40 && A.height >= 60);
    m.zoom = 18;
    CHECK(layout_doc(&C, &t, &m, 400) == 0);
    CHECK(C.height >= 120);
    layout_free(&L); layout_free(&L2); layout_free(&A); layout_free(&B); layout_free(&C);
    html_free(&d); html_free(&t); html_free(&u);
}

static int fake_font(void *ctx, const char *name) { (void)ctx; return !strcmp(name, "Palatino") ? 16 : !strcmp(name, "Geneva") ? 3 : -1; }

/* FACE: the first name the System has; none, and it's the proportional font; TT and PRE are the fixed font */
static void test_faces(void)
{
    Doc d;
    Layout L;
    Metrics m = M;
    const char *html = "<FONT FACE=\"Nope, Palatino\">a</FONT> <FONT FACE=\"Nope\">b</FONT> <FONT FACE=\"Geneva\">c</FONT> <TT>d</TT><PRE>e</PRE>";
    long i, found = 0;
    short fonts[5];
    m.font_by_name = fake_font;
    CHECK(html_parse(&d, html, strlen(html)) == 0);
    CHECK(layout_doc(&L, &d, &m, 400) == 0);
    for (i = 0; i < L.nruns && found < 5; i++)
        if (L.runs[i].kind == RUN_TEXT) fonts[found++] = L.runs[i].font;
    CHECK(found == 5 && fonts[0] == 16 && fonts[1] == FONT_PROP && fonts[2] == 3 && fonts[3] == FONT_FIXED && fonts[4] == FONT_FIXED);
    layout_free(&L);
    html_free(&d);
}

static void test_lists(void)
{
    Doc d;
    Layout L;
    const char *html = "<H3>Pages</H3><UL><LI><A HREF=\"a\">one</A>, x<LI><A HREF=\"b\">two</A>, y</UL>"
                       "<DL><DT>Key<DD>what</DL>";
    const Run *one, *two, *key, *what;
    CHECK(html_parse(&d, html, strlen(html)) == 0);
    CHECK(layout_doc(&L, &d, &M, 200) == 0);
    one = find(&L, &d, "one"); two = find(&L, &d, "two"); key = find(&L, &d, "Key"); what = find(&L, &d, "what");
    CHECK(one && two && one->x == two->x && one->x > 8);
    CHECK(key && what && what->x > key->x);
    layout_free(&L);
    html_free(&d);
}

/* A cell's set WIDTH holds when the table is short of room, so tables line up */
static void test_fixed_width(void)
{
    Doc d;
    Layout L;
    const char *html = "<TABLE WIDTH=100% BORDER=0 CELLSPACING=0 CELLPADDING=0><TR><TD WIDTH=110>Label</TD>"
                       "<TD>one two three four five six seven eight nine ten eleven twelve thirteen fourteen fifteen "
                       "sixteen seventeen eighteen nineteen twenty</TD></TR></TABLE>";
    const Run *one;
    CHECK(html_parse(&d, html, strlen(html)) == 0);
    CHECK(layout_doc(&L, &d, &M, 300) == 0);
    one = find(&L, &d, "one");
    if (one && one->x != 8 + 110) printf("fixed width: second column at %d, not %d\n", one->x, 8 + 110);
    CHECK(one && one->x == 8 + 110);
    layout_free(&L);
    html_free(&d);
}

static void test_floats(void)
{
    Doc d;
    Layout L;
    long i;
    const Run *img = NULL;
    long img_y = 0, img_h = 0;
    int beside = 0, below = 0, bad = 0;
    /* 6px a character at size 12: a 300px page */
    const char *html = "<P><IMG SRC=a.gif WIDTH=60 HEIGHT=40 ALIGN=LEFT HSPACE=4>one two three four five six seven "
                       "eight nine ten eleven twelve thirteen fourteen fifteen sixteen seventeen eighteen nineteen "
                       "twenty twentyone twentytwo twentythree twentyfour twentyfive twentysix twentyseven";
    CHECK(html_parse(&d, html, strlen(html)) == 0);
    CHECK(layout_doc(&L, &d, &M, 300) == 0);
    for (i = 0; i < L.nlines; i++) {
        const MLine *ln = &L.lines[i];
        if (ln->count == 1 && L.runs[ln->first].kind == RUN_IMAGE) { img = &L.runs[ln->first]; img_y = ln->y; img_h = ln->height; }
    }
    CHECK(img && img->x == 8 + 4);
    for (i = 0; img && i < L.nlines; i++) {
        const MLine *ln = &L.lines[i];
        const Run *r = &L.runs[ln->first];
        if (r->kind != RUN_TEXT) continue;
        if (ln->y < img_y + img_h) { beside++; if (r->x < img->x + img->width + 4) bad++; }
        else { below++; if (r->x != 8) bad++; }
    }
    if (bad || !beside || !below) printf("floats: %d beside, %d below, %d misplaced\n", beside, below, bad);
    CHECK(beside >= 2 && below >= 1 && !bad);
    layout_free(&L);
    html_free(&d);
    /* on the right, and BR CLEAR goes below */
    html = "<IMG SRC=a.gif WIDTH=60 HEIGHT=40 ALIGN=RIGHT>beside<BR CLEAR=right>after";
    CHECK(html_parse(&d, html, strlen(html)) == 0);
    CHECK(layout_doc(&L, &d, &M, 300) == 0);
    {
        const Run *beside_r = find(&L, &d, "beside"), *after = find(&L, &d, "after");
        CHECK(beside_r && after && run_y(&L, after) >= 8 + 40 && run_y(&L, beside_r) < 8 + 40);
        for (i = 0; i < L.nruns; i++) if (L.runs[i].kind == RUN_IMAGE) CHECK(L.runs[i].x + L.runs[i].width == 300 - 8);
    }
    layout_free(&L);
    html_free(&d);
}

/* The line a run is on, or NULL */
static const MLine *line_of(const Layout *L, const Run *r)
{
    long i, k = r - L->runs;
    for (i = 0; i < L->nlines; i++) if (k >= L->lines[i].first && k < L->lines[i].first + L->lines[i].count) return &L->lines[i];
    return NULL;
}

/* The page's first image, or NULL */
static const Run *first_image(const Layout *L)
{
    long i;
    for (i = 0; i < L->nruns; i++) if (L->runs[i].kind == RUN_IMAGE) return &L->runs[i];
    return NULL;
}

/* An inline image's VSPACE: ALIGN places the image with that much room above and below it,
   and its line grows to hold it. The text is 9 pixels above the baseline and 3 below, with 1
   of leading, and the image is 10 by 20. */
static void test_vspace(void)
{
    static const struct { const char *align; short font, ascent, height; } want[] = {
        { "", 23, 26, 30 },             /* the image's bottom 3 above the baseline */
        { " ALIGN=BOTTOM", 23, 26, 30 },
        { " ALIGN=TOP", 6, 9, 27 },      /* its top 3 below the text's top */
        { " ALIGN=TEXTTOP", 6, 9, 27 },
        { " ALIGN=MIDDLE", 14, 17, 27 }, /* centered where it was, with 3 above and below */
        { " ALIGN=ABSMIDDLE", 14, 17, 27 },
    };
    Doc d;
    Layout L;
    Metrics m = M;
    char html[160];
    int k;
    for (k = 0; k < (int)(sizeof want / sizeof want[0]); k++) {
        const Run *img, *x;
        const MLine *ln;
        sprintf(html, "<P>x<IMG SRC=a WIDTH=10 HEIGHT=20 VSPACE=3%s>y", want[k].align);
        CHECK(html_parse(&d, html, strlen(html)) == 0);
        CHECK(layout_doc(&L, &d, &M, 300) == 0);
        img = first_image(&L);
        x = find(&L, &d, "x");
        ln = img ? line_of(&L, img) : NULL;
        CHECK(img && x && ln && line_of(&L, x) == ln);
        if (img && ln && (img->font != want[k].font || ln->ascent != want[k].ascent || ln->height != want[k].height))
            printf("vspace%s: image %d above the baseline, line %d above and %d tall\n", want[k].align, img->font, ln->ascent, ln->height);
        CHECK(img && ln && img->font == want[k].font && ln->ascent == want[k].ascent && ln->height == want[k].height);
        CHECK(img && img->size == 20 && img->width == 10);      /* VSPACE doesn't change the image itself */
        layout_free(&L);
        html_free(&d);
    }
    /* Rows of icons with VSPACE=1, the way a listing writes them, have 2 pixels between them.
       The made-up font's pixel of leading adds one more. */
    strcpy(html, "<IMG SRC=a WIDTH=16 HEIGHT=16 ALIGN=TOP VSPACE=1> one<BR><IMG SRC=b WIDTH=16 HEIGHT=16 ALIGN=TOP VSPACE=1> two<BR>");
    CHECK(html_parse(&d, html, strlen(html)) == 0);
    CHECK(layout_doc(&L, &d, &M, 300) == 0);
    {
        const Run *one = find(&L, &d, "one"), *two = find(&L, &d, "two");
        const MLine *l1 = one ? line_of(&L, one) : NULL, *l2 = two ? line_of(&L, two) : NULL;
        CHECK(l1 && l2 && l1->count == 2 && l2->count == 2);
        if (l1 && l2) {
            const Run *i1 = &L.runs[l1->first], *i2 = &L.runs[l2->first];
            long top1 = l1->y + l1->ascent - i1->font, top2 = l2->y + l2->ascent - i2->font;
            CHECK(i1->kind == RUN_IMAGE && i2->kind == RUN_IMAGE);
            CHECK(top1 == l1->y + 1 && top2 - (top1 + 16) == 2 + 1);
        }
    }
    layout_free(&L);
    html_free(&d);
    /* zoom scales it like HSPACE, and a VSPACE out of range counts as none */
    m.zoom = 18;
    strcpy(html, "<P>x<IMG SRC=a WIDTH=10 HEIGHT=20 VSPACE=3>y");
    CHECK(html_parse(&d, html, strlen(html)) == 0);
    CHECK(layout_doc(&L, &d, &m, 300) == 0);
    {
        const Run *img = first_image(&L);
        const MLine *ln = img ? line_of(&L, img) : NULL;
        CHECK(img && ln && img->size == 40 && img->font == 46 && ln->ascent == 52);
    }
    layout_free(&L);
    html_free(&d);
    strcpy(html, "<P>x<IMG SRC=a WIDTH=10 HEIGHT=20 VSPACE=100>y");
    CHECK(html_parse(&d, html, strlen(html)) == 0);
    CHECK(layout_doc(&L, &d, &M, 300) == 0);
    {
        const Run *img = first_image(&L);
        const MLine *ln = img ? line_of(&L, img) : NULL;
        CHECK(img && ln && img->font == 20 && ln->ascent == 20 && ln->height == 24);
    }
    layout_free(&L);
    html_free(&d);
}

static void test_bgcolor(void)
{
    Doc d;
    Layout L;
    long i;
    int black = 0, white = 0;
    const Run *nav, *tan, *inner, *outer;
    const char *html =
        "<TABLE WIDTH=100% BORDER=0 CELLSPACING=0><TR><TD BGCOLOR=\"#003366\"><FONT COLOR=\"#FFFFFF\">"
        "<A HREF=/>Front</A> | News</FONT></TD></TR></TABLE>"
        "<TABLE><TR><TD BGCOLOR=\"#CCCC99\">Tan</TD></TR></TABLE>"
        "<TABLE BGCOLOR=navy><TR><TD>Outer<TABLE><TR><TD BGCOLOR=white>Inner</TD></TR></TABLE></TD></TR></TABLE>";
    CHECK(html_parse(&d, html, strlen(html)) == 0);
    CHECK(layout_doc(&L, &d, &M, 300) == 0);
    for (i = 0; i < L.nboxes; i++) { if (L.boxes[i].thick == 0) black++; if (L.boxes[i].thick == -1) white++; }
    nav = find(&L, &d, "Front"); tan = find(&L, &d, "Tan"); inner = find(&L, &d, "Inner"); outer = find(&L, &d, "Outer");
    CHECK(black == 2 && white == 1);                      /* the nav cell and the navy table's cell; the white cell in it */
    CHECK(nav && (nav->face & FACE_INVERSE) && (nav->face & FACE_UNDERLINE));
    CHECK(tan && !(tan->face & FACE_INVERSE));            /* light: black text, no fill */
    CHECK(outer && (outer->face & FACE_INVERSE) && inner && !(inner->face & FACE_INVERSE));
    layout_free(&L);
    html_free(&d);
}

static void test_tables(void)
{
    Doc d;
    Layout L;
    const Run *a, *b, *c, *e;
    /* two columns side by side; the fixed 570 shrinks to the 300 we have */
    const char *t1 = "<TABLE WIDTH=570 BORDER=1><TR><TD>alpha beta</TD><TD>gamma</TD></TR>"
                     "<TR><TD COLSPAN=2>delta spans both</TD></TR></TABLE><P>after";
    const char *t2 = "<TABLE><TR><TD ROWSPAN=2>tall one two three four five six seven</TD><TD>right1</TD></TR>"
                     "<TR><TD>right2</TD></TR></TABLE>";
    const char *t3 = "<TABLE><TR><TD>outer<TABLE><TR><TD>in1</TD><TD>in2</TD></TR></TABLE></TD><TD>side</TD></TR></TABLE>";
    long i;

    CHECK(html_parse(&d, t1, strlen(t1)) == 0);
    CHECK(layout_doc(&L, &d, &M, 300) == 0);
    a = find(&L, &d, "alpha"); b = find(&L, &d, "gamma"); c = find(&L, &d, "delta"); e = find(&L, &d, "after");
    CHECK(a && b && c && e);
    if (a && b && c && e) {
        CHECK(run_y(&L, a) == run_y(&L, b) && b->x > a->x + a->width);
        CHECK(run_y(&L, c) > run_y(&L, a));
        CHECK(run_y(&L, e) > run_y(&L, c));
    }
    for (i = 0; i < L.nruns; i++) CHECK(L.runs[i].x + L.runs[i].width <= 300);
    CHECK(L.nboxes == 4);  /* three cells and the table */
    for (i = 0; i < L.nboxes; i++) CHECK(L.boxes[i].x + L.boxes[i].w <= 300 - 8);
    for (i = 1; i < L.nlines; i++) CHECK(L.lines[i].y >= L.lines[i - 1].y);
    layout_free(&L);
    html_free(&d);

    CHECK(html_parse(&d, t2, strlen(t2)) == 0);
    CHECK(layout_doc(&L, &d, &M, 200) == 0);
    a = find(&L, &d, "tall"); b = find(&L, &d, "right1"); c = find(&L, &d, "right2");
    CHECK(a && b && c);
    if (a && b && c) {
        CHECK(b->x > a->x && c->x == b->x && run_y(&L, c) > run_y(&L, b));
    }
    layout_free(&L);
    html_free(&d);

    CHECK(html_parse(&d, t3, strlen(t3)) == 0);
    CHECK(layout_doc(&L, &d, &M, 400) == 0);
    a = find(&L, &d, "in1"); b = find(&L, &d, "in2"); c = find(&L, &d, "side");
    CHECK(a && b && c);
    if (a && b && c) CHECK(run_y(&L, a) == run_y(&L, b) && b->x > a->x && c->x > b->x);
    layout_free(&L);
    html_free(&d);
}

/* HTML 3.2 pieces of text, lists, images, and tables (tests/fixtures/html32.html shows them) */
static const Run *run_kind(const Layout *L, int kind, int nth)
{
    long i;
    for (i = 0; i < L->nruns; i++) if (L->runs[i].kind == kind && nth-- == 0) return &L->runs[i];
    return NULL;
}

static void test_html32(void)
{
    Doc d;
    Layout L;
    const Run *a, *b, *c;
    long i;
    char buf[20];
    const char *h;

    /* STRIKE and S strike through; SUB and SUP are smaller and offset, and the line grows by the offset */
    h = "<STRIKE>gone</STRIKE> plain <S>also</S> H<SUB>sub</SUB> x<SUP>sup</SUP>";
    CHECK(html_parse(&d, h, strlen(h)) == 0);
    CHECK(layout_doc(&L, &d, &M, 400) == 0);
    a = find(&L, &d, "gone"); b = find(&L, &d, "also"); c = find(&L, &d, "plain");
    CHECK(a && (a->face & FACE_STRIKE) && b && (b->face & FACE_STRIKE) && c && !(c->face & FACE_STRIKE));
    a = find(&L, &d, "sub"); b = find(&L, &d, "sup");
    CHECK(a && (a->face & FACE_SUB) && layout_shift(a->size, a->face) < 0 && a->size < c->size);
    CHECK(b && (b->face & FACE_SUP) && layout_shift(b->size, b->face) > 0 && b->size < c->size);
    CHECK(layout_shift(c->size, c->face) == 0 && L.nlines == 1);
    layout_free(&L);
    html_free(&d);

    /* BASEFONT is what FONT SIZE=+n and -n count from; absolute sizes don't move */
    h = "<FONT SIZE=+1>aa</FONT> <BASEFONT SIZE=5><FONT SIZE=+1>bb</FONT> <FONT SIZE=-1>cc</FONT> <FONT SIZE=2>dd</FONT>";
    CHECK(html_parse(&d, h, strlen(h)) == 0);
    CHECK(layout_doc(&L, &d, &M, 400) == 0);
    a = find(&L, &d, "aa"); b = find(&L, &d, "bb"); c = find(&L, &d, "cc");
    CHECK(a && b && c && a->size == 12 + 2 && b->size == 24 && c->size == 14);
    a = find(&L, &d, "dd");
    CHECK(a && a->size == 10);
    layout_free(&L);
    html_free(&d);

    /* list markers: OL TYPE, START, VALUE, and TYPE on an item; UL TYPE and LI TYPE drawn as shapes */
    h = "<OL TYPE=a START=2><LI>x<LI>x<LI VALUE=27>x<LI TYPE=I>x</OL><UL TYPE=square><LI>x<LI TYPE=circle>x<LI>x</UL><UL><LI>x</UL>";
    CHECK(html_parse(&d, h, strlen(h)) == 0);
    CHECK(layout_doc(&L, &d, &M, 400) == 0);
    {
        const char *want[] = { "b.", "c.", "aa.", "XXVIII." };
        for (i = 0; i < 4; i++) {
            a = run_kind(&L, RUN_GEN, (int)i);
            CHECK(a && a->len == (short)strlen(want[i]) && !strncmp(L.gen + a->text, want[i], a->len));
        }
        CHECK(run_kind(&L, RUN_MARK, 0) && run_kind(&L, RUN_MARK, 0)->face == MARK_SQUARE);
        CHECK(run_kind(&L, RUN_MARK, 1)->face == MARK_CIRCLE && run_kind(&L, RUN_MARK, 2)->face == MARK_CIRCLE);
        CHECK(run_kind(&L, RUN_MARK, 3)->face == MARK_DISC);
    }
    layout_free(&L);
    html_free(&d);
    (void)buf;

    /* a Roman numeral list is indented more, for the wider markers */
    h = "<OL TYPE=a><LI>aa</OL><OL TYPE=i><LI>bb</OL><OL TYPE=I START=7><LI>cc<LI VALUE=14>dd</OL>";
    CHECK(html_parse(&d, h, strlen(h)) == 0);
    CHECK(layout_doc(&L, &d, &M, 400) == 0);
    a = find(&L, &d, "aa"); b = find(&L, &d, "bb"); c = find(&L, &d, "cc");
    CHECK(a && b && c && b->x > a->x && c->x == b->x);
    a = find(&L, &d, "dd");
    CHECK(a && a->x == c->x);
    layout_free(&L);
    html_free(&d);

    /* COMPACT: no gaps around a list; DL COMPACT sets a definition beside a term that fits the indent */
    {
        const char *plain = "x<UL><LI>one</UL>y", *compact = "x<UL COMPACT><LI>one</UL>y";
        long yp, yc;
        CHECK(html_parse(&d, plain, strlen(plain)) == 0);
        CHECK(layout_doc(&L, &d, &M, 400) == 0);
        yp = run_y(&L, find(&L, &d, "y"));
        layout_free(&L); html_free(&d);
        CHECK(html_parse(&d, compact, strlen(compact)) == 0);
        CHECK(layout_doc(&L, &d, &M, 400) == 0);
        yc = run_y(&L, find(&L, &d, "y"));
        CHECK(yc < yp);
        layout_free(&L); html_free(&d);
        h = "<DL COMPACT><DT>k<DD>beside<DT>a long term here<DD>below</DL>";
        CHECK(html_parse(&d, h, strlen(h)) == 0);
        CHECK(layout_doc(&L, &d, &M, 400) == 0);
        a = find(&L, &d, "k"); b = find(&L, &d, "beside"); c = find(&L, &d, "below");
        CHECK(a && b && c && run_y(&L, a) == run_y(&L, b) && b->x > a->x + a->width);
        CHECK(run_y(&L, c) > run_y(&L, b) && c->x == b->x);
        layout_free(&L); html_free(&d);
    }

    /* IMG ALIGN: bottom sits on the baseline, middle is centered on the text, top hangs from the line's top */
    h = "<IMG SRC=a WIDTH=20 HEIGHT=20>x <IMG SRC=a WIDTH=20 HEIGHT=20 ALIGN=middle>y <IMG SRC=a WIDTH=20 HEIGHT=20 ALIGN=top>z";
    CHECK(html_parse(&d, h, strlen(h)) == 0);
    CHECK(layout_doc(&L, &d, &M, 400) == 0);
    a = run_kind(&L, RUN_IMAGE, 0); b = run_kind(&L, RUN_IMAGE, 1); c = run_kind(&L, RUN_IMAGE, 2);
    CHECK(a && b && c && a->font == 20 && b->font < a->font && b->font > c->font && c->font > 0);
    layout_free(&L);
    html_free(&d);

    /* CAPTION: on top unless ALIGN=BOTTOM */
    h = "<TABLE><CAPTION>cap</CAPTION><TR><TD>cell</TD></TR></TABLE>";
    CHECK(html_parse(&d, h, strlen(h)) == 0);
    CHECK(layout_doc(&L, &d, &M, 400) == 0);
    CHECK(run_y(&L, find(&L, &d, "cap")) < run_y(&L, find(&L, &d, "cell")));
    layout_free(&L); html_free(&d);
    h = "<TABLE><CAPTION ALIGN=bottom>cap</CAPTION><TR><TD>cell</TD></TR></TABLE>after";
    CHECK(html_parse(&d, h, strlen(h)) == 0);
    CHECK(layout_doc(&L, &d, &M, 400) == 0);
    CHECK(run_y(&L, find(&L, &d, "cap")) > run_y(&L, find(&L, &d, "cell")));
    CHECK(run_y(&L, find(&L, &d, "after")) > run_y(&L, find(&L, &d, "cap")));
    layout_free(&L); html_free(&d);

    /* TR ALIGN and VALIGN are the cells' defaults, and a cell's own win */
    h = "<TABLE WIDTH=300><TR ALIGN=right VALIGN=top><TD>tall<BR>tall<BR>tall<TD>rr<TD ALIGN=left VALIGN=bottom>ll</TR>"
        "<TR><TD>base<TD>mid</TR></TABLE>";
    CHECK(html_parse(&d, h, strlen(h)) == 0);
    CHECK(layout_doc(&L, &d, &M, 400) == 0);
    {
        const Run *rr = find(&L, &d, "rr"), *ll = find(&L, &d, "ll"), *t = find(&L, &d, "tall");
        CHECK(rr && ll && t);
        if (rr && ll && t) {
            CHECK(run_y(&L, rr) == run_y(&L, t));                /* row VALIGN=top */
            CHECK(run_y(&L, ll) > run_y(&L, rr));                /* cell VALIGN=bottom */
            CHECK(rr->x + rr->width > ll->x - 12 && ll->x > rr->x);  /* ALIGN=right puts rr at its cell's right edge, ll at its left */
        }
    }
    layout_free(&L); html_free(&d);

    /* every Latin-1 entity of 3.2 decodes to a Mac Roman character */
    for (i = 0; i < 96; i++) {
        char name[16];
        int n = snprintf(name, sizeof name, "&#%ld;", 160 + i);
        CHECK(n > 0 && entity_to_mac(name + 1, n - 2) != 0);
    }
    h = "&amp;&lt;&gt;&quot;&nbsp;&copy;&reg;&eacute;&szlig;&yuml;&THORN;";
    CHECK(html_parse(&d, h, strlen(h)) == 0);
    {
        const char *txt = NULL;
        for (i = 0; i < d.nnodes; i++) if (NODE(&d, i)->tag == TAG_TEXT) { txt = d.text + NODE(&d, i)->text; break; }
        CHECK(txt && !strncmp(txt, "&<>\"", 4) && (unsigned char)txt[4] == 0xCA && (unsigned char)txt[5] == 0xA9 &&
              (unsigned char)txt[6] == 0xA8 && (unsigned char)txt[7] == 0x8E && (unsigned char)txt[8] == 0xA7 &&
              (unsigned char)txt[9] == 0xD8 && NODE(&d, i)->len == 11);
    }
    html_free(&d);
}

/* Write a 1-bit bitmap as a PBM, for looking at */
static void save_pbm(const Image *b, const char *path)
{
    FILE *f = fopen(path, "wb");
    short y;
    if (!f) return;
    fprintf(f, "P4\n%d %d\n", b->w, b->h);
    for (y = 0; y < b->h; y++) fwrite(*b->bits_h + (long)y * b->row_bytes, 1, (b->w + 7) / 8, f);
    fclose(f);
}

/* The streaming decoders (pixels.h) fed a few bytes at a time, into Mill's canvas: what
   Mill's format Plug-Ins do, piece by piece */
typedef struct { short w, h, sw, sh; ImageCanvas *c; int photo, starts, kind; } TestImage;

static int piece = 7;   /* bytes fed at a time */
static int want_rgb;    /* the sink asks for RGB, as Mill's color stage does, not grays */

static int ti_start(void *ref, short w, short h, int photo, short *dw, short *dh, int *kind)
{
    TestImage *t = ref;
    int err;
    *kind = want_rgb ? PIX_RGB : PIX_GRAY;
    t->starts++;
    if (t->c) return -1;    /* once only */
    t->photo = photo;
    t->sw = w; t->sh = h;
    if ((t->w <= 0 || t->h <= 0) && image_fit(w, h, t->w, t->h, &t->w, &t->h)) return -1;
    err = canvas_new(&t->c, t->w, t->h, w, h);
    *dw = t->w; *dh = t->h;
    return err;
}
static int ti_scale(void *ref, short w, short h)
{
    TestImage *t = ref;
    return t->c ? canvas_source(t->c, w, h) : -1;
}
static void ti_rows(void *ref, short x, short y, short w, short h, int kind, const unsigned char *px, const unsigned char *opaque)
{
    TestImage *t = ref;
    t->kind |= 1 << kind;   /* which kinds came */
    if (t->c) canvas_rect(t->c, x, y, w, h, (short)kind, px, opaque);
}
static int last_kinds;  /* the kinds image_decode's last image came in, a bit for each */

/* 0, -1 (not an image, or stopped), or IMAGE_NO_MEMORY; w or h 0: its own size */
static int image_decode(const unsigned char *d, long len, short w, short h, Image *out,
                        int (*progress)(void *, int), void *ref)
{
    TestImage t;
    ImageSink s;
    void *dec;
    void *(*begin)(const ImageSink *);
    int (*data)(void *, const unsigned char *, long);
    void (*end)(void *);
    long pos = 0;
    int r = 0;
    memset(out, 0, sizeof *out);
    memset(&t, 0, sizeof t);
    t.w = w; t.h = h;
    s.ref = &t; s.start = ti_start; s.scale = ti_scale; s.rows = ti_rows;
    if (len >= 4 && !memcmp(d, "GIF8", 4)) { begin = gif_begin; data = gif_data; end = gif_end; }
    else if (len >= 2 && d[0] == 0xFF && d[1] == 0xD8) { begin = jpeg_begin; data = jpeg_data; end = jpeg_end; }
    else return -1;
    if (!(dec = begin(&s))) return IMAGE_NO_MEMORY;
    while (pos < len && r == 0) {
        long n = len - pos < piece ? len - pos : piece;
        r = data(dec, d + pos, n);
        pos += n;
        if (progress && progress(ref, (int)(pos * 100 / len))) { r = -3; break; }
    }
    if (r == 0) r = data(dec, d + pos, 0);
    end(dec);
    last_kinds = t.kind;
    if (t.starts > 1) r = -1;
    if (r == -3 || r == -1 || !t.c) { canvas_free(t.c); return r == -2 ? IMAGE_NO_MEMORY : -1; }
    if (r < 0 && r != -2) r = -1;
    if (r == -2 || r == IMAGE_NO_MEMORY) { canvas_free(t.c); return IMAGE_NO_MEMORY; }
    r = canvas_finish(t.c, t.photo, out);
    canvas_free(t.c);
    if (r) image_free(out);
    return r;
}

/* An image's own size, from its decoder */
static int dims_start(void *ref, short w, short h, int photo, short *dw, short *dh, int *kind)
{
    short *d = ref;
    (void)photo;
    d[0] = *dw = w; d[1] = *dh = h;
    *kind = PIX_RGB;
    return 9;
}
static int image_dims(const unsigned char *d, long len, short *w, short *h)
{
    short got[2] = { 0, 0 };
    ImageSink s;
    void *dec;
    int r;
    s.ref = got; s.start = dims_start; s.scale = ti_scale; s.rows = ti_rows;
    if (len >= 4 && !memcmp(d, "GIF8", 4)) { dec = gif_begin(&s); r = gif_data(dec, d, len); gif_end(dec); }
    else if (len >= 2 && d[0] == 0xFF && d[1] == 0xD8) { dec = jpeg_begin(&s); r = jpeg_data(dec, d, len); jpeg_end(dec); }
    else return -1;
    if (r != 9) return -1;
    *w = got[0]; *h = got[1];
    return 0;
}

typedef struct { unsigned char *buf; long len; } Collected;
static int gz_collect(void *ref, const unsigned char *p, long n)
{
    Collected *c = ref;
    c->buf = realloc(c->buf, c->len + n);
    memcpy(c->buf + c->len, p, n);
    c->len += n;
    return 0;
}

/* Memory from one block, as Mill's GzBegin takes it (mac_plugin.c) */
typedef struct { unsigned char *p; long used, size; } Carve;
static void *carve(void *ref, long n)
{
    Carve *c = ref;
    void *q;
    n = (n + 3) & ~3L;
    if (c->used + n > c->size) return NULL;
    q = c->p + c->used;
    c->used += n;
    return q;
}
static void carve_keep(void *ref, void *p) { (void)ref; (void)p; }

static void test_inflate(void)
{
    static const char *const files[][2] = {
        { "inflate-9.txt.gz", "inflate.txt" }, { "inflate-0.txt.gz", NULL }, { "inflate-short.txt.gz", "inflate-short.txt" }
    };
    static const int pieces[] = { 1, 3, 1000, 100000 };
    unsigned k, m;
    for (k = 0; k < sizeof files / sizeof files[0]; k++) {
        char path[200];
        long gzlen, want_len, pos;
        unsigned char *gz, *want;
        snprintf(path, sizeof path, "tests/fixtures/%s", files[k][0]);
        gz = (unsigned char *)slurp(path, &gzlen);
        snprintf(path, sizeof path, "tests/fixtures/%s", files[k][1] ? files[k][1] : "inflate.txt");
        want = (unsigned char *)slurp(path, &want_len);
        if (!files[k][1]) want_len = 5000;
        CHECK(gz && want);
        if (!gz || !want) continue;
        for (m = 0; m < sizeof pieces / sizeof pieces[0]; m++) {
            Collected c = { NULL, 0 };
            void *d = gz_begin(gz_collect, &c);
            int r = 0;
            for (pos = 0; pos < gzlen && r == 0; pos += pieces[m])
                r = gz_data(d, gz + pos, gzlen - pos < pieces[m] ? gzlen - pos : pieces[m]);
            gz_end(d);
            CHECK(r == 1 && c.len == want_len && !memcmp(c.buf, want, want_len));
            free(c.buf);
        }
        free(gz);
        free(want);
    }
    {
        Collected c = { NULL, 0 };
        void *d = gz_begin(gz_collect, &c);
        CHECK(gz_data(d, (const unsigned char *)"not gzip", 8) == -1);
        gz_end(d);
        free(c.buf);
    }
    {
        /* A Plug-In's inflate (the host's GzBegin): all of it in the caller's kMillGzMem
           (36864) bytes, after Mill's own few at the start (64 here, for a host's pointers) */
        static unsigned char block[36864];
        Carve cv;
        GzMem mem;
        Collected c = { NULL, 0 };
        long gzlen, want_len;
        unsigned char *gz = (unsigned char *)slurp("tests/fixtures/inflate-9.txt.gz", &gzlen);
        unsigned char *want = (unsigned char *)slurp("tests/fixtures/inflate.txt", &want_len);
        void *d;
        CHECK(64 + gz_size() + 4 <= (long)sizeof block);
        cv.p = block;
        cv.used = 64;
        cv.size = sizeof block;
        mem.ref = &cv;
        mem.alloc = carve;
        mem.release = carve_keep;
        CHECK((d = gz_begin_with(&mem, 0, gz_collect, &c)) != NULL);
        if (d && gz && want) {
            CHECK(gz_data(d, gz, gzlen) == 1 && c.len == want_len && !memcmp(c.buf, want, want_len));
            gz_end(d);
        }
        free(c.buf);
        free(gz);
        free(want);
    }
}

/* Decoding progress: counts reports, and stops once past stop_at percent */
static int reports, last_pct, stop_at;
static int count_progress(void *ref, int pct)
{
    (void)ref;
    CHECK(pct >= last_pct && pct <= 100);
    last_pct = pct;
    reports++;
    return pct > stop_at;
}

static void test_image(const char *name, short want_w, short want_h, short w, short h)
{
    char path[200];
    long len, i, black = 0;
    unsigned char *src;
    short nw, nh;
    Image b;
    snprintf(path, sizeof path, "tests/fixtures/%s", name);
    if (!(src = (unsigned char *)slurp(path, &len))) { printf("skip %s\n", name); return; }
    CHECK(image_dims(src, len, &nw, &nh) == 0 && nw == want_w && nh == want_h);
    reports = last_pct = 0; stop_at = 100;
    CHECK(image_decode(src, len, w, h, &b, count_progress, NULL) == 0);
    CHECK(reports > 0);
    if (b.bits_h) {
        CHECK(b.w == w && b.h == h && b.row_bytes % 2 == 0);
        for (i = 0; i < (long)b.row_bytes * h; i++) { unsigned char v = (*b.bits_h)[i]; while (v) { black += v & 1; v >>= 1; } }
        printf("%-14s %dx%d -> %dx%d, %ld%% black\n", name, nw, nh, w, h, black * 100 / ((long)w * h));
        CHECK(black > 0 && black < (long)w * h);
        snprintf(path, sizeof path, "/tmp/out-%s-%dx%d.pbm", name, w, h);
        save_pbm(&b, path);
        {
            /* the same however the data comes: a byte at a time, or all at once */
            int sizes[2] = { 1, 1 << 20 }, k;
            for (k = 0; k < 2; k++) {
                Image c;
                piece = sizes[k];
                CHECK(image_decode(src, len, w, h, &c, NULL, NULL) == 0 && c.bits_h &&
                      !memcmp(*c.bits_h, *b.bits_h, (long)b.row_bytes * h) && !c.mask_h == !b.mask_h);
                CHECK(last_kinds == 1 << PIX_GRAY);     /* grays, as the sink asked */
                image_free(&c);
            }
            piece = 7;
            /* RGB made into grays by the canvas: for a GIF, the same as the grays it looks
               up itself; for a JPEG, its Y and the gray of its RGB differ only in rounding */
            {
                Image c;
                long cb = 0;
                want_rgb = 1;
                CHECK(image_decode(src, len, w, h, &c, NULL, NULL) == 0 && c.bits_h && !c.mask_h == !b.mask_h);
                CHECK(last_kinds == 1 << PIX_RGB || (src[0] != 'G' && last_kinds == 1 << PIX_GRAY));
                if (c.bits_h && src[0] == 'G')
                    CHECK(!memcmp(*c.bits_h, *b.bits_h, (long)b.row_bytes * h) &&
                          (!b.mask_h || !memcmp(*c.mask_h, *b.mask_h, (long)b.row_bytes * h)));
                else if (c.bits_h) {
                    for (i = 0; i < (long)c.row_bytes * h; i++) { unsigned char v = (*c.bits_h)[i]; while (v) { cb += v & 1; v >>= 1; } }
                    CHECK(labs(cb - black) * 50 <= black);
                }
                image_free(&c);
                want_rgb = 0;
            }
        }
        image_free(&b);
    }
    CHECK(image_decode((const unsigned char *)"GIF89a", 6, 10, 10, &b, NULL, NULL) == -1);
    /* stopping partway gives nothing */
    if (len > 4096) {
        reports = last_pct = 0; stop_at = 10;
        CHECK(image_decode(src, len, w, h, &b, count_progress, NULL) == -1 && !b.bits_h);
    }
    free(src);
}

static void test_forms(void)
{
    Doc d;
    Forms F;
    Submission sub;
    Layout L;
    long i, q, r1, r2, text, area, sel, go;
    const char *html =
        "<FORM ACTION=\"/search\">"
        "<INPUT NAME=q VALUE=\"caf&eacute; au lait\"><INPUT TYPE=hidden NAME=lang VALUE=en>"
        "<INPUT TYPE=radio NAME=r VALUE=a CHECKED><INPUT TYPE=radio NAME=r VALUE=b>"
        "<INPUT TYPE=radio NAME=other VALUE=z CHECKED>"
        "<INPUT TYPE=checkbox NAME=c><SELECT NAME=s><OPTION>One<OPTION VALUE=2 SELECTED>Two</SELECT>"
        "<TEXTAREA NAME=t>line <B>one</B>\nline two</TEXTAREA><INPUT TYPE=submit NAME=go VALUE=Go></FORM>"
        "<FORM METHOD=post ENCTYPE=\"multipart/form-data\"><INPUT TYPE=file NAME=f><INPUT NAME=n VALUE=x></FORM>";
    CHECK(html_parse(&d, html, strlen(html)) == 0);
    CHECK(forms_build(&F, &d) == 0);
    CHECK(F.n == 11);
    CHECK(!forms_changed(&F, &d));
    q = r1 = r2 = text = area = sel = go = -1;
    for (i = 0; i < F.n; i++) {
        Field *f = &F.fields[i];
        if (f->type == FIELD_TEXT && forms_name(&d, f) && !strcmp(forms_name(&d, f), "q")) text = i;
        if (f->type == FIELD_RADIO && forms_name(&d, f) && !strcmp(forms_name(&d, f), "r")) { if (r1 < 0) r1 = i; else r2 = i; }
        if (f->type == FIELD_TEXTAREA) area = i;
        if (f->type == FIELD_SELECT) sel = i;
        if (f->type == FIELD_SUBMIT) go = i;
    }
    CHECK(text >= 0 && r1 >= 0 && r2 >= 0 && area >= 0 && sel >= 0 && go >= 0);
    if (area >= 0) CHECK(!strcmp(F.fields[area].value, "line <B>one</B>\rline two"));   /* a Mac line break, for TextEdit */
    if (sel >= 0) CHECK(F.fields[sel].noptions == 2 && !F.fields[sel].selected[0] && F.fields[sel].selected[1]);
    CHECK(forms_find(&F, F.fields[3].node) == 3);

    /* radio buttons switch within their name only */
    forms_click(&F, &d, r2);
    CHECK(!F.fields[r1].checked && F.fields[r2].checked && F.fields[4].checked);
    CHECK(forms_changed(&F, &d));
    forms_set_value(&F.fields[text], "M\x8Ell\xD5s & co\rnext");  /* Mac Roman, a curly quote, a CR */
    CHECK(forms_submit(&F, &d, F.fields[text].form, go, 0, 0, &sub) == 0);
    CHECK(!sub.post && !strcmp(sub.action, "/search"));
    if (strcmp(sub.data, "q=M%E9ll%27s+%26+co%0D%0Anext&lang=en&r=b&other=z&s=2&t=line+%3CB%3Eone%3C%2FB%3E%0D%0Aline+two&go=Go"))
        { printf("FAIL form data: %s\n", sub.data); failures++; }
    submission_free(&sub);
    forms_reset(&F, &d, F.fields[text].form);
    CHECK(F.fields[r1].checked && !F.fields[r2].checked && !strcmp(F.fields[text].value, "caf\x8E au lait"));
    CHECK(!forms_changed(&F, &d));
    /* what counts as a change: typing, a choice, a checkbox; not a value typed back */
    forms_set_value(&F.fields[area], "line <B>one</B>\rline two");
    CHECK(!forms_changed(&F, &d));
    forms_set_value(&F.fields[area], "other");
    CHECK(forms_changed(&F, &d));
    forms_reset(&F, &d, F.fields[area].form);
    F.fields[sel].selected[0] = 1;
    F.fields[sel].selected[1] = 0;
    CHECK(forms_changed(&F, &d));
    forms_reset(&F, &d, F.fields[sel].form);
    forms_click(&F, &d, 5);   /* the checkbox */
    CHECK(forms_changed(&F, &d));
    forms_reset(&F, &d, F.fields[5].form);
    CHECK(!forms_changed(&F, &d));

    /* a file upload */
    forms_set_value(&F.fields[9], "Macintosh HD:Notes");
    CHECK(forms_submit(&F, &d, F.fields[9].form, -1, 0, 0, &sub) == 0);
    CHECK(sub.post && sub.multipart && !strcmp(sub.action, ""));
    {
        /* the parts, whose bytes are made as they're sent */
        char head[300];
        int k, file = -1, n = -1;
        for (k = 0; k < sub.nparts; k++) {
            if (sub.parts[k].file) file = k;
            if (!strcmp(sub.parts[k].name, "n")) n = k;
        }
        CHECK(file >= 0 && !strcmp(sub.parts[file].name, "f") && !strcmp(sub.parts[file].value, "Macintosh HD:Notes"));
        CHECK(n >= 0 && !strcmp(sub.parts[n].value, "x"));
        CHECK(form_part_head(&sub, &sub.parts[file], "Notes", "application/octet-stream", head, sizeof head) > 0 &&
              !strcmp(head, "--MillFormBoundary7d3a9e0c\r\nContent-Disposition: form-data; name=\"f\"; filename=\"Notes\"\r\n"
                            "Content-Type: application/octet-stream\r\n\r\n"));
        CHECK(form_part_head(&sub, &sub.parts[n], NULL, NULL, head, sizeof head) > 0 &&
              !strcmp(head, "--MillFormBoundary7d3a9e0c\r\nContent-Disposition: form-data; name=\"n\"\r\n\r\n"));
        CHECK(form_end(&sub, head, sizeof head) == 30 && !strcmp(head, "--MillFormBoundary7d3a9e0c--\r\n"));
    }
    submission_free(&sub);

    /* controls take room in the layout; hidden ones don't */
    CHECK(layout_doc(&L, &d, &M, 400) == 0);
    for (i = q = 0; i < L.nruns; i++) if (L.runs[i].kind == RUN_CONTROL) q++;
    CHECK(q == 10);
    layout_free(&L);
    forms_free(&F);
    html_free(&d);
}

/* A textarea's line breaks: the page's (LF, or CR LF) shown as TextEdit's CR, and every
   one, the page's or typed, sent as CR LF, in a GET, a POST, and multipart */
static void test_textarea_lines(void)
{
    Doc d;
    Forms F;
    Submission sub;
    const char *html =
        "<FORM ACTION=/get><TEXTAREA NAME=a>Some text\non two lines</TEXTAREA>"
        "<TEXTAREA NAME=b>one\r\ntwo\r\n</TEXTAREA></FORM>"
        "<FORM METHOD=post ACTION=/post><TEXTAREA NAME=c>x\ny</TEXTAREA></FORM>"
        "<FORM METHOD=post ENCTYPE=\"multipart/form-data\"><TEXTAREA NAME=m>p\nq</TEXTAREA></FORM>";
    CHECK(html_parse(&d, html, strlen(html)) == 0);
    CHECK(forms_build(&F, &d) == 0);
    CHECK(F.n == 4);
    if (F.n != 4) { forms_free(&F); html_free(&d); return; }
    CHECK(!strcmp(F.fields[0].value, "Some text\ron two lines"));
    CHECK(!strcmp(F.fields[1].value, "one\rtwo\r"));
    CHECK(!forms_changed(&F, &d));

    CHECK(forms_submit(&F, &d, F.fields[0].form, -1, 0, 0, &sub) == 0);
    CHECK(!sub.post && !strcmp(sub.data, "a=Some+text%0D%0Aon+two+lines&b=one%0D%0Atwo%0D%0A"));
    submission_free(&sub);

    /* typed in TextEdit: CR */
    forms_set_value(&F.fields[2], "typed\rin two");
    CHECK(forms_changed(&F, &d));
    CHECK(forms_submit(&F, &d, F.fields[2].form, -1, 0, 0, &sub) == 0);
    CHECK(sub.post && !sub.multipart && !strcmp(sub.data, "c=typed%0D%0Ain+two"));
    submission_free(&sub);

    CHECK(forms_submit(&F, &d, F.fields[3].form, -1, 0, 0, &sub) == 0);
    CHECK(sub.multipart && sub.nparts == 1 && !strcmp(sub.parts[0].value, "p\r\nq"));
    submission_free(&sub);
    forms_free(&F);
    html_free(&d);
}

/* A parsed address's path and query as a string of its own */
static const char *upath(const Url *u)
{
    static char p[URL_MAX];
    return url_path(u, p, sizeof p) < 0 ? "(too long)" : p;
}

static void check_resolve(const char *base, const char *href, const char *want)
{
    char out[URL_MAX];
    int r = url_resolve(base, href, out, sizeof out);
    if (!want) { CHECK(r == -1); return; }
    if (r || strcmp(out, want)) { printf("FAIL resolve %s + %s = %s (want %s)\n", base, href, r ? "ERR" : out, want); failures++; }
}

static void check_cookies_by(Jar *j, const char *host, const char *path, int https, unsigned long now, const char *want)
{
    char got[256];
    jar_header(j, host, path, https, now, got, sizeof got);
    if (strcmp(got, want)) printf("cookies for %s%s: \"%s\", not \"%s\"\n", host, path, got, want);
    CHECK(!strcmp(got, want));
}

static void check_cookies(Jar *j, const char *host, const char *path, unsigned long now, const char *want)
{
    check_cookies_by(j, host, path, 0, now, want);
}

static void set_cookie_by(Jar *j, const char *host, const char *path, int https, const char *line, unsigned long now)
{
    jar_set(j, host, path, https, line, strlen(line), now);
}

static void set_cookie(Jar *j, const char *host, const char *path, const char *line, unsigned long now)
{
    set_cookie_by(j, host, path, 0, line, now);
}

static void test_cookies(void)
{
    Jar j;
    unsigned long y2k = 3029529600UL;   /* 2000-01-01 00:00:00 in the Mac's seconds since 1904 */
    char big[300];
    int i;
    memset(&j, 0, sizeof j);
    CHECK(cookie_date("Sat, 01 Jan 2000 00:00:00 GMT", 29) == y2k);
    CHECK(cookie_date("Saturday, 01-Jan-00 00:00:10 GMT", 32) == y2k + 10);
    CHECK(cookie_date("Sun, 06 Nov 1994 08:49:37 GMT", 29) == 2866956577UL);
    CHECK(cookie_date("soon", 4) == 0);

    set_cookie(&j, "Shop.example.com", "/cart/view?x=1", "id=42; Path=/", y2k);
    set_cookie(&j, "shop.example.com", "/cart/view", "pref=big", y2k);                 /* path /cart */
    set_cookie(&j, "shop.example.com", "/", "site=a; Domain=.example.com", y2k);
    set_cookie(&j, "shop.example.com", "/", "tld=x; Domain=com", y2k);                 /* too wide: dropped */
    set_cookie(&j, "shop.example.com", "/", "other=x; Domain=example.org", y2k);       /* not ours: dropped */
    set_cookie(&j, "shop.example.com", "/", "s=1; Secure", y2k);                       /* https only: dropped */
    set_cookie(&j, "shop.example.com", "/", "old=1; Expires=Fri, 31 Dec 1999 23:59:59 GMT", y2k);
    set_cookie(&j, "shop.example.com", "/", "brief=1; Max-Age=60", y2k);
    CHECK(j.n == 4);
    check_cookies(&j, "shop.example.com", "/cart/view", y2k, "id=42; pref=big; site=a; brief=1");
    check_cookies(&j, "shop.example.com", "/cartoon", y2k, "id=42; site=a; brief=1");
    check_cookies(&j, "www.example.com", "/cart", y2k, "site=a");
    check_cookies(&j, "example.org", "/", y2k, "");
    check_cookies(&j, "shop.example.com", "/", y2k + 61, "id=42; site=a");              /* brief expired */
    set_cookie(&j, "shop.example.com", "/", "id=43", y2k);                              /* replaces id=42 */
    set_cookie(&j, "shop.example.com", "/", "site=; Domain=example.com; Max-Age=0", y2k); /* deletes site */
    check_cookies(&j, "shop.example.com", "/", y2k, "id=43");
    /* Secure: kept from https, and only sent back over it */
    set_cookie_by(&j, "shop.example.com", "/", 1, "s=2; Secure", y2k);
    check_cookies(&j, "shop.example.com", "/", y2k, "id=43");
    check_cookies_by(&j, "shop.example.com", "/", 1, y2k, "id=43; s=2");
    /* full: the oldest go first */
    memset(big, 'v', sizeof big - 1);
    big[sizeof big - 1] = 0;
    for (i = 0; i < JAR_MAX_COOKIES + 5; i++) {
        char line[340];
        sprintf(line, "c%d=%s", i, big);
        set_cookie(&j, "a.example.com", "/", line, y2k);
    }
    CHECK(j.n <= JAR_MAX_COOKIES && j.bytes <= JAR_MAX_BYTES);
    {
        char got[64];
        jar_header(&j, "a.example.com", "/", 0, y2k, got, sizeof got);  /* too long to fit: none */
        CHECK(got[0] == 0);
    }
    jar_free(&j);
    CHECK(j.n == 0);
}

/* jar_save's pieces, gathered into one string */
static char saved_text[2048];
static void save_put(void *ref, const char *s, long n)
{
    long *at = ref;
    if (*at + n < (long)sizeof saved_text) { memcpy(saved_text + *at, s, n); *at += n; saved_text[*at] = 0; }
}

static int save_jar(const Jar *j, unsigned long now)
{
    long at = 0;
    saved_text[0] = 0;
    return jar_save(j, now, save_put, &at);
}

/* The Cookies file: cookies with a date go in it and come back out, and the rest don't */
static void test_cookie_file(void)
{
    Jar j, k;
    unsigned long y2k = 3029529600UL;   /* 2000-01-01 00:00:00 in the Mac's seconds since 1904 */
    const char *file;
    memset(&j, 0, sizeof j);
    memset(&k, 0, sizeof k);
    set_cookie(&j, "shop.example.com", "/cart/view", "session=1", y2k);                    /* no date: not saved */
    CHECK(j.changes == 0 && save_jar(&j, y2k) == 0 && !saved_text[0]);
    set_cookie(&j, "shop.example.com", "/cart/view", "id=42; Max-Age=3600", y2k);
    CHECK(j.changes == 1);
    set_cookie(&j, "shop.example.com", "/", "site=a; Domain=.example.com; Expires=Sun, 01 Jan 2023 00:00:00 GMT", y2k);
    set_cookie_by(&j, "shop.example.com", "/", 1, "s=2; Secure; Max-Age=60", y2k);
    CHECK(j.changes == 3 && save_jar(&j, y2k) == 3);
    CHECK(!strcmp(saved_text, "shop.example.com\tFALSE\t/cart\tFALSE\t946688400\tid\t42\r"
                              ".example.com\tTRUE\t/\tFALSE\t1672531200\tsite\ta\r"
                              "shop.example.com\tFALSE\t/\tTRUE\t946684860\ts\t2\r"));
    /* read back: the same cookies go to the same places, and reading isn't a change */
    jar_load(&k, saved_text, strlen(saved_text), y2k);
    CHECK(k.n == 3 && k.changes == 0);
    check_cookies(&k, "shop.example.com", "/cart/view", y2k, "id=42; site=a");
    check_cookies(&k, "www.example.com", "/", y2k, "site=a");
    check_cookies_by(&k, "shop.example.com", "/", 1, y2k, "site=a; s=2");
    jar_free(&k);
    /* expired ones are left out when it's written and when it's read */
    CHECK(save_jar(&j, y2k + 3600) == 1 && !strncmp(saved_text, ".example.com\t", 13));
    file = "shop.example.com\tFALSE\t/\tFALSE\t946684800\told\t1\n"
           ".example.com\tTRUE\t/\tFALSE\t1672531200\tsite\ta\n";
    jar_load(&k, file, strlen(file), y2k);
    CHECK(k.n == 1);
    jar_free(&k);
    /* a session cookie that replaces a dated one, or a deletion, is a change to write */
    {
        unsigned long c = j.changes;
        set_cookie(&j, "shop.example.com", "/cart/view", "id=43", y2k);
        CHECK(j.changes == c + 1 && save_jar(&j, y2k) == 2);
        set_cookie(&j, "shop.example.com", "/", "site=; Domain=example.com; Max-Age=0", y2k);
        CHECK(j.changes == c + 2 && save_jar(&j, y2k) == 1);
        jar_free(&j);
        CHECK(j.changes > c + 2 && save_jar(&j, y2k) == 0);
    }
    /* lines it can't read are skipped, and the good ones around them are kept */
    file = "# Netscape HTTP Cookie File\r"
           "\r"
           "a.example.com\tFALSE\t/\tFALSE\t1672531200\tgood\t1\r"
           "a.example.com\tFALSE\t/\tFALSE\t1672531200\ttoo\tmany\tfields\r"
           "a.example.com\tFALSE\t/\tFALSE\t1672531200\tfew\r"
           "a.example.com\tFALSE\tnoslash\tFALSE\t1672531200\tpath\t1\r"
           "a.example.com\tFALSE\t/\tFALSE\tsoon\tdate\t1\r"
           "a.example.com\tFALSE\t/\tFALSE\t\tnodate\t1\r"
           "a.example.com\tFALSE\t/\tFALSE\t1672531200\t\tnoname\r"
           "\tFALSE\t/\tFALSE\t1672531200\tnodomain\t1\r"
           ".\tTRUE\t/\tFALSE\t1672531200\tdot\t1\r"
           "a.example.com\tFALSE\t/\tFALSE\t99999999999999999999\tfar\tfuture\r"
           "a.example.com\tFALSE\t/\tFALSE\t1672531200\tempty\t\r"
           "a.example.com\tFALSE\t/\tFALSE\t1672531200\tlast\t1";
    jar_load(&k, file, strlen(file), y2k);
    check_cookies(&k, "a.example.com", "/", y2k, "good=1; far=future; empty=; last=1");
    jar_free(&k);
}

/* The Mac's clock keeps local time, and cookie_gmt turns it into GMT with Map's time zone */
/* A cookie is kept only up to COOKIE_MAX, and a longer one is left out whole */
static void test_cookie_sizes(void)
{
    Jar j;
    unsigned long y2k = 3029529600UL;
    static char line[20100];
    int i;
    memset(&j, 0, sizeof j);
    for (i = 0; i < 10; i++) {
        sprintf(line, "s%d=1; Max-Age=3600", i);
        set_cookie(&j, "a.example.com", "/", line, y2k);
    }
    /* name and value of exactly COOKIE_MAX bytes: kept, and the small ones stay */
    memset(line, 'v', COOKIE_MAX + 1);
    memcpy(line, "big=", 4);
    line[COOKIE_MAX + 1] = 0;
    set_cookie(&j, "a.example.com", "/", line, y2k);
    CHECK(j.n == 11 && !strcmp(j.c[10].name, "big") && (long)strlen(j.c[10].value) == COOKIE_MAX - 3);
    /* a byte more: left out whole, and the one it would replace stays */
    memset(line, 'w', COOKIE_MAX + 2);
    memcpy(line, "big=", 4);
    line[COOKIE_MAX + 2] = 0;
    set_cookie(&j, "a.example.com", "/", line, y2k);
    CHECK(j.n == 11 && j.c[10].value[0] == 'v');
    /* a very long one doesn't empty the jar to make room */
    memset(line, 'x', 20000);
    memcpy(line, "huge=", 5);
    line[20000] = 0;
    set_cookie(&j, "a.example.com", "/", line, y2k);
    CHECK(j.n == 11 && !strcmp(j.c[0].name, "s0"));
    jar_free(&j);
    /* the same goes for a line of the Cookies file */
    {
        static char file[5000];
        int n = sprintf(file, "a.example.com\tFALSE\t/\tFALSE\t1672531200\tok\t1\r"
                              "a.example.com\tFALSE\t/\tFALSE\t1672531200\tlong\t");
        memset(file + n, 'z', COOKIE_MAX - 3);
        strcpy(file + n + COOKIE_MAX - 3, "\r");
        jar_load(&j, file, strlen(file), y2k);
        CHECK(j.n == 1 && !strcmp(j.c[0].name, "ok"));
        jar_free(&j);
    }
}

/* Reading a Cookies file that's longer than Mill reads, or that isn't one Mill wrote */
static void test_cookie_file_read(void)
{
    Jar j;
    unsigned long y2k = 3029529600UL;
    static char file[40000];
    long n = 0;
    int i;
    unsigned long before;
    const char *last;
    memset(&j, 0, sizeof j);
    /* notes up to just before the bound, a cookie, one that the bound cuts, and one after it */
    while (n < COOKIE_FILE_MAX - 120) n += sprintf(file + n, "# a note to fill the file out to its bound\r");
    n += sprintf(file + n, "a.example.com\tFALSE\t/\tFALSE\t1672531200\tbefore\t1\r");
    CHECK(n < COOKIE_FILE_MAX - 20);
    n += sprintf(file + n, "a.example.com\tFALSE\t/\tFALSE\t1672531200\tcut\t");
    while (n < COOKIE_FILE_MAX + 50) file[n++] = 'c';
    n += sprintf(file + n, "\ra.example.com\tFALSE\t/\tFALSE\t1672531200\tafter\t1\r");
    /* as cookies_load reads it: the first COOKIE_FILE_MAX bytes, to the last line break */
    CHECK(jar_whole_lines(file, COOKIE_FILE_MAX) < COOKIE_FILE_MAX);
    jar_load(&j, file, jar_whole_lines(file, COOKIE_FILE_MAX), y2k);
    check_cookies(&j, "a.example.com", "/", y2k, "before=1");
    jar_free(&j);
    /* a file whose last line has no line break, read whole: that line is a cookie too */
    last = "a.example.com\tFALSE\t/\tFALSE\t1672531200\tfirst\t1\r"
           "a.example.com\tFALSE\t/\tFALSE\t1672531200\tlast\t1";
    jar_load(&j, last, strlen(last), y2k);
    check_cookies(&j, "a.example.com", "/", y2k, "first=1; last=1");
    jar_free(&j);
    /* but when the bound ends the text there, the line is left out */
    jar_load(&j, last, jar_whole_lines(last, strlen(last)), y2k);
    check_cookies(&j, "a.example.com", "/", y2k, "first=1");
    jar_free(&j);
    CHECK(jar_whole_lines("no break", 8) == 0 && jar_whole_lines("a\nb", 3) == 2);
    /* more cookies than the jar holds: the oldest, which come first, go */
    before = j.changes;
    for (n = 0, i = 0; i < 100; i++) n += sprintf(file + n, "a.example.com\tFALSE\t/\tFALSE\t1672531200\tc%d\t1\n", i);
    jar_load(&j, file, n, y2k);
    CHECK(j.n == JAR_MAX_COOKIES && !strcmp(j.c[0].name, "c36") && !strcmp(j.c[JAR_MAX_COOKIES - 1].name, "c99"));
    CHECK(j.changes == before);
    jar_free(&j);
}

static void test_cookie_clock(void)
{
    Jar j;
    unsigned long y2k = 3029529600UL;   /* 2000-01-01 00:00:00 in the Mac's seconds since 1904 */
    unsigned long now;
    const char *file;
    CHECK(cookie_gmt(y2k, 0) == y2k);                          /* never set: the clock is GMT */
    CHECK(cookie_gmt(y2k, 0x00FF8F80L) == y2k + 28800);        /* San Francisco, 8 hours west */
    CHECK(cookie_gmt(y2k, (long)0x80FF9D90UL) == y2k + 25200); /* and in daylight saving time */
    CHECK(cookie_gmt(y2k, 0x00000E10L) == y2k - 3600);         /* Copenhagen, an hour east */
    CHECK(cookie_gmt(y2k, (long)0x80001C20UL) == y2k - 7200);  /* and in daylight saving time */
    CHECK(cookie_gmt(y2k, 0x7F000E10L) == y2k - 3600);         /* the top byte isn't part of the offset */
    /* In San Francisco at midnight, it's 8 in the morning in GMT, so a cookie that expired at
       4 in GMT is gone, though the clock's own reading is earlier */
    now = cookie_gmt(y2k, 0x00FF8F80L);
    memset(&j, 0, sizeof j);
    set_cookie(&j, "shop.example.com", "/", "gone=1; Expires=Sat, 01 Jan 2000 04:00:00 GMT", now);
    set_cookie(&j, "shop.example.com", "/", "kept=1; Expires=Sat, 01 Jan 2000 09:00:00 GMT", now);
    set_cookie(&j, "shop.example.com", "/", "hour=1; Max-Age=3600", now);
    check_cookies(&j, "shop.example.com", "/", now, "kept=1; hour=1");
    /* the file holds GMT: Max-Age counts from 08:00 GMT, so the hour cookie ends at 09:00 */
    CHECK(save_jar(&j, now) == 2);
    CHECK(!strcmp(saved_text, "shop.example.com\tFALSE\t/\tFALSE\t946717200\tkept\t1\r"
                              "shop.example.com\tFALSE\t/\tFALSE\t946717200\thour\t1\r"));
    check_cookies(&j, "shop.example.com", "/", cookie_gmt(y2k + 3600, 0x00FF8F80L), "");
    jar_free(&j);
    file = "shop.example.com\tFALSE\t/\tFALSE\t946699200\tgone\t1\r"    /* 04:00 GMT */
           "shop.example.com\tFALSE\t/\tFALSE\t946717200\tkept\t1\r";   /* 09:00 GMT */
    jar_load(&j, file, strlen(file), now);
    check_cookies(&j, "shop.example.com", "/", now, "kept=1");
    jar_free(&j);
}

/* The HREF of the area at (x, y) of the first IMG, or "" for none */
static const char *map_at(const Doc *d, short x, short y)
{
    long i, map, area;
    for (i = 0; i < d->nnodes && NODE(d, i)->tag != TAG_IMG; i++) {}
    if (i == d->nnodes || (map = imagemap_for(d, i)) < 0) return "(no map)";
    area = imagemap_hit(d, map, x, y);
    return area < 0 ? "" : html_attr(d, NODE(d, area), "href");
}

/* image_fit gives the size the page asks for, or its own, and never makes an image smaller */
static void test_image_fit(void)
{
    short w = 0, h = 0;
    CHECK(image_fit(640, 480, 0, 0, &w, &h) == 0 && w == 640 && h == 480);
    CHECK(image_fit(640, 480, 320, 0, &w, &h) == 0 && w == 320 && h == 240);
    CHECK(image_fit(640, 480, 0, 120, &w, &h) == 0 && w == 160 && h == 120);
    CHECK(image_fit(2048, 2048, 0, 0, &w, &h) == 0 && w == 2048 && h == 2048);   /* no limit on the pixels in all */
    CHECK(image_fit(2049, 100, 0, 0, &w, &h) == -1);                            /* too wide: refused, not shrunk */
    CHECK(image_fit(100, 100, 100, 3000, &w, &h) == -1);                        /* the page asks for too tall */
    CHECK(image_fit(4000, 3000, 400, 0, &w, &h) == 0 && w == 400 && h == 300);  /* a large file drawn small is fine */
}

/* A BUTTON is a push button whose label is the text inside it, and its contents never
   show as page text, even with a P or an image inside */
static void test_buttons(void)
{
    const char *html = "<P>Before <FORM ACTION=go.html><P><INPUT NAME=q VALUE=hi>"
        "<BUTTON NAME=a VALUE=1>  Go\r\n<B>now</B><IMG SRC=x.gif> </BUTTON>"
        "<BUTTON TYPE=submit NAME=b VALUE=2>Second</BUTTON>"
        "<BUTTON TYPE=RESET>Clear</BUTTON><BUTTON TYPE=button NAME=c VALUE=3>Nothing</BUTTON>"
        "<BUTTON NAME=d VALUE=4 DISABLED>Off</BUTTON><BUTTON NAME=e VALUE=Five><P>Para</BUTTON>"
        "<BUTTON TYPE=odd NAME=f VALUE=6></BUTTON></FORM><BUTTON NAME=g>Outside</BUTTON> after.";
    Doc d;
    Forms F;
    Layout L;
    Submission sub;
    char label[100];
    long i;
    int controls = 0, leaked = 0, kept = 0;
    CHECK(html_parse(&d, html, strlen(html)) == 0);
    CHECK(forms_build(&F, &d) == 0);
    CHECK(F.n == 9);
    if (F.n != 9) { forms_free(&F); html_free(&d); return; }
    forms_option_label(&d, F.fields[1].node, label, sizeof label);
    CHECK(!strcmp(label, "Go now"));
    forms_option_label(&d, F.fields[6].node, label, sizeof label);
    CHECK(!strcmp(label, "Para"));
    forms_option_label(&d, F.fields[7].node, label, sizeof label);
    CHECK(!label[0]);   /* empty: the Mac side falls back to VALUE */
    CHECK(F.fields[0].type == FIELD_TEXT && F.fields[1].type == FIELD_SUBMIT && F.fields[2].type == FIELD_SUBMIT);
    CHECK(F.fields[3].type == FIELD_RESET && F.fields[4].type == FIELD_BUTTON);
    CHECK(F.fields[5].type == FIELD_SUBMIT && F.fields[5].disabled);
    CHECK(F.fields[6].type == FIELD_SUBMIT && F.fields[7].type == FIELD_SUBMIT);
    CHECK(F.fields[8].type == FIELD_BUTTON && F.fields[8].form == -1);
    /* only the button pressed is sent */
    CHECK(forms_submit(&F, &d, F.fields[1].form, 1, 0, 0, &sub) == 0);
    CHECK(!strcmp(sub.data, "q=hi&a=1"));
    submission_free(&sub);
    CHECK(forms_submit(&F, &d, F.fields[2].form, 2, 0, 0, &sub) == 0);
    CHECK(!strcmp(sub.data, "q=hi&b=2"));
    submission_free(&sub);
    CHECK(forms_submit(&F, &d, F.fields[6].form, 6, 0, 0, &sub) == 0);
    CHECK(!strcmp(sub.data, "q=hi&e=Five"));
    submission_free(&sub);
    /* Return in the text field sends no button at all */
    CHECK(forms_submit(&F, &d, F.fields[0].form, -1, 0, 0, &sub) == 0);
    CHECK(!strcmp(sub.data, "q=hi"));
    submission_free(&sub);
    /* a reset button resets its form, as INPUT TYPE=RESET does */
    CHECK(forms_set_value(&F.fields[0], "typed") == 0);
    CHECK(forms_changed(&F, &d));
    forms_reset(&F, &d, F.fields[3].form);
    CHECK(!strcmp(F.fields[0].value, "hi") && !forms_changed(&F, &d));
    /* each BUTTON is one control, and none of their text is on the page */
    CHECK(layout_doc(&L, &d, &M, 480) == 0);
    for (i = 0; i < L.nruns; i++) {
        const Run *r = &L.runs[i];
        if (r->kind == RUN_CONTROL && NODE(&d, r->text)->tag == TAG_BUTTON) controls++;
        if (r->kind == RUN_IMAGE) leaked++;
        if (r->kind == RUN_TEXT) {
            static const char *const inside[] = { "Go", "now", "Second", "Clear", "Nothing", "Off", "Para", "Outside" };
            unsigned k;
            for (k = 0; k < sizeof inside / sizeof inside[0]; k++)
                if (r->len >= (long)strlen(inside[k]) && !memcmp(d.text + r->text, inside[k], strlen(inside[k]))) leaked++;
            if ((r->len >= 6 && !memcmp(d.text + r->text, "Before", 6)) || (r->len >= 6 && !memcmp(d.text + r->text, "after.", 6))) kept++;
        }
    }
    CHECK(controls == 8 && leaked == 0 && kept == 2);
    layout_free(&L);
    forms_free(&F);
    html_free(&d);
}


static void test_imagemaps(void)
{
    Doc d;
    const char *html =
        "<IMG SRC=nav.gif USEMAP=\"#Nav\" WIDTH=200 HEIGHT=100>"
        "<P>text<MAP NAME=nav>"
        "<AREA SHAPE=rect COORDS=\"0,0,49,49\" HREF=home.html>"
        "<AREA SHAPE=circle COORDS=\"100,50,20\" HREF=circle.html>"
        "<AREA SHAPE=poly COORDS=\"150,10, 190,10, 170,40\" HREF=tri.html>"
        "<AREA SHAPE=rect COORDS=\"0,60,40,99\" NOHREF>"
        "<AREA SHAPE=default HREF=rest.html></MAP>";
    CHECK(html_parse(&d, html, strlen(html)) == 0);
    CHECK(!strcmp(map_at(&d, 10, 10), "home.html"));
    CHECK(!strcmp(map_at(&d, 49, 49), "home.html"));
    CHECK(!strcmp(map_at(&d, 105, 55), "circle.html"));
    CHECK(!strcmp(map_at(&d, 170, 20), "tri.html"));
    CHECK(!strcmp(map_at(&d, 151, 38), "rest.html"));     /* outside the triangle */
    CHECK(!strcmp(map_at(&d, 20, 80), ""));               /* NOHREF takes the point */
    CHECK(!strcmp(map_at(&d, 195, 95), "rest.html"));
    html_free(&d);
    CHECK(html_parse(&d, "<IMG SRC=x.gif USEMAP=other.html#none>", 38) == 0);
    CHECK(!strcmp(map_at(&d, 1, 1), "(no map)"));
    html_free(&d);
}

static void test_isindex(void)
{
    Doc d;
    Forms F;
    Submission sub;
    long i;
    int prompt = 0, hrs = 0;
    const char *html = "<TITLE>Search</TITLE><ISINDEX PROMPT=\"Find:\">";
    CHECK(html_parse(&d, html, strlen(html)) == 0);
    for (i = 0; i < d.nnodes; i++) {
        if (NODE(&d, i)->tag == TAG_HR) hrs++;
        if (NODE(&d, i)->tag == TAG_TEXT && NODE(&d, i)->len == 5 && !memcmp(d.text + NODE(&d, i)->text, "Find:", 5)) prompt = 1;
    }
    CHECK(hrs == 2 && prompt);
    CHECK(forms_build(&F, &d) == 0 && F.n == 1);
    forms_set_value(&F.fields[0], "old macs");
    CHECK(forms_submit(&F, &d, F.fields[0].form, -1, 0, 0, &sub) == 0);
    if (strcmp(sub.data, "old+macs") || sub.post || sub.action[0]) { printf("FAIL isindex: %s\n", sub.data); failures++; }
    submission_free(&sub);
    forms_free(&F);
    html_free(&d);
}

static void check_sizes(const char *spec, long total, const char *want)
{
    short out[FRAMESET_MAX];
    char got[200];
    int n = frameset_sizes(spec, total, out, FRAMESET_MAX), i, o = 0;
    for (i = 0; i < n; i++) o += sprintf(got + o, "%s%d", i ? "," : "", out[i]);
    if (strcmp(got, want)) { printf("FAIL frameset_sizes(\"%s\", %ld): %s, not %s\n", spec ? spec : "(null)", total, got, want); failures++; }
}

/* The items of the page's FRAMESET, as "kind parent nkids" each, with a FRAME's NAME for its kind
   and G, R, or C for a FRAMESET that's a grid, divides into rows, or into columns */
static void check_items(const char *html, int max, const char *want)
{
    Doc d;
    FrameItem it[40];
    char got[400];
    int n, i, o = 0;
    if (html_parse(&d, html, strlen(html))) { printf("FAIL parse %s\n", html); failures++; return; }
    n = frameset_items(&d, frameset_of(&d), it, max);
    for (i = 0; i < n; i++) {
        const Node *nd = NODE(&d, it[i].node);
        const char *name = nd->tag == TAG_FRAME ? html_attr(&d, nd, "name") : it[i].grid ? "G" : it[i].cols ? "C" : "R";
        o += sprintf(got + o, "%s%s %d %d", i ? ", " : "", name ? name : "?", it[i].parent, it[i].nkids);
    }
    got[o] = 0;
    if (strcmp(got, want)) { printf("FAIL frameset_items(%s): %s, not %s\n", html, got, want); failures++; }
    html_free(&d);
}

/* A FRAMESET with both ROWS and COLS is a grid, filled a row at a time, unless one of them has
   just one size */
static void test_frame_grids(void)
{
    const char *grid = "<FRAMESET ROWS=\"50%,50%\" COLS=\"100,*\"><FRAME NAME=a><FRAME NAME=b><FRAME NAME=c></FRAMESET>";
    Doc d;
    FrameItem it[10];
    check_items(grid, 40, "G -1 2, C 0 2, a 1 0, b 1 0, C 0 1, c 4 0");
    /* each row is an item for the grid's own node, which has the COLS */
    CHECK(html_parse(&d, grid, strlen(grid)) == 0);
    CHECK(frameset_items(&d, frameset_of(&d), it, 10) == 6);
    CHECK(it[1].node == it[0].node && it[4].node == it[0].node && !it[1].grid && !it[0].cols);
    html_free(&d);
    /* more frames than the grid has places for: the rest are left out */
    check_items("<FRAMESET ROWS=*,* COLS=*,*><FRAME NAME=a><FRAME NAME=b><FRAME NAME=c><FRAME NAME=d><FRAME NAME=e></FRAMESET>", 40,
                "G -1 2, C 0 2, a 1 0, b 1 0, C 0 2, c 4 0, d 4 0");
    /* a grid of three columns, a FRAMESET in one of its places */
    check_items("<FRAMESET ROWS=40,* COLS=*,*,*><FRAME NAME=a><FRAME NAME=b><FRAME NAME=c>"
                "<FRAMESET ROWS=*,*><FRAME NAME=d><FRAME NAME=e></FRAMESET><FRAME NAME=f></FRAMESET>", 40,
                "G -1 2, C 0 3, a 1 0, b 1 0, c 1 0, C 0 2, R 5 2, d 6 0, e 6 0, f 5 0");
    /* ROWS with COLS="*" is just rows (www.ezone.com's), and ROWS="*" with COLS just columns */
    check_items("<FRAMESET ROWS=\"88,*\" COLS=\"*\" BORDER=0><FRAME NAME=top><FRAME NAME=main></FRAMESET>", 40, "R -1 2, top 0 0, main 0 0");
    check_items("<FRAMESET ROWS=* COLS=120,*><FRAME NAME=nav><FRAME NAME=main></FRAMESET>", 40, "C -1 2, nav 0 0, main 0 0");
    check_items("<FRAMESET COLS=120,*><FRAME NAME=nav><FRAME NAME=main><FRAME NAME=x></FRAMESET>", 40, "C -1 2, nav 0 0, main 0 0");
    /* no more than there's room for, a row's item counted */
    check_items(grid, 3, "G -1 1, C 0 1, a 1 0");
    check_items(grid, 5, "G -1 1, C 0 2, a 1 0, b 1 0");
    check_items(grid, 1, "G -1 0");
}

static void test_frames(void)
{
    const char *html = "<HTML><HEAD><TITLE>Site</TITLE></HEAD>"
        "<FRAMESET ROWS=\"60,*,40\" BORDER=3><FRAME SRC=top.html NAME=banner SCROLLING=no>"
        "<FRAMESET COLS=\"25%,*\"><FRAME SRC=nav.html NAME=nav><FRAME SRC=main.html NAME=main></FRAMESET>"
        "<FRAME SRC=foot.html NAME=foot><FRAME SRC=extra.html NAME=extra></FRAMESET>"
        "<NOFRAMES><BODY>This site uses <B>frames</B>.</BODY></NOFRAMES></HTML>";
    const char *plain = "<P>An <IFRAME SRC=x.html WIDTH=120>Fallback <B>text</B><P>Fallback paragraph</IFRAME> in text."
                        "<P>Before <NOFRAMES><P>no</NOFRAMES> after.";
    Doc d;
    Layout L;
    FrameItem it[20];
    long i, fs;
    int n, frames = 0, words = 0, kept = 0;
    check_sizes("60,*,40", 300, "60,200,40");
    check_sizes("25%,*", 400, "100,300");
    check_sizes("*,2*", 300, "100,200");
    check_sizes("*,2*,*", 301, "75,150,76");
    check_sizes("100,200", 600, "200,400");          /* no star: scaled to fill */
    check_sizes("50%,50%", 101, "50,51");
    check_sizes("300,300,*", 400, "200,200,0");      /* too much asked: the star gets none */
    check_sizes("", 200, "200");
    check_sizes(NULL, 200, "200");
    check_sizes("*,,x", 90, "30,30,30");             /* empty and unreadable sizes are shares */
    check_sizes(" 20 , 30% ,* ", 100, "20,30,50");
    check_sizes("0,0", 10, "5,5");
    check_sizes("10.5,*", 100, "10,90");
    CHECK(html_parse(&d, html, strlen(html)) == 0);
    fs = frameset_of(&d);
    CHECK(fs > 0 && NODE(&d, fs)->tag == TAG_FRAMESET);
    n = frameset_items(&d, fs, it, 20);
    /* the outer FRAMESET takes three of its four children: its ROWS has three sizes */
    CHECK(n == 6);
    if (n == 6) {
        CHECK(it[0].node == fs && it[0].parent == -1 && it[0].nkids == 3 && !it[0].cols);
        CHECK(NODE(&d, it[1].node)->tag == TAG_FRAME && it[1].parent == 0);
        CHECK(!strcmp(html_attr(&d, NODE(&d, it[1].node), "name"), "banner"));
        CHECK(NODE(&d, it[2].node)->tag == TAG_FRAMESET && it[2].cols && it[2].nkids == 2 && it[2].parent == 0);
        CHECK(it[3].parent == 2 && !strcmp(html_attr(&d, NODE(&d, it[3].node), "name"), "nav"));
        CHECK(it[4].parent == 2 && !strcmp(html_attr(&d, NODE(&d, it[4].node), "name"), "main"));
        CHECK(it[5].parent == 0 && !strcmp(html_attr(&d, NODE(&d, it[5].node), "name"), "foot"));
    }
    CHECK(frameset_items(&d, fs, it, 3) == 3);      /* no more than there's room for */
    CHECK(!strcmp(d.title, "Site"));
    html_free(&d);
    /* an IFRAME is placed as an image is, 300 by 150 unless it says, its own content hidden */
    CHECK(html_parse(&d, plain, strlen(plain)) == 0);
    CHECK(frameset_of(&d) == -1);
    CHECK(layout_doc(&L, &d, &M, 480) == 0);
    for (i = 0; i < L.nruns; i++) {
        const Run *r = &L.runs[i];
        if (r->kind == RUN_FRAME) { frames++; CHECK(r->width == 122 && r->size == 152 && r->face == 1 && NODE(&d, r->text)->tag == TAG_IFRAME); }
        if (r->kind == RUN_TEXT && ((r->len >= 8 && !memcmp(d.text + r->text, "Fallback", 8)) ||
                                    (r->len == 2 && !memcmp(d.text + r->text, "no", 2)))) words++;
        if (r->kind == RUN_TEXT && ((r->len >= 8 && !memcmp(d.text + r->text, "in text.", 8)) ||
                                    (r->len >= 6 && !memcmp(d.text + r->text, "after.", 6)))) kept++;
    }
    CHECK(frames == 1 && words == 0 && kept == 2);
    layout_free(&L);
    html_free(&d);
    /* an IFRAME without its end tag holds the rest of the page, which doesn't show */
    plain = "<IFRAME SRC=x.html FRAMEBORDER=0 HEIGHT=40>After";
    CHECK(html_parse(&d, plain, strlen(plain)) == 0);
    CHECK(layout_doc(&L, &d, &M, 480) == 0);
    frames = words = 0;
    for (i = 0; i < L.nruns; i++) {
        if (L.runs[i].kind == RUN_FRAME) { frames++; CHECK(L.runs[i].width == 300 && L.runs[i].size == 40 && L.runs[i].face == 0); }
        if (L.runs[i].kind == RUN_TEXT && !memcmp(d.text + L.runs[i].text, "After", 5)) words++;
    }
    CHECK(frames == 1 && words == 0);
    layout_free(&L);
    html_free(&d);
    test_frame_grids();
    /* a frame's margins */
    plain = "<P>x";
    CHECK(html_parse(&d, plain, strlen(plain)) == 0);
    M.margins = 1; M.margin_w = 2; M.margin_h = 0;
    CHECK(layout_doc(&L, &d, &M, 480) == 0);
    CHECK(L.nruns > 0 && L.runs[0].x == 2 && L.lines[0].y == 0);
    M.margins = 0;
    layout_free(&L);
    html_free(&d);
}

static void check_type(const char *rules, const char *mime, const char *name, const char *want)
{
    char t[4], c[4], got[10];
    filetype_find(rules, mime, name, t, c);
    sprintf(got, "%.4s/%.4s", t, c);
    if (strcmp(got, want)) printf("type %s %s: %s, not %s\n", mime, name, got, want);
    CHECK(!strcmp(got, want));
}

static void test_filetypes(void)
{
    unsigned char h[128];
    MacBinary mb;
    char name[64];
    int i;
    unsigned short crc = 0;
    check_type(FILETYPES_DEFAULT, "application/octet-stream", "Tool.sit", "SIT!/SITx");
    /* a Mac's TEXT file is Mac Roman (an archive's member, read-me.bin's) */
    CHECK(!strcmp(mac_text_type("text/plain"), "text/plain; charset=macintosh"));
    CHECK(!strcmp(mac_text_type("application/octet-stream"), "text/plain; charset=macintosh"));
    CHECK(!strcmp(mac_text_type("Text/HTML"), "text/html; charset=macintosh"));
    CHECK(!strcmp(mac_text_type("text/htmlx"), "text/plain; charset=macintosh"));
    CHECK(charset_of_type(mac_text_type("text/plain")) == CHARSET_MAC);
    check_type(FILETYPES_DEFAULT, "text/plain", "Tool.HQX", "TEXT/SITx");          /* names before types */
    check_type(FILETYPES_DEFAULT, "application/mac-binhex40; x=y", "get", "TEXT/SITx");
    check_type(FILETYPES_DEFAULT, "text/html", "index.html", "TEXT/ttxt");
    check_type(FILETYPES_DEFAULT, "", "manual.pdf", "PDF /CARO");
    check_type(FILETYPES_DEFAULT, "application/zip", "a.zip", "BINA/????");
    check_type("text/* * TEXT/ttxt;image/gif * GIFf/JVWR", "image/gif", "x", "GIFf/JVWR");
    check_type("", "text/plain", "x", "BINA/????");
    CHECK(filetype_rule_ok("* *.sit SIT!/SITx", 17) == 0);
    CHECK(filetype_rule_ok("* *.pdf PDF /CARO  ", 19) == 0);
    CHECK(filetype_rule_ok("* *.sit SIT!", 12) == -1);
    CHECK(filetype_rule_ok("*.sit SIT!/SITx", 15) == -1);

    filetype_name("http://h/files/Tool%201.0.sit.bin?x=1", name, sizeof name);
    CHECK(!strcmp(name, "Tool 1.0.sit"));
    filetype_name("http://h/", name, sizeof name);
    CHECK(!strcmp(name, "h"));
    filetype_name("mill://about", name, sizeof name);
    CHECK(!strcmp(name, "about"));
    filetype_name("http://h/a:b", name, sizeof name);
    CHECK(!strcmp(name, "a-b"));
    filetype_name("http://h/a-very-long-name-for-a-mac-file-indeed.txt", name, sizeof name);
    CHECK(strlen(name) == 31);

    /* a MacBinary II header: known by its CRC */
    memset(h, 0, sizeof h);
    h[1] = 4; memcpy(h + 2, "Tool", 4);
    memcpy(h + 65, "APPLTOOL", 8);
    h[73] = 0x21;                       /* has bundle, and on the desktop */
    h[86] = 10;                         /* 10 bytes of data */
    h[89] = 1; h[90] = 0;               /* 256 of resources */
    h[122] = 129; h[123] = 129;
    for (i = 0; i < 124; i++) {
        int b;
        crc ^= (unsigned short)(h[i] << 8);
        for (b = 0; b < 8; b++) crc = (unsigned short)(crc & 0x8000 ? (crc << 1) ^ 0x1021 : crc << 1);
    }
    h[124] = (unsigned char)(crc >> 8); h[125] = (unsigned char)crc;
    CHECK(macbinary_header(h, &mb) == 0);
    CHECK(!strcmp(mb.name, "Tool") && !memcmp(mb.type, "APPL", 4) && !memcmp(mb.creator, "TOOL", 4));
    CHECK(mb.flags == 0x2000 && mb.data_at == 128 && mb.data_len == 10 && mb.rsrc_at == 256 && mb.rsrc_len == 256);
    h[125] ^= 1;                        /* a bad CRC, and II's bytes aren't zero: not MacBinary */
    CHECK(macbinary_header(h, &mb) == -1);
    memset(h + 99, 0, 27);              /* MacBinary I */
    CHECK(macbinary_header(h, &mb) == 0 && mb.rsrc_at == 256);
    h[0] = 'G';                         /* a GIF, say */
    CHECK(macbinary_header(h, &mb) == -1);
}

static void test_member_urls(void)
{
    char path[300];
    const char *z = "http://h/a/kit.zip#/docs/page.html";
    /* relative links in a member resolve against the path after "#/" */
    check_resolve(z, "pic.gif", "http://h/a/kit.zip#/docs/pic.gif");
    check_resolve(z, "sub/x.html#p2", "http://h/a/kit.zip#/docs/sub/x.html#p2");
    check_resolve(z, "../top.html", "http://h/a/kit.zip#/top.html");
    check_resolve(z, "../../../out.html", "http://h/a/kit.zip#/out.html");    /* never above the archive */
    check_resolve(z, "..", "http://h/a/kit.zip#/");
    check_resolve(z, "./", "http://h/a/kit.zip#/docs/");
    check_resolve(z, "#part2", "http://h/a/kit.zip#/docs/page.html#part2");
    check_resolve("http://h/a/kit.zip#/docs/page.html#old", "#new", "http://h/a/kit.zip#/docs/page.html#new");
    check_resolve(z, "/b/other.zip", "http://h/b/other.zip");     /* the server's, not the archive's */
    check_resolve(z, "http://x/y.zip#/z", "http://x/y.zip#/z");
    check_resolve(z, "mailto:a@b", NULL);
    check_resolve("http://h/k.tar.gz#/kit.tar/docs/a.html", "b.html", "http://h/k.tar.gz#/kit.tar/docs/b.html");
    check_resolve("http://h/kit.zip#/", "docs/", "http://h/kit.zip#/docs/");
    check_resolve("file:///Disk/kit.zip#/a%20b/c.html", "d%20e.html", "file:///Disk/kit.zip#/a%20b/d%20e.html");
    /* a long member path survives an absolute link (Url's fragment is short) */
    check_resolve("http://h/", "http://h/k.zip#/a-folder-with-a-long-name/another-folder-with-a-long-name/file.txt",
                  "http://h/k.zip#/a-folder-with-a-long-name/another-folder-with-a-long-name/file.txt");
    /* the document's part, and the anchor */
    CHECK(url_doc_len("http://h/k.zip#/d/p.html#x") == strlen("http://h/k.zip#/d/p.html"));
    CHECK(url_doc_len("http://h/p.html#x") == strlen("http://h/p.html"));
    CHECK(url_doc_len("http://h/p.html") == strlen("http://h/p.html"));
    CHECK(!strcmp(url_anchor("http://h/k.zip#/d/p.html#x"), "x"));
    CHECK(!strcmp(url_anchor("http://h/k.zip#/d/p.html"), ""));
    CHECK(!strcmp(url_anchor("http://h/p.html#top"), "top"));
    /* the member path, decoded */
    CHECK(url_member("http://h/k.zip#/a%20b/c.txt#y", path, sizeof path) && !strcmp(path, "a b/c.txt"));
    CHECK(url_member("http://h/k.zip#/", path, sizeof path) && !strcmp(path, ""));
    CHECK(!url_member("http://h/k.zip#top", path, sizeof path) && !path[0]);
    CHECK(!url_member("http://h/k.zip", path, sizeof path));
    CHECK(url_member("http://h/k.zip#/abc%20", path, 5) == 1 && !strcmp(path, "abc "));
    CHECK(url_member("http://h/k.zip#/abcd%20", path, 5) == -1);
    CHECK(url_member_encode("a b/c#d%e.txt", path, sizeof path) > 0 && !strcmp(path, "a%20b/c%23d%25e.txt"));
    CHECK(url_member_encode("x", path, 1) == -1);
}

/* Addresses up to URL_MAX - 1 characters, path, query and all, go through whole; longer
   ones are refused, never cut (FrogFind's news links are about 600) */
static void test_long_urls(void)
{
    static char path[700], url[URL_MAX + 64], out[URL_MAX], want[URL_MAX + 64];
    Url u;
    int i, n;
    /* a 600-character path and query, as FrogFind's news links are */
    strcpy(path, "/news?a=https%3A%2F%2Fnews.google.com%2Frss%2Farticles%2F");
    for (i = (int)strlen(path); i < 560; i++) path[i] = (char)('A' + i % 26);
    path[i] = 0;
    strcat(path, "%3Foc%3D5&k=");
    for (i = (int)strlen(path); i < 600; i++) path[i] = (char)('0' + i % 10);
    path[i] = 0;
    CHECK(strlen(path) == 600);
    sprintf(url, "http://frogfind.com%s", path);
    CHECK(url_parse(url, &u) == 0 && !strcmp(u.host, "frogfind.com") && !strcmp(upath(&u), path));
    CHECK(url_format(&u, out, sizeof out) == (int)strlen(url) && !strcmp(out, url));
    CHECK(url_format(&u, out, 8) == -1);
    check_resolve("http://frogfind.com/news", path, url);
    check_resolve("http://other.example/", url, url);
    /* with its fragment too */
    strcpy(want, url);
    strcat(want, "#end");
    check_resolve(url, "#end", want);
    /* a relative link against a long base: the base's folder, with its query gone */
    sprintf(url, "http://frogfind.com/a/b%s", path);
    check_resolve(url, "c.html", "http://frogfind.com/a/b/c.html");
    check_resolve(url, "../d?x=1", "http://frogfind.com/a/d?x=1");
    sprintf(want, "http://frogfind.com/a/b/news?k=1");
    check_resolve(url, "?k=1", want);
    /* exactly URL_MAX - 1 characters is opened; URL_MAX is refused, not cut */
    strcpy(url, "http://h.example/?q=");
    for (n = (int)strlen(url); n < URL_MAX - 1; n++) url[n] = 'x';
    url[n] = 0;
    CHECK(strlen(url) == URL_MAX - 1);
    CHECK(url_parse(url, &u) == 0 && u.path_len == URL_MAX - 1 - (int)strlen("http://h.example"));
    CHECK(url_resolve("http://h.example/", url, out, sizeof out) == 0 && !strcmp(out, url));
    CHECK(url_resolve("http://h.example/", url + strlen("http://h.example"), out, sizeof out) == 0 && !strcmp(out, url));
    url[n++] = 'x';
    url[n] = 0;
    CHECK(strlen(url) == URL_MAX);
    CHECK(url_parse(url, &u) == URL_LONG);
    CHECK(url_resolve("http://h.example/", url, out, sizeof out) == URL_LONG);
    CHECK(url_resolve("http://h.example/", url + strlen("http://h.example"), out, sizeof out) == URL_LONG);
    /* a link that only becomes too long once resolved against its page */
    CHECK(url_resolve("http://h.example/folder/", url + strlen("http://h.example/"), out, sizeof out) == URL_LONG);
    /* a fragment that makes it too long */
    url[n - 3] = 0;
    CHECK(url_resolve(url, "#ab", out, sizeof out) == URL_LONG);
    CHECK(url_resolve(url, "#a", out, sizeof out) == 0 && strlen(out) == URL_MAX - 1);
    /* a buffer smaller than the address is too small, not filled with part of it */
    CHECK(url_resolve("http://h.example/", "/a-long-path", out, 16) == URL_LONG);
    /* a name and password that don't fit leave no cut address */
    CHECK(url_with_login("http://h.example/a", "joe", "pw", out, 20) == -1);
    CHECK(url_with_login("http://h.example/a", "joe", "pw", out, 26) == 0 && !strcmp(out, "http://joe:pw@h.example/a"));
    /* the old fixed sizes are gone: a long path keeps its "." and ".." work */
    sprintf(url, "http://h.example/x/./y/../%s", path + 1);
    sprintf(want, "http://h.example/x/%s", path + 1);
    check_resolve("http://h.example/", url, want);
}

/* A form sent with GET: its fields become the query, as long as the whole address fits */
static void test_long_form(void)
{
    Doc d;
    Forms F;
    Submission sub;
    static char page[URL_MAX], target[URL_MAX], value[URL_MAX];
    const char *html = "<FORM ACTION=\"/search\"><INPUT NAME=q><INPUT TYPE=hidden NAME=k VALUE=tok></FORM>";
    int i;
    Url u;
    CHECK(html_parse(&d, html, strlen(html)) == 0);
    CHECK(forms_build(&F, &d) == 0 && F.n == 2);
    if (F.n != 2) { forms_free(&F); html_free(&d); return; }
    for (i = 0; i < 800; i++) value[i] = (char)('a' + i % 26);
    value[i] = 0;
    forms_set_value(&F.fields[0], value);
    CHECK(forms_submit(&F, &d, F.fields[0].form, -1, 0, 0, &sub) == 0 && !sub.post && sub.len == 2 + 800 + 6);
    strcpy(page, "http://frogfind.com/?q=old#top");
    CHECK(url_resolve(page, "/search", target, sizeof target) == 0 && !strcmp(target, "http://frogfind.com/search"));
    CHECK(url_set_query(target, sizeof target, sub.data) == 0);
    CHECK(strlen(target) == strlen("http://frogfind.com/search?") + sub.len && !strcmp(target + strlen(target) - 6, "&k=tok"));
    CHECK(url_parse(target, &u) == 0 && u.path_len == (int)strlen("/search?") + (int)sub.len);
    submission_free(&sub);
    /* one too long for an address is refused, and the address stays as it was */
    for (i = 0; i < URL_MAX - 20; i++) value[i] = 'z';
    value[i] = 0;
    forms_set_value(&F.fields[0], value);
    CHECK(forms_submit(&F, &d, F.fields[0].form, -1, 0, 0, &sub) == 0);
    strcpy(target, "http://frogfind.com/search");
    CHECK(url_set_query(target, sizeof target, sub.data) == URL_LONG && !strcmp(target, "http://frogfind.com/search"));
    submission_free(&sub);
    forms_free(&F);
    html_free(&d);
}

static void test_urls(void)
{
    const char *b = "http://www.example.com/news/story.html";
    check_resolve(b, "other.html", "http://www.example.com/news/other.html");
    check_resolve(b, "/img/a.gif", "http://www.example.com/img/a.gif");
    check_resolve(b, "../about.html", "http://www.example.com/about.html");
    check_resolve("http://h/a/b/c.html", "../d.html", "http://h/a/d.html");
    check_resolve("http://h/a/b/c.html", "../../d.html", "http://h/d.html");
    check_resolve("http://h/a/b/c.html", "..", "http://h/a/");
    check_resolve("http://h/a/b/c.html", "./d/./e.html", "http://h/a/b/d/e.html");
    check_resolve(b, "#top", "http://www.example.com/news/story.html#top");
    check_resolve(b, "http://Other.example.org:8080/x?y=1", "http://Other.example.org:8080/x?y=1");
    check_resolve(b, "mailto:someone@example.org", NULL);
    check_resolve("http://www.example.com/", "weather/", "http://www.example.com/weather/");
    check_resolve("http://www.example.com", "a", "http://www.example.com/a");
    check_resolve("file:///Macintosh%20HD/Web/index.html", "pics/a.gif", "file:///Macintosh%20HD/Web/pics/a.gif");
    check_resolve("file:///Macintosh%20HD/Web/index.html", "../Read%20Me", "file:///Macintosh%20HD/Read%20Me");
    check_resolve("mill://about", "mill://Config", "mill://config");
    check_resolve("mill://config", "?saved=1", "mill://config/?saved=1");
    check_resolve("http://www.example.com/", "file:///Macintosh%20HD/", "file:///Macintosh%20HD/");
    {
        Url u;
        CHECK(url_parse("mill://about", &u) == 0 && u.scheme == SCHEME_MILL && !strcmp(u.host, "about") && !strcmp(upath(&u), "/"));
        CHECK(url_parse("file:///Macintosh%20HD/x.html", &u) == 0 && u.scheme == SCHEME_FILE && !u.host[0]);
        CHECK(url_parse("www.example.com", &u) == 0 && u.scheme == SCHEME_HTTP);
        CHECK(url_parse("gopher://x", &u) == -1);
        CHECK(url_parse("HTTPS://Secure.example/a", &u) == 0 && u.scheme == SCHEME_HTTPS && u.port == 0 && url_port(&u) == 443 &&
              !strcmp(u.host, "Secure.example") && !strcmp(upath(&u), "/a"));
        CHECK(url_parse("https://h:8443/", &u) == 0 && u.port == 8443);
        CHECK(url_parse("proxy.example:5001", &u) == 0 && u.scheme == SCHEME_HTTP && u.port == 5001 && !strcmp(u.host, "proxy.example"));
        CHECK(url_is_web(SCHEME_HTTP) && url_is_web(SCHEME_HTTPS) && !url_is_web(SCHEME_FILE) && !url_is_web(SCHEME_MILL));
    }
    {
        /* ports: 1 to 65535, digits only; none given is 0 */
        Url u;
        char out[300];
        CHECK(url_parse("http://h/", &u) == 0 && u.port == 0 && url_port(&u) == 80);
        CHECK(url_parse("http://h:65535/", &u) == 0 && u.port == 65535);
        CHECK(url_parse("http://h:0/", &u) == -1);
        CHECK(url_parse("http://h:65536/", &u) == -1);
        CHECK(url_parse("http://h:8o/", &u) == -1);
        CHECK(url_parse("http://h:/", &u) == 0 && u.port == 0);
        CHECK(url_parse("http://:80/", &u) == -1);
        /* Plug-In schemes, once Mill knows them */
        /* only a scroll: a link to a #name on the page shown, or Back and Forward on it; never Reload */
        CHECK(url_scroll_only("http://h/a#x", "http://h/a", URL_OPEN_LINK));
        CHECK(!url_scroll_only("http://h/a", "http://h/a", URL_OPEN_LINK));
        CHECK(!url_scroll_only("http://h/b#x", "http://h/a", URL_OPEN_LINK));
        CHECK(url_scroll_only("http://h/a", "http://h/a#x", URL_OPEN_HISTORY));
        CHECK(!url_scroll_only("http://h/ab", "http://h/a", URL_OPEN_HISTORY));
        CHECK(!url_scroll_only("time://time.nist.gov/", "time://time.nist.gov/", URL_OPEN_RELOAD));
        CHECK(!url_scroll_only("http://h/a#x", "http://h/a#x", URL_OPEN_RELOAD));
        /* members of archives: another member is another page; an anchor in one is a scroll */
        CHECK(!url_scroll_only("http://h/k.zip#/b.html", "http://h/k.zip#/a.html", URL_OPEN_LINK));
        CHECK(!url_scroll_only("http://h/k.zip#/", "http://h/k.zip", URL_OPEN_LINK));
        CHECK(!url_scroll_only("http://h/k.zip#/a.html", "http://h/k.zip#/", URL_OPEN_HISTORY));
        CHECK(url_scroll_only("http://h/k.zip#/a.html#p", "http://h/k.zip#/a.html", URL_OPEN_LINK));
        CHECK(url_scroll_only("http://h/k.zip#/a.html", "http://h/k.zip#/a.html#p", URL_OPEN_HISTORY));
        url_schemes("gopher ftp");
        CHECK(url_parse("Gopher://Floodgap.com/1/world", &u) == 0 && u.scheme == SCHEME_OTHER && !strcmp(u.name, "gopher") &&
              !strcmp(u.host, "Floodgap.com") && u.port == 0 && url_port(&u) == 0 && !strcmp(upath(&u), "/1/world"));
        CHECK(url_parse("ftp://joe:pw@ftp.example:2121/pub/", &u) == 0 && u.scheme == SCHEME_OTHER && u.port == 2121 &&
              !strcmp(u.user, "joe") && !strcmp(u.pass, "pw"));
        url_format(&u, out, sizeof out);
        CHECK(!strcmp(out, "ftp://joe:pw@ftp.example:2121/pub/"));
        CHECK(url_parse("ftp://h:0/", &u) == -1);
        CHECK(url_parse("finger://h/", &u) == -1);
        check_resolve("gopher://h/1/a/b", "gopher://h:70/0/x/../y", "gopher://h:70/0/x/../y");
        check_resolve("ftp://h/pub/a/", "../b.txt", "ftp://h/pub/b.txt");
        check_resolve("ftp://h:21/pub/", "//other/x", "ftp://other/x");
        check_resolve("http://h/", "ftp://h/pub/", "ftp://h/pub/");
        url_schemes("");
        CHECK(url_parse("gopher://x", &u) == -1);
    }
    /* https: resolves like http:, and keeps its own default port */
    check_resolve("https://www.example.com/news/", "a.html", "https://www.example.com/news/a.html");
    check_resolve("https://www.example.com/", "//cdn.example.com/x.gif", "https://cdn.example.com/x.gif");
    check_resolve("http://www.example.com/", "//cdn.example.com/x.gif", "http://cdn.example.com/x.gif");
    check_resolve("http://www.example.com/", "https://www.example.com:443/", "https://www.example.com/");
    check_resolve("https://www.example.com:8443/a", "b", "https://www.example.com:8443/b");
    check_resolve("https://www.example.com/", "http://www.example.com:80/", "http://www.example.com/");
    /* "://" after the scheme, in a path, query or fragment, is only text */
    {
        const char *q = "http://www.example.com/get?url=http://example.org/a&b=1";
        Url u;
        char out[300];
        CHECK(url_parse(q, &u) == 0 && u.scheme == SCHEME_HTTP && !strcmp(u.host, "www.example.com") &&
              !strcmp(upath(&u), "/get?url=http://example.org/a&b=1"));
        CHECK(url_parse("https://www.example.com/r?to=https://example.org/", &u) == 0 &&
              u.scheme == SCHEME_HTTPS && !strcmp(u.host, "www.example.com"));
        CHECK(url_parse("http://www.example.com/a#see:http://example.org/", &u) == 0 &&
              !strcmp(upath(&u), "/a") && !strcmp(u.fragment, "see:http://example.org/"));
        CHECK(url_parse("www.example.com/get?url=http://example.org/", &u) == 0 && u.scheme == SCHEME_HTTP &&
              !strcmp(u.host, "www.example.com"));
        CHECK(url_parse("gopher://example.org/?u=http://example.com/", &u) == -1);
        check_resolve(q, "/get?u=http://example.org/b", "http://www.example.com/get?u=http://example.org/b");
        check_resolve(q, "page?u=http://example.org/b", "http://www.example.com/page?u=http://example.org/b");
        check_resolve(q, "?u=http://example.org/b", "http://www.example.com/get?u=http://example.org/b");
        check_resolve(q, "#http://example.org/", "http://www.example.com/get?url=http://example.org/a&b=1#http://example.org/");
        check_resolve(b, "a.html#x://y", "http://www.example.com/news/a.html#x://y");
        check_resolve(b, "//cdn.example.com/x?u=http://example.org/", "http://cdn.example.com/x?u=http://example.org/");
        check_resolve(b, q, q);
        /* typed addresses: http:// goes in front unless one is there already */
        CHECK(url_has_scheme("http://www.example.com/") == 7);
        CHECK(url_has_scheme("HTTPS://www.example.com/") == 8);
        CHECK(url_has_scheme("gopher://example.org/") == 9);
        CHECK(!url_has_scheme("www.example.com/get?url=http://example.org/"));
        CHECK(!url_has_scheme("www.example.com#http://example.org/"));
        CHECK(!url_has_scheme("proxy.example:5001"));
        CHECK(!url_has_scheme("/a?u=http://example.org/"));
        url_strip_login(strcpy(out, "http://joe@www.example.com/get?url=http://example.org/"));
        CHECK(!strcmp(out, "http://www.example.com/get?url=http://example.org/"));
        url_strip_login(strcpy(out, "www.example.com/get?url=http://joe@example.org/"));
        CHECK(!strcmp(out, "www.example.com/get?url=http://joe@example.org/"));
    }
    /* domains that skip the proxy */
    CHECK(url_host_in("example.com", "example.com"));
    CHECK(url_host_in("www.Example.COM", "other.org, example.com"));
    CHECK(url_host_in("news.example.lan", ".lan"));
    CHECK(url_host_in("lan", ".lan"));
    CHECK(!url_host_in("badexample.com", "example.com"));
    CHECK(!url_host_in("example.com", "www.example.com"));
    CHECK(!url_host_in("example.com", ""));
    CHECK(!url_host_in("example.com", " , ."));
    /* addresses: only themselves, or a range that holds them; never a domain's suffix */
    CHECK(url_host_in("10.1.2.5", "10.1.2.5"));
    CHECK(!url_host_in("10.1.2.5", "2.5"));
    CHECK(!url_host_in("10.0.0.1", "0.1 0.0.1"));
    CHECK(!url_host_in("10.1.2.50", "10.1.2.5"));
    CHECK(url_host_in("172.16.5.5", "example.com 172.16.0.0/12"));
    CHECK(url_host_in("172.31.255.255", "172.16.0.0/12"));
    CHECK(!url_host_in("172.32.0.1", "172.16.0.0/12"));
    CHECK(url_host_in("192.168.1.20", "192.168.1.0/24"));
    CHECK(!url_host_in("192.168.2.20", "192.168.1.0/24"));
    CHECK(url_host_in("8.8.8.8", "0.0.0.0/0"));
    CHECK(url_host_in("10.1.2.3", "10.1.2.3/32"));
    CHECK(!url_host_in("10.1.2.3", "10.1.2.0/33 10.1.2.0/ 10.1.2.0/x 10.1.2.0/024"));
    CHECK(!url_host_in("1.2.3.4", ".lan, 1.2.3"));
    CHECK(!url_host_in("www.example.com", "1.2.3.4 0.0.0.0/0"));
    CHECK(url_host_in("1.2.3.4.example.com", "example.com"));
    CHECK(url_host_in("256.1.1.1", "256.1.1.1"));  /* not an address: a name, and it matches as one */
}

/* The layout as an image: text as bars, rules, borders, and image boxes */
static void save_layout(const Layout *L, const char *name, long rows)
{
    long w = L->width, i, k, y, x;
    unsigned char *px = calloc(w * rows, 1);
    char path[200];
    FILE *f;
#define DOT(X, Y) do { long _x = (X), _y = (Y); if (_x >= 0 && _x < w && _y >= 0 && _y < rows) px[_y * w + _x] = 1; } while (0)
    for (i = 0; i < L->nboxes; i++) {
        const Box *b = &L->boxes[i];
        for (x = b->x; x < b->x + b->w; x++) { DOT(x, b->y); DOT(x, b->y + b->h - 1); }
        for (y = b->y; y < b->y + b->h; y++) { DOT(b->x, y); DOT(b->x + b->w - 1, y); }
    }
    for (i = 0; i < L->nlines; i++) {
        const MLine *ln = &L->lines[i];
        for (k = ln->first; k < ln->first + ln->count; k++) {
            const Run *r = &L->runs[k];
            long base = ln->y + ln->ascent;
            if (r->kind == RUN_RULE) { for (x = r->x; x < r->x + r->width; x++) DOT(x, ln->y + ln->height / 2); continue; }
            if (r->kind == RUN_IMAGE) {
                long t = base - r->font;
                for (x = r->x; x < r->x + r->width; x++) { DOT(x, t); DOT(x, t + r->size - 1); }
                for (y = t; y < t + r->size; y++) { DOT(r->x, y); DOT(r->x + r->width - 1, y); DOT(r->x + (y - t) * r->width / r->size, y); }
                continue;
            }
            for (y = base - r->size * 3 / 4 + 1; y <= base; y++)
                for (x = r->x; x < r->x + r->width; x++) if (((x + y) & 1) || y == base) DOT(x, y);
        }
    }
    snprintf(path, sizeof path, "/tmp/out-layout-%s.pbm", name);
    if ((f = fopen(path, "wb"))) {
        fprintf(f, "P4\n%ld %ld\n", w, rows);
        for (y = 0; y < rows; y++) for (x = 0; x < w; x += 8) {
            unsigned char b = 0; int j;
            for (j = 0; j < 8; j++) if (x + j < w && px[y * w + x + j]) b |= 0x80 >> j;
            fputc(b, f);
        }
        fclose(f);
    }
    free(px);
}

static void test_fixture(const char *name)
{
    char path[200];
    long len;
    char *src;
    Doc d;
    Layout L;
    snprintf(path, sizeof path, "tests/fixtures/%s", name);
    if (!(src = slurp(path, &len))) { printf("skip %s\n", name); return; }
    CHECK(html_parse(&d, src, len) == 0);
    CHECK(layout_doc(&L, &d, &M, 496) == 0);
    printf("%-14s %6ld bytes: %5ld nodes, %5ld lines, %5ld runs, %4ld links, %3ld boxes, height %ld, \"%s\"\n",
           name, len, d.nnodes, L.nlines, L.nruns, L.nlinks, L.nboxes, L.height, d.title);
    {
        long i, widest = 0;
        for (i = 0; i < L.nruns; i++) if (L.runs[i].x + L.runs[i].width > widest) widest = L.runs[i].x + L.runs[i].width;
        printf("%14s widest run ends at %ld of 496\n", "", widest);
    }
    CHECK(L.nlines > 5 && L.nlinks > 3);
    save_layout(&L, name, 900);
    layout_free(&L);
    html_free(&d);
    free(src);
}

static void md5_is(const char *s, const char *want)
{
    unsigned char d[16];
    char got[33];
    int i;
    auth_md5((const unsigned char *)s, strlen(s), d);
    for (i = 0; i < 16; i++) sprintf(got + i * 2, "%02x", d[i]);
    if (strcmp(got, want)) { printf("FAIL md5(%s) = %s\n", s, got); failures++; }
}

static Challenge challenge(const char *v)
{
    Challenge c;
    memset(&c, 0, sizeof c);
    auth_challenge(v, strlen(v), &c);
    return c;
}

static void test_auth(void)
{
    Keyring k;
    Challenge c;
    Cred *cr;
    char out[600], b[64];
    md5_is("", "d41d8cd98f00b204e9800998ecf8427e");
    md5_is("The quick brown fox jumps over the lazy dog", "9e107d9d372bb6826bd81d3542a419d6");
    md5_is("12345678901234567890123456789012345678901234567890123456789012345678901234567890",
           "57edf4a22be3c955ac49da2e2107b67a");
    md5_is("1234567890123456789012345678901234567890123456789012345", "c9ccf168914a1bcfc3229f1948e67da0");
    CHECK(auth_base64((const unsigned char *)"Aladdin:open sesame", 19, b, sizeof b) == 28 &&
          !strcmp(b, "QWxhZGRpbjpvcGVuIHNlc2FtZQ=="));
    CHECK(auth_base64((const unsigned char *)"ab", 2, b, 4) == 0);   /* won't fit */

    c = challenge("Basic realm=\"Members\"");
    CHECK(c.scheme == AUTH_BASIC && !strcmp(c.realm, "Members"));
    c = challenge("Digest realm=\"testrealm@host.com\", qop=\"auth,auth-int\", nonce=\"dcd98b7102dd2f0e8b11d0f600bfb0c093\", "
                  "opaque=\"5ccc069c403ebaf9f0171e9517f40e41\"");
    CHECK(c.scheme == AUTH_DIGEST && c.qop && !c.sess && !strcmp(c.realm, "testrealm@host.com") &&
          !strcmp(c.opaque, "5ccc069c403ebaf9f0171e9517f40e41"));
    c = challenge("Digest realm=\"x\", nonce=\"n\", qop=\"auth-int\"");          /* can't answer */
    CHECK(c.scheme == AUTH_NONE);
    c = challenge("Digest realm=\"x\", nonce=\"n\", algorithm=SHA-256, Basic realm=\"y\"");  /* falls back */
    CHECK(c.scheme == AUTH_BASIC && !strcmp(c.realm, "y"));
    c = challenge("Basic realm=\"y\", Digest realm=\"x\", nonce=\"n\", algorithm=MD5-sess, stale=TRUE");
    CHECK(c.scheme == AUTH_DIGEST && c.sess && c.stale && !strcmp(c.realm, "x"));
    c = challenge("Basic realm=\"say \\\"hi\\\"\"");
    CHECK(!strcmp(c.realm, "say \"hi\""));
    c = challenge("Negotiate");
    CHECK(c.scheme == AUTH_NONE);

    /* RFC 2617's example, then the same nonce again, then RFC 2069 (no qop) */
    memset(&k, 0, sizeof k);
    c = challenge("Digest realm=\"testrealm@host.com\", qop=\"auth\", nonce=\"dcd98b7102dd2f0e8b11d0f600bfb0c093\", "
                  "opaque=\"5ccc069c403ebaf9f0171e9517f40e41\"");
    CHECK(auth_header(&c, "Mufasa", "Circle Of Life", 1, "GET", "/dir/index.html", "0a4f113b", out, sizeof out) > 0);
    CHECK(strstr(out, "response=\"6629fae49393a05397450978507c4ef1\"") && strstr(out, "nc=00000001") &&
          strstr(out, "opaque=\"5ccc069c403ebaf9f0171e9517f40e41\"") && !strncmp(out, "Digest username=\"Mufasa\"", 24));
    auth_header(&c, "Mufasa", "Circle Of Life", 2, "GET", "/dir/index.html", "0a4f113b", out, sizeof out);
    CHECK(strstr(out, "nc=00000002") != NULL);
    c.qop = 0;
    auth_header(&c, "Mufasa", "Circle Of Life", 1, "GET", "/dir/index.html", "0a4f113b", out, sizeof out);
    CHECK(strstr(out, "response=\"670fd8c2df070c60b045671b8b24ff02\"") && !strstr(out, "qop"));
    c.qop = c.sess = 1;
    auth_header(&c, "Mufasa", "Circle Of Life", 2, "GET", "/dir/index.html", "0a4f113b", out, sizeof out);
    CHECK(strstr(out, "response=\"d16df0df0d92cef8935129145e21b5e1\"") && strstr(out, "algorithm=MD5-sess"));
    {
        /* a uri as long as Mill takes: its own memory, not cut */
        static char uri[2048], big[2600];
        memset(uri, 'a', sizeof uri - 1);
        uri[0] = '/';
        CHECK(auth_header(&c, "Mufasa", "Circle Of Life", 1, "GET", uri, "0a4f113b", big, sizeof big) > 2047 &&
              strstr(big, uri) != NULL);
        CHECK(auth_header(&c, "Mufasa", "Circle Of Life", 1, "GET", uri, "0a4f113b", big, 2000) == 0);
    }

    /* Basic's header; the keyring by keys */
    c = challenge("Basic realm=\"WallyWorld\"");
    CHECK(auth_header(&c, "Aladdin", "open sesame", 1, "GET", "/", "", out, sizeof out) > 0 && !strcmp(out, "Basic QWxhZGRpbjpvcGVuIHNlc2FtZQ=="));
    cr = auth_save(&k, "http://example.com:80 \"WallyWorld\"\nhttp://example.com:80/members/ Basic", "Aladdin", "open sesame");
    CHECK(auth_find(&k, "http://example.com:80 \"WallyWorld\"") == cr && auth_find(&k, "http://example.com:80/members/ Basic") == cr);
    CHECK(!auth_find(&k, "http://example.com:80/members/") && !auth_find(&k, "http://example.com:80") && !auth_find(&k, ""));
    auth_save(&k, "proxy proxy.lab:8080 \"Squid\"", "me", "pw");
    CHECK(k.n == 2 && !strcmp(auth_find(&k, "proxy proxy.lab:8080 \"Squid\"")->user, "me"));
    /* saved again under one of its keys: replaces it */
    cr = auth_save(&k, "http://example.com:80/members/ Basic", "Bob", "x");
    CHECK(k.n == 2 && !auth_find(&k, "http://example.com:80 \"WallyWorld\"") && !strcmp(cr->user, "Bob"));
    auth_forget(&k, cr);
    CHECK(k.n == 1 && !auth_find(&k, "http://example.com:80/members/ Basic"));
    auth_clear(&k);
    CHECK(k.n == 0);
}

static void test_logins(void)
{
    Url u;
    char out[300];
    CHECK(url_parse("http://joe:p%40ss:w@Host.example:8080/a?b", &u) == 0);
    CHECK(!strcmp(u.user, "joe") && !strcmp(u.pass, "p@ss:w") && !strcmp(u.host, "Host.example") && u.port == 8080 &&
          !strcmp(upath(&u), "/a?b"));
    CHECK(url_parse("http://joe@host/", &u) == 0 && !strcmp(u.user, "joe") && !u.pass[0] && !strcmp(u.host, "host"));
    CHECK(url_parse("host/a@b", &u) == 0 && !u.user[0] && !strcmp(u.host, "host") && !strcmp(upath(&u), "/a@b"));
    strcpy(out, "http://joe:secret@host:81/a@b#c");
    url_strip_login(out);
    CHECK(!strcmp(out, "http://host:81/a@b#c"));
    CHECK(url_with_login("http://old:x@host/p#f", "j@e", "a:b/c d", out, sizeof out) == 0 &&
          !strcmp(out, "http://j%40e:a%3Ab%2Fc%20d@host/p#f"));
    CHECK(url_parse(out, &u) == 0 && !strcmp(u.user, "j@e") && !strcmp(u.pass, "a:b/c d"));
    CHECK(url_with_login("http://host/", "joe", "", out, sizeof out) == 0 && !strcmp(out, "http://joe@host/"));
    CHECK(url_with_login("http://host/", "joe", "pw", out, 12) == -1);
    CHECK(url_resolve("http://host/a/b", "http://u:p@other/x", out, sizeof out) == 0 && !strcmp(out, "http://u:p@other/x"));
}

static void test_referer(void)
{
    char out[300];
    CHECK(url_referer("http://www.example.com/a?q=1", "http://example.org/b", out, sizeof out) == 1 &&
          !strcmp(out, "http://www.example.com/a?q=1"));
    /* no name and password, and no fragment */
    CHECK(url_referer("http://joe:secret@www.example.com:8080/a@b?q#top", "http://example.org/", out, sizeof out) == 1 &&
          !strcmp(out, "http://www.example.com:8080/a@b?q"));
    CHECK(url_referer("http://joe@example.com/#x", "http://example.com/i.gif", out, sizeof out) == 1 &&
          !strcmp(out, "http://example.com/"));
    /* https: to https: goes, https: to anything else doesn't */
    CHECK(url_referer("https://example.com/s", "https://example.org/", out, sizeof out) == 1 && !strcmp(out, "https://example.com/s"));
    CHECK(url_referer("https://example.com/s", "http://example.org/", out, sizeof out) == 0);
    CHECK(url_referer("https://example.com/s", "mill://about", out, sizeof out) == 0);
    CHECK(url_referer("http://example.com/s", "https://example.org/", out, sizeof out) == 1);
    /* only a web page is a referrer: not Mill's own pages, files or other schemes */
    CHECK(url_referer("mill://config", "http://example.org/", out, sizeof out) == 0);
    CHECK(url_referer("file:///Disk/page.html", "http://example.org/", out, sizeof out) == 0);
    CHECK(url_referer("ftp://ftp.example.com/pub/", "http://example.org/", out, sizeof out) == 0);
    /* a long address goes whole, in a buffer of its own length */
    {
        static char page[1600], want[1600], big[1600];
        memset(page, 'a', 1500);
        memcpy(page, "http://u:p@example.com/", 23);
        strcpy(page + 1500, "#frag");
        sprintf(want, "http://example.com/%s", page + 23);
        want[strlen(want) - 5] = 0;
        CHECK(url_referer(page, "http://example.org/", big, (int)strlen(page) + 1) == 1 && !strcmp(big, want));
    }
    /* not whole addresses Mill knows */
    CHECK(url_referer("", "http://example.org/", out, sizeof out) == 0);
    CHECK(url_referer(NULL, "http://example.org/", out, sizeof out) == 0);
    CHECK(url_referer("example.com/a", "http://example.org/", out, sizeof out) == 0);
    CHECK(url_referer("view-source:http://example.com/", "http://example.org/", out, sizeof out) == 0);
    CHECK(url_referer("ftp://example.com/", "http://example.org/", out, sizeof out) == 0);
    /* too long, or more than one line */
    CHECK(url_referer("http://example.com/abcdef", "http://example.org/", out, 20) == 0);
    CHECK(url_referer("http://example.com/a\r\nX: y", "http://example.org/", out, sizeof out) == 0);
}

/* A GIF made here: 4 colors (white, black, gray, red), red transparent when transparent
   is set, the image's index at (x, y) from at(). Its LZW data is a clear code before
   every two pixels, so the codes stay 3 bits wide. */
static long make_gif(unsigned char *g, short w, short h, int transparent, int (*at)(int x, int y))
{
    static const unsigned char head[] = { 'G', 'I', 'F', '8', '9', 'a' };
    static const unsigned char pal[] = { 255, 255, 255, 0, 0, 0, 128, 128, 128, 255, 0, 0 };
    unsigned char data[4096];
    long n = 0, d = 0, i, bits = 0;
    int nbits = 0, x, y, k = 0;
    memcpy(g, head, 6); n = 6;
    g[n++] = (unsigned char)w; g[n++] = (unsigned char)(w >> 8);
    g[n++] = (unsigned char)h; g[n++] = (unsigned char)(h >> 8);
    g[n++] = 0x81; g[n++] = 0; g[n++] = 0;
    memcpy(g + n, pal, 12); n += 12;
    if (transparent) {
        static const unsigned char gce[] = { 0x21, 0xF9, 4, 1, 0, 0, 3, 0 };
        memcpy(g + n, gce, 8); n += 8;
    }
    g[n++] = 0x2C;
    g[n++] = 0; g[n++] = 0; g[n++] = 0; g[n++] = 0;
    g[n++] = (unsigned char)w; g[n++] = (unsigned char)(w >> 8);
    g[n++] = (unsigned char)h; g[n++] = (unsigned char)(h >> 8);
    g[n++] = 0;
    g[n++] = 2;     /* minimum code size */
#define CODE(c) do { bits |= (long)(c) << nbits; nbits += 3; while (nbits >= 8) { data[d++] = (unsigned char)bits; bits >>= 8; nbits -= 8; } } while (0)
    for (y = 0; y < h; y++)
        for (x = 0; x < w; x++) {
            if (k++ % 2 == 0) CODE(4);
            CODE(at(x, y));
        }
    CODE(5);
    if (nbits) data[d++] = (unsigned char)bits;
#undef CODE
    for (i = 0; i < d; i += 255) {
        long c = d - i > 255 ? 255 : d - i;
        g[n++] = (unsigned char)c;
        memcpy(g + n, data + i, c); n += c;
    }
    g[n++] = 0;
    g[n++] = 0x3B;
    return n;
}

/* 2x2 checks of transparent red and black */
static int checks(int x, int y) { return (x / 2 + y / 2) % 2 ? 1 : 3; }
static int all_black(int x, int y) { (void)x; (void)y; return 1; }

static int bit_at(const unsigned char *b, short row_bytes, int x, int y) { return (b[(long)y * row_bytes + x / 8] >> (7 - x % 8)) & 1; }

static void test_transparent(void)
{
    unsigned char gif[8192];
    long len;
    Image b;
    int x, y, ok;
    short scale;
    /* at its own size and twice it, each pixel's mask follows its source pixel */
    len = make_gif(gif, 8, 4, 1, checks);
    for (scale = 1; scale <= 2; scale++) {
        CHECK(image_decode(gif, len, 8 * scale, 4 * scale, &b, NULL, NULL) == 0 && b.mask_h);
        if (!b.mask_h) continue;
        ok = 1;
        for (y = 0; y < b.h; y++)
            for (x = 0; x < b.w; x++) {
                int covered = checks(x / scale, y / scale) != 3;
                if (bit_at(*b.mask_h, b.row_bytes, x, y) != covered || bit_at(*b.bits_h, b.row_bytes, x, y) != covered) ok = 0;
            }
        CHECK(ok);
        image_free(&b);
        CHECK(!b.bits_h && !b.mask_h);
    }
    /* half size: each target pixel is its nearest source pixel, in the mask and the bits */
    CHECK(image_decode(gif, len, 4, 2, &b, NULL, NULL) == 0 && b.mask_h);
    if (b.mask_h) {
        ok = 1;
        for (y = 0; y < b.h; y++)
            for (x = 0; x < b.w; x++) {
                int covered = checks(2 * x, 2 * y) != 3;
                if (bit_at(*b.mask_h, b.row_bytes, x, y) != covered || (!covered && bit_at(*b.bits_h, b.row_bytes, x, y))) ok = 0;
            }
        CHECK(ok);
    }
    image_free(&b);
    /* no transparent color, or one no pixel uses: no mask */
    len = make_gif(gif, 8, 4, 0, checks);
    CHECK(image_decode(gif, len, 8, 4, &b, NULL, NULL) == 0 && b.bits_h && !b.mask_h);
    image_free(&b);
    len = make_gif(gif, 8, 4, 1, all_black);
    CHECK(image_decode(gif, len, 8, 4, &b, NULL, NULL) == 0 && b.bits_h && !b.mask_h);
    image_free(&b);
}

/* Every node within the page's text and attributes, and joined up within the page */
static int doc_whole(const Doc *d)
{
    long i;
    for (i = 0; i < d->nnodes; i++) {
        const Node *n = NODE(d, i);
        if (n->parent >= d->nnodes || n->first >= d->nnodes || n->next >= d->nnodes ||
            (n->attrs >= 0 && (n->attrs >> ATTR_SHIFT) >= d->attr_chunks)) return 0;
        if (n->tag == TAG_TEXT && (n->text < 0 || n->len < 0 || n->text + n->len > d->text_len)) return 0;
    }
    return 1;
}

/* Every line's runs there, every run's text, link, and every link and anchor's name */
static int layout_whole(const Layout *L, const Doc *d)
{
    long i;
    for (i = 0; i < L->nlines; i++)
        if (L->lines[i].first < 0 || L->lines[i].first + L->lines[i].count > L->nruns) return 0;
    for (i = 0; i < L->nruns; i++) {
        const Run *r = &L->runs[i];
        if (r->kind == RUN_TEXT && r->text + r->len > d->text_len) return 0;
        if (r->kind == RUN_GEN && r->text + r->len > L->gen_len) return 0;
        if (r->link < 0 || r->link > L->nlinks) return 0;
    }
    for (i = 0; i < L->nlinks; i++) if (!L->links[i]) return 0;
    for (i = 0; i < L->nanchors; i++) if (!L->anchors[i].name) return 0;
    return 1;
}

/* Out of memory at each allocation in turn, once or from then on: the core says so, and
   what it has made so far holds together, for Mill to show as far as it got */
static void test_out_of_memory(void)
{
    static const char form[] = "<FORM><SELECT NAME=a><OPTION>x<OPTION SELECTED>y</SELECT><INPUT NAME=b VALUE=c>"
                               "<TEXTAREA NAME=d>e</TEXTAREA><ISINDEX></FORM>";
    unsigned char gif[8192];
    long len, total, k, gif_len;
    int rest, parsed, laid, all_ok = 1, image_ok = 1, forms_ok = 1;
    char *src = slurp("tests/fixtures/story.html", &len);
    Doc d;
    Layout L;
    Forms F;
    Image b;
    if (!src) { printf("skip out of memory\n"); return; }
    allocs = 0;
    CHECK(html_parse(&d, src, len) == 0 && layout_doc(&L, &d, &M, 496) == 0);
    total = allocs;
    layout_free(&L);
    html_free(&d);
    for (rest = 0; rest <= 1; rest++)
        for (k = 0; k < total; k++) {
            allocs = 0; fail_at = k; fail_rest = rest;
            parsed = html_parse(&d, src, len);
            laid = d.nnodes ? layout_doc(&L, &d, &M, 496) : 0;
            fail_at = -1;
            if (parsed && parsed != -1) all_ok = 0;
            if (laid && laid != -1) all_ok = 0;
            if (!doc_whole(&d) || (d.nnodes && !layout_whole(&L, &d))) all_ok = 0;
            if (d.nnodes) { layout_hit(&L, 100, 50); layout_free(&L); }
            html_free(&d);
        }
    CHECK(all_ok);
    free(src);

    /* forms */
    allocs = 0;
    CHECK(html_parse(&d, form, strlen(form)) == 0 && forms_build(&F, &d) == 0);
    forms_free(&F);
    html_free(&d);
    total = allocs;
    for (k = 0; k < total; k++) {
        allocs = 0; fail_at = k; fail_rest = 1;
        memset(&F, 0, sizeof F);
        if (html_parse(&d, form, strlen(form)) == 0 && forms_build(&F, &d) == 0) forms_ok = 0;
        fail_at = -1;
        forms_free(&F);
        html_free(&d);
    }
    CHECK(forms_ok);

    /* images: nothing made, and IMAGE_NO_MEMORY rather than bad data */
    gif_len = make_gif(gif, 8, 4, 1, checks);
    allocs = 0;
    CHECK(image_decode(gif, gif_len, 16, 8, &b, NULL, NULL) == 0 && b.mask_h);
    image_free(&b);
    total = allocs;
    for (k = 0; k < total; k++) {
        allocs = 0; fail_at = k; fail_rest = 1;
        if (image_decode(gif, gif_len, 16, 8, &b, NULL, NULL) != IMAGE_NO_MEMORY || b.bits_h || b.mask_h) image_ok = 0;
        fail_at = -1;
        image_free(&b);
    }
    CHECK(image_ok);
}

/* Form state kept for Back: what's kept, what never is, and putting it back */
static void test_form_state(void)
{
    static const char page[] =
        "<FORM><INPUT NAME=q VALUE=a><INPUT TYPE=password NAME=p><INPUT TYPE=hidden NAME=h VALUE=x>"
        "<INPUT TYPE=checkbox NAME=c><INPUT TYPE=radio NAME=r VALUE=1 CHECKED><INPUT TYPE=radio NAME=r VALUE=2>"
        "<SELECT NAME=s><OPTION>one<OPTION>two<OPTION>three</SELECT>"
        "<SELECT NAME=m MULTIPLE><OPTION>a<OPTION SELECTED>b</SELECT>"
        "<TEXTAREA NAME=t>old</TEXTAREA><INPUT TYPE=file NAME=f><INPUT NAME=d DISABLED></FORM>"
        "<FORM><INPUT NAME=q></FORM>";
    /* the same page with a field added at the start of the first form, and one renamed */
    static const char changed[] =
        "<FORM><INPUT NAME=new><INPUT NAME=q VALUE=a></FORM><FORM><INPUT NAME=query></FORM>";
    static const char text[] = "hello & = : 100%\r\nline two";
    Doc d, d2;
    Forms F, G;
    char *state, *big;
    long i;
    CHECK(html_parse(&d, page, strlen(page)) == 0 && forms_build(&F, &d) == 0 && F.n == 12);
    CHECK(forms_save(&F, &d) == NULL);  /* nothing changed: nothing kept */
    forms_set_value(&F.fields[0], text);
    forms_set_value(&F.fields[1], "secret");
    forms_set_value(&F.fields[9], "Disk:Folder:file");
    forms_set_value(&F.fields[10], "can't");
    forms_click(&F, &d, 3);
    forms_click(&F, &d, 5);
    F.fields[6].selected[0] = 0; F.fields[6].selected[2] = 1;
    F.fields[7].selected[0] = 1;
    forms_set_value(&F.fields[8], "new\rtext");
    forms_set_value(&F.fields[11], "two");
    state = forms_save(&F, &d);
    CHECK(state && !strstr(state, "secret") && !strstr(state, "Disk") && !strstr(state, "can't") && !strchr(state, '\r'));
    /* back onto the same page, fresh */
    CHECK(forms_build(&G, &d) == 0);
    forms_restore(&G, &d, state);
    CHECK(!strcmp(G.fields[0].value, text) && !strcmp(G.fields[8].value, "new\rtext") && !strcmp(G.fields[11].value, "two"));
    CHECK(G.fields[3].checked && !G.fields[4].checked && G.fields[5].checked);
    CHECK(!G.fields[6].selected[0] && G.fields[6].selected[2] && G.fields[7].selected[0] && G.fields[7].selected[1]);
    CHECK(!strcmp(G.fields[1].value, "") && !strcmp(G.fields[9].value, "") && !strcmp(G.fields[10].value, ""));
    CHECK(!strcmp(G.fields[2].value, "x"));
    CHECK(forms_changed(&G, &d));
    /* saving what was put back gives the same */
    {
        char *again = forms_save(&G, &d);
        CHECK(again && !strcmp(again, state));
        free(again);
    }
    forms_free(&G);
    /* a page that changed: nothing lands on the wrong field */
    CHECK(html_parse(&d2, changed, strlen(changed)) == 0 && forms_build(&G, &d2) == 0 && G.n == 3);
    forms_restore(&G, &d2, state);
    CHECK(!strcmp(G.fields[0].value, "") && !strcmp(G.fields[1].value, "a") && !strcmp(G.fields[2].value, ""));
    forms_free(&G);
    html_free(&d2);
    /* the right form: the second form's q only goes to the second form's q */
    CHECK(html_parse(&d2, "<FORM></FORM><FORM><INPUT NAME=q></FORM>", 39) == 0 && forms_build(&G, &d2) == 0);
    forms_restore(&G, &d2, "0:1:0:q=yes");
    CHECK(!strcmp(G.fields[0].value, "yes"));
    forms_restore(&G, &d2, "0:0:0:q=no");
    CHECK(!strcmp(G.fields[0].value, "yes"));
    forms_free(&G);
    html_free(&d2);
    /* nonsense is left alone */
    CHECK(forms_build(&G, &d) == 0);
    forms_restore(&G, &d, "junk&0:&:0:q&99:0:0:q=x&0:0:3:q=1&3:0:3:c=2&6:0:10:s=01&6:0:10:s=0x1&0:0:0:q=%4");
    CHECK(!strcmp(G.fields[0].value, "%4") && !G.fields[3].checked && !G.fields[6].selected[2]);
    forms_free(&G);
    free(state);
    /* more than FORMS_STATE_MAX: none of it */
    big = malloc(FORMS_STATE_MAX + 2);
    for (i = 0; i < FORMS_STATE_MAX + 1; i++) big[i] = 'x';
    big[i] = 0;
    forms_set_value(&F.fields[8], big);
    CHECK(forms_save(&F, &d) == NULL);
    big[FORMS_STATE_MAX - 200] = 0;
    forms_set_value(&F.fields[8], big);
    CHECK((state = forms_save(&F, &d)) != NULL && strlen(state) <= FORMS_STATE_MAX);
    free(state);
    free(big);
    /* out of memory: nothing, and nothing left over */
    for (i = 0; i < 40; i++) {
        allocs = 0; fail_at = i; fail_rest = 1;
        state = forms_save(&F, &d);
        fail_at = -1;
        free(state);
    }
    forms_free(&F);
    html_free(&d);
}

/* Check for updates: reading latest.txt, and which version is newer */
static void test_update(void)
{
    static const char site[] = "http://mill.1in1e6.com/";
    static const char good[] = "1.10.2\nhttp://mill.1in1e6.com/download/Mill-1.10.2.bin\nFaster tables.\nA <b>bold</b> & new look.\n";
    static const char crlf[] = "\r\n  1.9.1  \r\n\r\nHTTP://Mill.1in1e6.com/Mill.bin\r\n\r\nOne.\r\n\r\n\r\nTwo.\r\n";
    static const char cr[] = "2.0\rhttp://mill.1in1e6.com/\r\xE9t\xE9";
    Update u;
    char big[UPDATE_MAX_BYTES + 2], out[64];
    long i;
#define PARSE(t) update_parse(t, strlen(t), site, &u)
    /* the site a file's address is on */
    CHECK(update_site("http://mill.1in1e6.com/latest.txt", out, sizeof out) == 0 && !strcmp(out, site));
    CHECK(update_site("http://files/Tests/Mill/latest.txt", out, sizeof out) == 0 && !strcmp(out, "http://files/"));
    CHECK(update_site("http://example.com:8080", out, sizeof out) == 0 && !strcmp(out, "http://example.com:8080/"));
    CHECK(update_site("example.com/latest.txt", out, sizeof out) == -1);
    CHECK(update_site("http:///latest.txt", out, sizeof out) == -1);
    CHECK(update_site("http://example.com/x", out, 10) == -1);
    /* good files */
    CHECK(PARSE(good) == 0 && !strcmp(u.version, "1.10.2") && !strcmp(u.link, "http://mill.1in1e6.com/download/Mill-1.10.2.bin") &&
          u.nnotes == 2 && !strcmp(u.notes[1], "A <b>bold</b> & new look."));
    CHECK(PARSE(crlf) == 0 && !strcmp(u.version, "1.9.1") && !strcmp(u.link, "HTTP://Mill.1in1e6.com/Mill.bin") &&
          u.nnotes == 2 && !strcmp(u.notes[0], "One.") && !strcmp(u.notes[1], "Two."));
    /* any path on the site; Latin-1 shows as Mac Roman */
    CHECK(PARSE(cr) == 0 && !strcmp(u.link, site) && u.nnotes == 1 && !strcmp(u.notes[0], "\x8Et\x8E"));
    /* a test copy's own site */
    CHECK(update_parse("1.9\nhttp://files/Tests/Mill.bin", strlen("1.9\nhttp://files/Tests/Mill.bin"), "http://files/", &u) == 0);
    CHECK(update_parse("1.9\nhttp://mill.1in1e6.com/Mill.bin", strlen("1.9\nhttp://mill.1in1e6.com/Mill.bin"), "http://files/", &u) == UPDATE_OFF_SITE);
    /* a link anywhere else, or none, or one that could break out of the page: an error */
    CHECK(PARSE("1.9") == UPDATE_OFF_SITE);
    CHECK(PARSE("1.9\nhttp://example.com/Mill.bin\n") == UPDATE_OFF_SITE);
    CHECK(PARSE("1.9\nhttps://mill.1in1e6.com/Mill.bin\n") == UPDATE_OFF_SITE);
    CHECK(PARSE("1.9\nhttp://mill.1in1e6.com.example.com/Mill.bin\n") == UPDATE_OFF_SITE);
    CHECK(PARSE("1.9\nhttp://mill.1in1e6.com@example.com/\n") == UPDATE_OFF_SITE);
    CHECK(PARSE("1.9\nhttp://mill.1in1e6.com\n") == UPDATE_OFF_SITE);
    CHECK(PARSE("1.9\nhttp://mill.1in1e6.com/\"><b>.bin\n") == UPDATE_OFF_SITE);
    CHECK(PARSE("1.9\nhttp://mill.1in1e6.com/a b.bin\n") == UPDATE_OFF_SITE);
    CHECK(PARSE("1.9\njavascript:alert(1)\n") == UPDATE_OFF_SITE);
    /* not a version */
    CHECK(PARSE("") == UPDATE_NOT_FILE);
    CHECK(PARSE("\n\n") == UPDATE_NOT_FILE);
    CHECK(PARSE("<HTML>Not found") == UPDATE_NOT_FILE);
    CHECK(PARSE("1\nhttp://mill.1in1e6.com/") == UPDATE_NOT_FILE);
    CHECK(PARSE("1.2.3.4") == UPDATE_NOT_FILE);
    CHECK(PARSE("1..2") == UPDATE_NOT_FILE);
    CHECK(PARSE("1.2a") == UPDATE_NOT_FILE);
    CHECK(PARSE("12345.1") == UPDATE_NOT_FILE);
    /* too long; too many change lines, and too long a one */
    for (i = 0; i < (long)sizeof big; i++) big[i] = i % 10 == 9 ? '\n' : 'x';
    memcpy(big, "1.9\nhttp://mill.1in1e6.com/\n", 28);
    CHECK(update_parse(big, UPDATE_MAX_BYTES + 1, site, &u) == UPDATE_NOT_FILE);
    CHECK(update_parse(big, UPDATE_MAX_BYTES, site, &u) == 0 && u.nnotes == UPDATE_MAX_NOTES);
    for (i = 28; i < 400; i++) big[i] = 'y';
    CHECK(update_parse(big, 404, site, &u) == 0 && u.nnotes == 1 && strlen(u.notes[0]) == UPDATE_MAX_NOTE);
    /* a link too long to keep whole isn't cut short */
    for (i = 27; i < 400; i++) big[i] = 'y';
    CHECK(update_parse(big, 404, site, &u) == UPDATE_OFF_SITE);
#undef PARSE
    /* comparing */
    CHECK(update_compare("1.10", "1.9") > 0);
    CHECK(update_compare("1.9", "1.10") < 0);
    CHECK(update_compare("1.9.1", "1.9") > 0);
    CHECK(update_compare("1.9", "1.9.0") == 0);
    CHECK(update_compare("1.9.1", "1.9.1") == 0);
    CHECK(update_compare("2.0", "1.99.99") > 0);
    CHECK(update_compare("1.10b2", "1.10") < 0);   /* a pre-release comes before its release */
    CHECK(update_compare("1.10b2", "1.9.5") > 0);
    CHECK(update_compare("1.10b2", "1.10b3") < 0);
    /* the decisions the About page makes: newer, the same, older */
    CHECK(update_compare("2.0", "1.9.2") > 0 && update_compare("1.9.2", "1.9.1") > 0 && update_compare("1.9.1", "1.9.1") == 0 && update_compare("1.9", "1.9.1") < 0);
}

static void test_format(void)
{
    char out[64];
    long a[4];
    a[0] = (long)"ftp"; a[1] = -42; a[2] = 255; a[3] = 'x';
    CHECK(mill_format(out, sizeof out, "%s:%d/%x%c%%", a) == 12 && !strcmp(out, "ftp:-42/ffx%"));
    a[0] = 7; a[1] = (long)"abcdef";
    CHECK(mill_format(out, sizeof out, "[%05ld][%-4.3s]", a) == 13 && !strcmp(out, "[00007][abc ]"));
    a[0] = -7;
    CHECK(mill_format(out, sizeof out, "%4d|%04d", (a[1] = -7, a)) == 9 && !strcmp(out, "  -7|-007"));
    a[0] = (long)"0123456789";
    CHECK(mill_format(out, 5, "%s", a) == 10 && !strcmp(out, "0123"));
    a[0] = 3; a[1] = (long)"GETTING";
    CHECK(mill_format(out, sizeof out, "%.*s /", a) == 5 && !strcmp(out, "GET /"));
    a[0] = 4000000000UL;
    CHECK(mill_format(out, sizeof out, "%lu", a) == 10 && !strcmp(out, "4000000000"));
    /* "4K of 4K" only when it's all in */
    CHECK(done_k(4000, 4000) == 4 && done_k(3999, 4000) == 3 && done_k(4095, 4096) == 3 && done_k(4096, 4096) == 4);
    CHECK(done_k(0, 4000) == 0 && done_k(1, 0) == 1 && done_k(5000, 4000) == 4);
}

static void test_macenc(void)
{
    unsigned char h[128], out[256];
    Hqx q;
    static const unsigned char runs[] = { 'a', 'a', 'a', 'a', 0x90, 'b' };
    CHECK(crc_ccitt(0, (const unsigned char *)"123456789", 9) == 0x31C3);
    macbinary_make(h, "Read Me", "TEXT", "ttxt", 0x0100, 300, 0, 1, 2);
    CHECK(h[0] == 0 && h[1] == 7 && !memcmp(h + 2, "Read Me", 7) && !memcmp(h + 65, "TEXTttxt", 8) && h[73] == 1 &&
          h[86] == 44 && h[85] == 1 && h[122] == 129 && h[123] == 129);
    CHECK(((h[124] << 8) | h[125]) == crc_ccitt(0, h, 124));
    /* BinHex: a run of four a's, a literal 0x90, and b */
    hqx_begin(&q, out, sizeof out);
    hqx_put(&q, runs, sizeof runs);
    hqx_finish(&q);
    out[q.len] = 0;
    CHECK(!strncmp((char *)out, "(This file must be converted with BinHex 4.0)\r\r:", 48) && out[q.len - 1] == ':');
    {
        /* the six-bit text back to bytes: a 0x90 0x04 0x90 0x00 b */
        static const char abc[] = "!\"#$%&'()*+,-012345689@ABCDEFGHIJKLMNPQRSTUVXYZ[`abcdefhijklmpqr";
        unsigned long bits = 0;
        int nbits = 0, k = 0;
        unsigned char got[8];
        const char *c;
        for (c = (char *)out + 48; *c != ':' && k < 8; c++) {
            bits = bits << 6 | (unsigned long)(strchr(abc, *c) - abc);
            if ((nbits += 6) >= 8) { nbits -= 8; got[k++] = (unsigned char)(bits >> nbits); }
        }
        CHECK(k >= 5 && got[0] == 'a' && got[1] == 0x90 && got[2] == 4 && got[3] == 0x90 && got[4] == 0 && got[5] == 'b');
    }
}

/* A System of 1-bit Times (9 10 12 14 18 24), with Web Fonts' Mill Serif (the ladder, 36 too,
   in plain and real bold) or with TrueType (Times, Times Bold, and Times Italic outlines; tt 2:
   a run of 10 point or less, Times Bold's left out, as sys_has does): 1 the System's strike,
   2 Web Fonts', 3 an outline in the style */
typedef struct { int pack, tt; } TFonts;
static int t_times(void *ctx, short n, int style)
{
    const TFonts *t = ctx;
    int ladder = n == 9 || n == 10 || n == 12 || n == 14 || n == 18 || n == 24;
    if (!style) {
        if (ladder || t->tt) return 1;
        return t->pack && n == 36 ? 2 : 0;
    }
    if (t->tt && (style == 2 || (style == 1 && t->tt == 1))) return 3;
    return t->pack && style == 1 && (ladder || n == 36) ? 2 : 0;
}
static int t_none(void *ctx, short n, int style) { (void)ctx; (void)n; (void)style; return 0; }

static void test_nearest_size(void)
{
    TFonts sys = { 0, 0 }, pack = { 1, 0 }, tt = { 0, 1 }, tt_small = { 0, 2 };
    int w;
    CHECK(font_pick(12, 0, t_times, &sys, &w) == 12 && w == 1);
    CHECK(font_pick(20, 0, t_times, &sys, &w) == 18 && w == 1);     /* 18 zoomed once: within an eighth */
    CHECK(font_pick(11, 0, t_times, &sys, &w) == 10 && w == 1);
    CHECK(font_pick(13, 0, t_times, &sys, &w) == 12 && w == 1);     /* 12 and 14 tie: the smaller */
    CHECK(font_pick(16, 0, t_times, &sys, &w) == 14 && w == 1);
    CHECK(font_pick(27, 0, t_times, &sys, &w) == 24 && w == 1);
    CHECK(font_pick(8, 0, t_times, &sys, &w) == 9 && w == 1);
    CHECK(font_pick(30, 0, t_times, &sys, &w) == 30 && w == 0);     /* 24 too far: the Font Manager scales */
    CHECK(font_pick(40, 0, t_times, &sys, &w) == 40 && w == 0);
    CHECK(font_pick(40, 0, t_times, &pack, &w) == 36 && w == 2);    /* Web Fonts' 36 */
    CHECK(font_pick(31, 0, t_times, &pack, &w) == 31 && w == 0);
    CHECK(font_pick(21, 0, t_times, &pack, &w) == 21 && w == 0);    /* 18 is 3 away, over 21/8 */
    CHECK(font_pick(24, 1, t_times, &sys, &w) == 24 && w == 1);     /* no bold: plain, made bold */
    CHECK(font_pick(20, 1, t_times, &sys, &w) == 18 && w == 1);
    CHECK(font_pick(24, 1, t_times, &pack, &w) == 24 && w == 2);    /* real bold beats exact plain */
    CHECK(font_pick(20, 1, t_times, &pack, &w) == 18 && w == 2);
    CHECK(font_pick(24, 3, t_times, &pack, &w) == 24 && w == 1);    /* no real bold italic: plain */
    CHECK(font_pick(24, 2, t_times, &tt, &w) == 24 && w == 3);      /* Times Italic's outline */
    CHECK(font_pick(27, 2, t_times, &tt, &w) == 27 && w == 3);
    CHECK(font_pick(24, 1, t_times, &tt, &w) == 24 && w == 3);      /* Times Bold's outline */
    CHECK(font_pick(27, 1, t_times, &tt, &w) == 27 && w == 3);
    CHECK(font_pick(11, 1, t_times, &tt, &w) == 11 && w == 3);
    CHECK(font_pick(10, 1, t_times, &tt_small, &w) == 10 && w == 1);    /* 10 and less: the bitmap, made bold */
    CHECK(font_pick(9, 1, t_times, &tt_small, &w) == 9 && w == 1);
    CHECK(font_pick(10, 2, t_times, &tt_small, &w) == 10 && w == 3);    /* italic: still its outline */
    CHECK(font_pick(13, 0, t_times, &tt, &w) == 13 && w == 1);
    CHECK(font_pick(20, 0, t_none, NULL, &w) == 20 && w == 0);      /* nothing: left to the Font Manager */
    CHECK(font_pick(20, 1, t_none, NULL, &w) == 20 && w == 0);
}

/* Mill Serif: Web Fonts' bitmaps (9 to 14, with bold and italic) and its outlines (18 to 72,
   every style), nothing else */
static int t_mill(void *ctx, short n, int style)
{
    (void)ctx;
    if ((n == 9 || n == 10 || n == 12 || n == 14) && style < 3) return 2;
    return n >= 18 && n <= 72 ? 4 : 0;
}

static void test_mill_sizes(void)
{
    int w;
    CHECK(font_pick(12, 0, t_mill, NULL, &w) == 12 && w == 2);
    CHECK(font_pick(12, 1, t_mill, NULL, &w) == 12 && w == 2);
    CHECK(font_pick(12, 3, t_mill, NULL, &w) == 12 && w == 2);     /* no real bold italic: QuickDraw's */
    CHECK(font_pick(18, 1, t_mill, NULL, &w) == 18 && w == 4);
    CHECK(font_pick(36, 3, t_mill, NULL, &w) == 36 && w == 4);
    CHECK(font_pick(16, 0, t_mill, NULL, &w) == 14 && w == 2);     /* never an outline under 18 */
    CHECK(font_pick(16, 1, t_mill, NULL, &w) == 14 && w == 2);
    CHECK(font_pick(17, 0, t_mill, NULL, &w) == 18 && w == 4);
    CHECK(font_pick(11, 0, t_mill, NULL, &w) == 10 && w == 2);
    CHECK(font_pick(80, 0, t_mill, NULL, &w) == 72 && w == 4);     /* past the outlines: the largest */
    CHECK(font_pick(8, 2, t_mill, NULL, &w) == 9 && w == 2);
}

/* Download resume: the part file's name, where the stream goes on, and what Save As does */
/* Client pull: Refresh's value, as Netscape took it, and the page's META tag */
static void test_refresh(void)
{
    char u[16];
    long s = -2;
    Doc d;
    const char *m;
#define RP(str) (refresh_parse(str, strlen(str), &s, u, sizeof u) == 1)
    CHECK(RP("30") && s == 30 && !u[0]);
    CHECK(RP(" 5 ;URL=next.html") && s == 5 && !strcmp(u, "next.html"));
    CHECK(RP("0; url = \"/a b\" ") && s == 0 && !strcmp(u, "/a b"));
    CHECK(RP("10, URL='x'") && s == 10 && !strcmp(u, "x"));
    CHECK(RP("2.5; other.html") && s == 2 && !strcmp(u, "other.html"));
    CHECK(refresh_parse("1; URL=a-long-address-not-cut", (long)strlen("1; URL=a-long-address-not-cut"), &s, u, sizeof u) == -1);
    CHECK(RP("7;") && s == 7 && !u[0]);
    CHECK(!RP("") && !RP("soon") && !RP("5 minutes") && !RP("; URL=x"));
    CHECK(RP("99999999999") && s >= 100000L && s < 1000000L);
#undef RP
    memset(&d, 0, sizeof d);
    CHECK(!html_parse(&d, "<HTML><HEAD><META HTTP-EQUIV=\"Content-Type\" CONTENT=\"text/html\">"
                          "<meta http-equiv=REFRESH content=\"15; URL=later.html\"></HEAD><BODY>Hi</BODY></HTML>", 147));
    m = refresh_meta(&d);
    CHECK(m && !strcmp(m, "15; URL=later.html"));
    html_free(&d);
    memset(&d, 0, sizeof d);
    CHECK(!html_parse(&d, "<META HTTP-EQUIV=Refreshing CONTENT=1><P>No", 43));
    CHECK(!refresh_meta(&d));
    html_free(&d);
}

static void test_resume(void)
{
    char out[32];
    unsigned char h[128];
    MacBinary mb;
    int dec;
    part_name("kit.zip", out);
    CHECK(!strcmp(out, "part.kit.zip"));
    part_name("A very long name for a file.sit", out);     /* 31: cut to 26 */
    CHECK(strlen(out) == 31 && !strcmp(out, "part.A very long name for a fil"));
    part_name("abcdefghijklmnopqrstuvwxyz", out);           /* 26 exactly */
    CHECK(!strcmp(out, "part.abcdefghijklmnopqrstuvwxyz"));
    part_name("", out);
    CHECK(!strcmp(out, "part."));
    CHECK(resume_ask(0, 1) == RESUME_FRESH && resume_ask(0, 0) == RESUME_FRESH);
    CHECK(resume_ask(1, 1) == RESUME_ASK && resume_ask(1, 0) == RESUME_REPLACE);
    CHECK(resume_appends(206) && !resume_appends(200) && !resume_appends(416));
    /* as it came: the data fork's length */
    CHECK(resume_at(NULL, "ZIP ", "SITx", 348160, 0, &mb, &dec) == 348160 && !dec);
    CHECK(resume_at(NULL, "ZIP ", "SITx", 100, 5, &mb, &dec) == -1);     /* forks, but not decoded now */
    /* MacBinary: 300 bytes of data (padded to 384), 1000 of resources; header 0-127 */
    macbinary_make(h, "Tool", "APPL", "TOOL", 0, 300, 1000, 1, 2);
    CHECK(resume_at(h, "APPL", "TOOL", 0, 0, &mb, &dec) == 128 && dec);
    CHECK(resume_at(h, "APPL", "TOOL", 200, 0, &mb, &dec) == 328 && dec);
    CHECK(resume_at(h, "APPL", "TOOL", 300, 0, &mb, &dec) == 512 && dec);       /* past the padding */
    CHECK(resume_at(h, "APPL", "TOOL", 300, 640, &mb, &dec) == 1152 && dec);
    CHECK(resume_at(h, "APPL", "TOOL", 300, 1000, &mb, &dec) == 1512 && dec);   /* all there */
    CHECK(resume_at(h, "APPL", "TOOL", 200, 10, &mb, &dec) == -1);              /* resources before the data's end */
    CHECK(resume_at(h, "APPL", "TOOL", 301, 0, &mb, &dec) == -1);               /* more than the header says */
    CHECK(resume_at(h, "APPL", "TOOL", 300, 1001, &mb, &dec) == -1);
    /* saved as it came (not decoded then): the stream's own bytes */
    CHECK(resume_at(h, "BINA", "????", 4096, 0, &mb, &dec) == 4096 && !dec);
    /* no data fork: the resources start at 128 */
    macbinary_make(h, "Font", "FFIL", "DMOV", 0, 0, 500, 1, 2);
    CHECK(resume_at(h, "FFIL", "DMOV", 0, 100, &mb, &dec) == 228 && dec);
    /* not MacBinary at all */
    memset(h, 'x', sizeof h);
    CHECK(resume_at(h, "TEXT", "ttxt", 77, 0, &mb, &dec) == 77 && !dec);
}

int main(void)
{
    test_nearest_size();
    test_image_fit();
    test_mill_sizes();
    test_format();
    test_macenc();
    test_inflate();
    test_charset();
    test_fixed_width();
    test_disabled();
    test_utf8();
    test_parse();
    test_parse_room();
    test_parse_chunks();
    test_layout();
    test_faces();
    test_zoom();
    test_zoom_out();
    test_size_ladder();
    test_rule_and_cell_height();
    test_pre_tabs();
    test_lists();
    test_progress();
    test_floats();
    test_vspace();
    test_bgcolor();
    test_filetypes();
    test_imagemaps();
    test_isindex();
    test_buttons();
    test_frames();
    test_cookies();
    test_cookie_file();
    test_cookie_clock();
    test_cookie_sizes();
    test_cookie_file_read();
    test_urls();
    test_long_urls();
    test_long_form();
    test_member_urls();
    test_auth();
    test_logins();
    test_referer();
    test_transparent();
    test_resume();
    test_refresh();
    test_out_of_memory();
    test_form_state();
    test_update();
    test_tables();
    test_html32();
    test_forms();
    test_textarea_lines();
    test_image("masthead-s.gif", 318, 57, 318, 57);
    test_image("partly.gif", 32, 32, 32, 32);
    test_image("partly.gif", 32, 32, 64, 64);
    test_image("rainier-t.jpg", 160, 120, 160, 120);
    test_image("rainier-t.jpg", 160, 120, 80, 60);
    test_fixture("front.html");
    test_fixture("weather.html");
    test_fixture("story.html");
    printf(failures ? "%d FAILED\n" : "all passed\n", failures);
    return failures != 0;
}
