#include <stdlib.h>
#include <string.h>

#include "frameset.h"

long frameset_of(const Doc *d)
{
    long i;
    for (i = 1; i < d->nnodes; i++) {
        const Node *n = NODE_AT(d, i);
        long up;
        if (n->tag != TAG_FRAMESET) continue;
        for (up = n->parent; up > 0 && NODE_AT(d, up)->tag == TAG_FRAMESET; up = NODE_AT(d, up)->parent) {}
        if (up <= 0) return i;
    }
    return -1;
}

/* How many sizes a ROWS or COLS value has */
static int count_sizes(const char *spec)
{
    int n = 1;
    if (!spec || !*spec) return 1;
    for (; *spec; spec++) if (*spec == ',') n++;
    return n > FRAMESET_MAX ? FRAMESET_MAX : n;
}

static const char *split_of(const Doc *d, const Node *n, char *cols)
{
    const char *rows = html_attr(d, n, "rows"), *c = html_attr(d, n, "cols");
    *cols = !rows && c;
    return rows ? rows : c;
}

static int items(const Doc *d, long node, short parent, FrameItem *out, int at, int max)
{
    const Node *n = NODE_AT(d, node);
    long k;
    int me = at, room;
    if (at >= max) return at;
    out[me].node = node;
    out[me].parent = parent;
    out[me].nkids = 0;
    out[me].cols = 0;
    at++;
    if (n->tag != TAG_FRAMESET) return at;
    room = count_sizes(split_of(d, n, &out[me].cols));
    for (k = n->first; k >= 0 && out[me].nkids < room && at < max; k = NODE_AT(d, k)->next) {
        short t = NODE_AT(d, k)->tag;
        if (t != TAG_FRAMESET && t != TAG_FRAME) continue;
        out[me].nkids++;
        at = items(d, k, (short)me, out, at, max);
    }
    return at;
}

int frameset_items(const Doc *d, long node, FrameItem *out, int max)
{
    return node < 0 || max < 1 ? 0 : items(d, node, -1, out, 0, max);
}

int frameset_sizes(const char *spec, long total, short *out, int max)
{
    long want[FRAMESET_MAX], fixed = 0, stars = 0, given = 0, left;
    char kind[FRAMESET_MAX];   /* 'p' pixels, '%' a percentage, '*' a share */
    int n = 0, i, last = -1;
    const char *p = spec ? spec : "";
    if (max > FRAMESET_MAX) max = FRAMESET_MAX;
    if (total < 0) total = 0;
    for (;;) {
        long v = 0;
        int digits = 0;
        while (*p == ' ') p++;
        while (*p >= '0' && *p <= '9') { if (v < 100000) v = v * 10 + (*p - '0'); p++; digits++; }
        if (*p == '.') { p++; while (*p >= '0' && *p <= '9') p++; }  /* fractions are dropped */
        while (*p == ' ') p++;
        if (n < max) {
            if (*p == '*') { kind[n] = '*'; want[n] = digits ? v : 1; }
            else if (*p == '%') { kind[n] = '%'; want[n] = v; }
            else if (digits) { kind[n] = 'p'; want[n] = v; }
            else { kind[n] = '*'; want[n] = 1; }     /* empty or unreadable: a share */
            n++;
        }
        while (*p && *p != ',') p++;
        if (!*p) break;
        p++;
    }
    /* pixels and percentages first */
    for (i = 0; i < n; i++) {
        if (kind[i] == '%') want[i] = want[i] * total / 100;
        if (kind[i] == '*') stars += want[i];
        else fixed += want[i];
    }
    if (stars && fixed <= total) {
        /* the stars share what's left */
        left = total - fixed;
        for (i = 0; i < n; i++)
            if (kind[i] == '*') { long s = left * want[i] / stars; want[i] = s; }
    } else {
        /* no stars, or too much asked: every pixel and percentage scaled to fit, the stars none */
        for (i = 0; i < n; i++) {
            if (kind[i] == '*') want[i] = 0;
            else want[i] = fixed ? want[i] * total / fixed : total / n;
        }
    }
    /* what rounding left over goes to the last star, or else to the last of them */
    for (i = 0; i < n; i++) {
        given += want[i];
        if (kind[i] == '*' || !(stars && fixed <= total)) last = i;
    }
    want[last] += total - given;
    for (i = 0; i < n; i++) out[i] = (short)(want[i] < 0 ? 0 : want[i] > 32000 ? 32000 : want[i]);
    return n;
}
