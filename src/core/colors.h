/* The page's colors in a layout (layout.h, PageColors), kept only on a Mac that draws in
   color. layout.c calls these only then, so on the Mac they're in a segment of their own
   that a black-and-white Mac never loads. */
#ifndef MILL_COLORS_H
#define MILL_COLORS_H

#include "html.h"
#include "layout.h"

/* A color ("#rrggbb", "rrggbb", or one of HTML's sixteen names) as 0xRRGGBB, or -1 for none
   or unknown: layout.c's, which it uses for dark cells in black and white too */
long layout_color(const char *v);

/* Start the page's colors, with BODY's (the attributes on d's root): 0, or -1 without
   the memory */
int colors_begin(PageColors *pc, const Doc *d);
/* A color's index, added if it's new; 0 for none or unknown, or with no room for more */
unsigned char colors_index(PageColors *pc, const char *v);
/* A parallel array kept as long as its list (cap entries): 0, or -1 without the memory */
int colors_keep(unsigned char **a, long *have, long cap);
/* Give back what the arrays grew beyond the page's runs and boxes */
void colors_fit(PageColors *pc, long nruns, long nboxes);
void colors_free(PageColors *pc);

#endif
