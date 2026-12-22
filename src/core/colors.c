#include <stdlib.h>
#include <string.h>

#include "colors.h"

#define MAX_COLORS 256      /* with index 0, none */

int colors_begin(PageColors *pc, const Doc *d)
{
    const Node *root = &d->nodes[0];
    if (!(pc->rgb = malloc(MAX_COLORS * sizeof(long)))) return -1;
    pc->n = 1;
    pc->text = colors_index(pc, html_attr(d, root, "text"));
    pc->bg = colors_index(pc, html_attr(d, root, "bgcolor"));
    pc->link = colors_index(pc, html_attr(d, root, "link"));
    pc->vlink = colors_index(pc, html_attr(d, root, "vlink"));
    return 0;
}

unsigned char colors_index(PageColors *pc, const char *v)
{
    long rgb = layout_color(v);
    short i;
    if (rgb < 0) return 0;
    for (i = 1; i < pc->n; i++) if (pc->rgb[i] == rgb) return (unsigned char)i;
    if (pc->n >= MAX_COLORS) return 0;
    pc->rgb[pc->n] = rgb;
    return (unsigned char)pc->n++;
}

int colors_keep(unsigned char **a, long *have, long cap)
{
    unsigned char *q;
    if (*have >= cap) return 0;
    if (!(q = realloc(*a, cap))) return -1;
    *a = q;
    *have = cap;
    return 0;
}

/* (shrinking stays in place) */
static void shrink(void **p, long n, long size)
{
    void *q;
    if (*p && n > 0 && (q = realloc(*p, n * size))) *p = q;
}

void colors_fit(PageColors *pc, long nruns, long nboxes)
{
    shrink((void **)&pc->rgb, pc->n, sizeof(long));
    shrink((void **)&pc->runs, nruns, 1);
    shrink((void **)&pc->boxes, nboxes, 1);
    shrink((void **)&pc->backs, nruns, 1);
    if (pc->runs) pc->cap_runs = nruns;
    if (pc->backs) pc->cap_backs = nruns;
    if (pc->boxes) pc->cap_boxes = nboxes;
}

void colors_free(PageColors *pc)
{
    free(pc->rgb);
    free(pc->runs);
    free(pc->boxes);
    free(pc->backs);
    free(pc->seen);
}
