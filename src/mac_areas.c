/* Text areas' scroll bars, in a segment of their own (mill.segmap) that only a page with a
   text area loads: the Control Manager's own scroll bar, drawn by the page where the text
   area is and clipped to the part of the page that shows. */
#include <Multiverse.h>
#include <stdlib.h>
#include <string.h>

#include "mac_page.h"

short areas_in_use;

#define AWAY(c) SetRect(&(*(c))->contrlRect, -32000, -32000, -32000 + SCROLL, -32000 + 32)

/* The scroll bar of text area i, made the first time it's needed; NULL if there's no memory.
   It isn't shown to the Control Manager, which would draw it wherever it was last. */
static ControlHandle area_control(long i)
{
    Rect r;
    if (!pg->area_bars && !(pg->area_bars = calloc(pg->forms.n, sizeof(ControlHandle)))) return NULL;
    if (!pg->area_bars[i]) {
        SetRect(&r, -32000, -32000, -32000 + SCROLL, -32000 + 32);
        if ((pg->area_bars[i] = NewControl(br->win, &r, "\p", false, 0, 0, 0, scrollBarProc, i))) (*pg->area_bars[i])->contrlVis = 255;
    }
    return pg->area_bars[i];
}

/* Text area i's scroll bar, along the right of its box, for text scrolled up by top of height
   in a view of view pixels, line pixels a line. Its units are lines, and it's empty if the
   text all fits. The clip is the page's already. */
void areas_draw(long i, const Rect *box, long top, long height, long view, short line)
{
    ControlHandle c;
    long most = height > view ? (height - view + line - 1) / line : 0;
    areas_in_use = 1;
    if (!(c = area_control(i))) return;
    SetRect(&(*c)->contrlRect, box->right - SCROLL, box->top, box->right, box->bottom);
    (*c)->contrlMax = (short)(most > 32000 ? 32000 : most);
    top = (top + line - 1) / line;
    (*c)->contrlValue = (short)(top > (*c)->contrlMax ? (*c)->contrlMax : top < 0 ? 0 : top);
    (*c)->contrlHilite = br->win == FrontWindow() ? 0 : 255;
    Draw1Control(c);
}

/* The page's text area scroll bars, out of the way until it's drawn again: those it
   draws are put back where their text areas are */
void areas_park(void)
{
    long i;
    for (i = 0; i < pg->forms.n; i++) if (pg->area_bars[i]) AWAY(pg->area_bars[i]);
}

/* The page's text area scroll bars, active or not */
void areas_hilite(Boolean on)
{
    long i;
    RgnHandle save = clip_to(&pg->shown_r);
    for (i = 0; i < pg->forms.n; i++) if (pg->area_bars[i]) HiliteControl(pg->area_bars[i], on ? 0 : 255);
    unclip(save);
}

/* The page's text areas' scroll bars go, with its forms */
void areas_dispose(void)
{
    long i;
    for (i = 0; i < pg->forms.n; i++) if (pg->area_bars[i]) DisposeControl(pg->area_bars[i]);
    free(pg->area_bars);
    pg->area_bars = NULL;
}

/* The text area being typed in, scrolled to line top of its scroll bar */
static void area_to(long top)
{
    long now = (*br->field_te)->viewRect.top - (*br->field_te)->destRect.top, to = top * (*br->field_te)->lineHeight;
    RgnHandle save;
    if (to == now) return;
    save = clip_to(&br->focus_clip);
    TEScroll(0, (short)(now - to), br->field_te);
    unclip(save);
}

/* While the button is held on a text area's arrow or gray: a line, or a view less a line */
static pascal void area_action(ControlHandle c, short part)
{
    short v = GetControlValue(c), lines;
    Rect inner = (*br->field_te)->viewRect;
    lines = (inner.bottom - inner.top) / (*br->field_te)->lineHeight - 1;
    if (lines < 1) lines = 1;
    switch (part) {
    case inUpButton: v -= 1; break;
    case inDownButton: v += 1; break;
    case inPageUp: v -= lines; break;
    case inPageDown: v += lines; break;
    default: return;
    }
    SetControlValue(c, v);  /* kept between 0 and its maximum */
    area_to(GetControlValue(c));
}

/* A click at p, if it's on a text area's scroll bar in the part of the page that shows: the
   Mac's own scroll bar, a line at a time on the arrows, a view at a time on the gray, and with
   its thumb. The area takes the typing. True if it was on one. */
Boolean areas_click(Point p)
{
    ControlHandle c = NULL;
    RgnHandle save;
    short part = 0;
    long i;
    if (!PtInRect(p, &pg->shown_r)) return false;
    for (i = 0; i < pg->forms.n; i++)
        if ((c = pg->area_bars[i]) && PtInRect(p, &(*c)->contrlRect) && (part = TestControl(c, p))) break;
    if (i == pg->forms.n) return false;
    if (br->focus != i) {
        focus_field(i, NULL, false);
        TEAutoView(false, br->field_te);
        TESetSelect(0, 0, br->field_te);
        TEAutoView(true, br->field_te);
    }
    save = clip_to(&pg->shown_r);
    if (part == inThumb) {
        if (TrackControl(c, p, NULL)) area_to(GetControlValue(c));
    } else {
        TrackControl(c, p, (ControlActionUPP)area_action);
    }
    unclip(save);
    return true;
}
