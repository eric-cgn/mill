/* Frames (Netscape 2's, and HTML 4.0's): a FRAMESET page divides the window into rows or
   columns, each a FRAME with a page of its own or another FRAMESET. This works out which
   frames a page has and how big each one is. The platform makes and draws them. */
#ifndef MILL_FRAMESET_H
#define MILL_FRAMESET_H

#include "html.h"

#define FRAMESET_MAX 16     /* the most rows or columns one FRAMESET has */

/* One FRAMESET or FRAME, in the order frameset_items gives them: a FRAMESET is followed by
   its children, each with its own children after it. parent is the index of the FRAMESET it's
   in, or -1. A FRAMESET's cols says it divides into columns (COLS), else rows (ROWS), and
   nkids is how many of its children follow. A FRAMESET with both ROWS and COLS is a grid: its
   item has grid set and divides into rows, and each row is an item of its own for the same
   node that divides into the columns, holding the next of its children. */
typedef struct {
    long node;
    short parent, nkids;
    char cols, grid;
} FrameItem;

/* The FRAMESET a page is made of, or -1 if it's an ordinary page. That's a FRAMESET with only
   other FRAMESETs around it. */
long frameset_of(const Doc *d);

/* The FRAMESET at node and everything in it, in out (at most max), and how many there are.
   A FRAMESET takes as many of its children as its ROWS or COLS has sizes for, and one with
   fewer children than sizes just has fewer. One with more than one size in both ROWS and COLS
   is a grid that fills its rows in turn, as Netscape and Internet Explorer did. With one size
   in either, it's just the other's rows or columns. */
int frameset_items(const Doc *d, long node, FrameItem *out, int max);

/* The rows' or columns' sizes, from a ROWS or COLS value such as "80,*,2*,20%", sharing total
   pixels. Pixels and percentages come first, and what's left is shared among the stars by
   their weights. Without stars, every size is scaled so they fill total. The sizes go in out
   (at most max), and it returns how many there are, at least 1. */
int frameset_sizes(const char *spec, long total, short *out, int max);

#endif
