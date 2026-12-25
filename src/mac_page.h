/* A browser window, the frames it's divided into, and the page each frame shows. Every window
   has a tree of frames. An ordinary page is the one frame of its window, the whole view. A
   FRAMESET page divides its frame into rows or columns, each a frame of its own, and an IFRAME
   is a frame inside a page. The frames' own code (mac_frames.c) is in a segment of its own,
   which only a window with frames or IFRAMEs loads. */
#ifndef MILL_PAGE_H
#define MILL_PAGE_H

#include "core/form.h"
#include "core/html.h"
#include "core/image.h"
#include "core/layout.h"
#include "mac_local.h"
#include "mac_plugin.h"

#define HISTORY MILL_HISTORY_MAX    /* history_size() says how many are kept */
#define SCROLL 16                   /* a scroll bar's width, at every zoom */

/* One per distinct image on the page (the same SRC at the same size is fetched once) */
typedef struct {
    char *url;
    short aw, ah;       /* WIDTH and HEIGHT from the page, -1 when not given */
    char state;         /* IMAGE_WAITING, IMAGE_SHOWN, IMAGE_FAILED */
    Boolean owned;      /* its bits are its own, not the image memory's */
    Boolean unplaced;   /* shown, but the page hasn't made room for it yet: it gave no size */
    Image bm;
} PageImage;
enum { IMAGE_WAITING, IMAGE_SHOWN, IMAGE_FAILED };

/* How a frame scrolls. A window's own page always has its vertical scroll bar, as a Mac
   window does. A frame's are there when its page needs them (SCROLLING=AUTO), always
   (YES), or never (NO). */
enum { SCROLL_WINDOW, SCROLL_AUTO, SCROLL_YES, SCROLL_NO };

/* Page.targets: a link, AREA, or form has a TARGET (or BASE does); it's a FRAMESET; it has an IFRAME */
enum { TARGET_LINKS = 1, TARGET_FRAMESET = 2, TARGET_IFRAME = 4 };

struct Frame;

/* A page, laid out in its frame */
typedef struct Page {
    struct Frame *frame;        /* the frame it shows in */
    Doc doc;
    Layout lay;
    Forms forms;
    Boolean have_page;
    Rect view_r;                /* where it shows in the window, its scroll bars aside */
    Rect shown_r;               /* the part of view_r that can be seen: an IFRAME's page is cut off by its own */
    ControlHandle vscroll, hscroll;   /* NULL for none. hscroll shows only when the page is wider than the view */
    Boolean hbar, vbar;         /* which show */
    char scrolling;             /* SCROLL_WINDOW, ... */
    long scroll_y;              /* page pixels above the view */
    long scroll_x;              /* page pixels left of the view */
    short page_w;               /* how wide the laid-out page is */
    short scroll_scale;         /* page pixels per scroll bar unit (control values are 16-bit) */
    char margins;               /* MARGINWIDTH and MARGINHEIGHT were given */
    short margin_w, margin_h;
    char page_url[300];
    char page_owner[32];        /* the Plug-In that marked this page as its own, or "" */
    char page_login[256];       /* the key of the login it was fetched with, or "" */
    Plug *held;                 /* the Plug-In that made it, kept loaded while it shows */
    char *form_base;            /* form state brought back that had been sent, or NULL */
    PageImage *images;
    short nimages;
    short *image_of;            /* IMG node -> index in images + 1, or 0 */
    ControlHandle *area_bars;   /* each text area's scroll bar, by field, or NULL if it has none */
    Boolean relayout_due;       /* images came that need room, after a click stopped them */
    char targets;               /* what of frames it has: TARGET_LINKS, TARGET_FRAMESET, TARGET_IFRAME (the frames' code is needed) */
    struct Frame *iframes;      /* its IFRAMEs, niframes of them */
    short niframes;
    unsigned long refresh_at;   /* client pull: the TickCount to load again at, 0 for none */
    char refresh_url[300];      /* ...the address to load, "" for this page */
} Page;

/* A frame: a page, or a FRAMESET's rows or columns. A frame that's a FRAMESET of the page's
   own has no page; one whose page was a FRAMESET keeps that page for its address. */
typedef struct Frame {
    Page *page;
    struct Frame *kids;         /* a FRAMESET's rows or columns, nkids of them, or NULL */
    short nkids;
    struct Frame *parent;       /* the FRAMESET it's one of, or NULL */
    Page *holder;               /* an IFRAME's: the page it's in */
    long node;                  /* an IFRAME's node in that page */
    Rect r;                     /* where it is in the window */
    char *sizes;                /* a FRAMESET's ROWS or COLS */
    Boolean cols;               /* ...it divides into columns */
    short border;               /* the width of the borders between its kids */
    Boolean noresize;           /* NORESIZE: its borders can't be dragged */
    Boolean no_border;          /* FRAMEBORDER=0 */
    char *name;                 /* NAME, for TARGET, or NULL */
    char *src;                  /* SRC, as the FRAMESET gave it, resolved; Back comes back to it */
} Frame;

/* A browser window, its frames, and its pages */
typedef struct Browser {
    struct Browser *next;
    WindowPtr win;
    TEHandle url_te;
    TEHandle field_te;          /* typing in a text field or text area happens here */
    short loading;              /* how deep loading is: frames load one after another */
    Rect back_r, fwd_r, reload_r, mill_r, status_r;
    char status_text[128];
    Boolean status_up, status_held;  /* showing; held by the mouse on a link */
    long status_tick;                /* when it last changed */
    short mill_frame;
    long mill_tick;
    Frame root;                 /* the whole view */
    Page top;                   /* the window's own page, root's */
    Page *cur;                  /* the frame chosen last, by a click: the keys, Find, and Print act on its page */
    char *history[HISTORY];     /* see remember */
    short hist_len, hist_pos;
    long focus;                 /* the field being typed in, -1 for the address, or -2 for the page */
    long sel_a, sel_b;          /* with -2, the page's text selected: Doc.text offsets, either order */
    Boolean focus_shown;        /* the focused field was on screen at the last draw */
    Rect focus_clip;            /* and where */
} Browser;

extern Browser *br;     /* the window being worked on */
extern Page *pg;        /* the page being worked on, in br */
extern Boolean stopped; /* loading was stopped */
extern Boolean printing;       /* draw_page is drawing on paper */
extern Boolean coming_back;    /* load: Back or Forward, so the page's forms come back too */
extern short frames_in_use;    /* the frames' code has run since its segment last went (mac_frames.c) */

/* mac_main.c, for mac_frames.c */
Boolean load(const char *url, Boolean record, const char *from, const char *content_type, struct Body *body);
Page *page_new(Frame *f);
void page_drop(void);
void page_free(Page *p);
void place_frame(Frame *f, const Rect *r);
void relayout_page(Page *p);
void draw_page_in(Page *p);
void page_bars_draw(Page *p);
void page_geometry(void);
ControlHandle new_bar(void);
void show_scroll_bar(ControlHandle c, Boolean on);
const char *entry_where(const char *e);

/* mac_frames.c */
Boolean frames_build(void);
void frames_free(Frame *f);
void frames_split(Frame *f);
void frames_draw_borders(Frame *f);
Boolean frames_border_click(Frame *f, Point p);
void frames_load_kids(Frame *f);
void frames_find_iframes(void);
void frames_load_iframes(void);
void frames_place_iframes(void);
void frames_draw_iframe(const Run *r, short top);
void frames_park_iframes(Page *p);
Page *frames_target(const Run *r, long node);
void frames_where(char *out, int size);
Page *frames_page_of(const char *where);
void frames_history(short to);
Page *frames_page_at(Point p);
Boolean frames_rebar(void);
void frames_fixed_bars(void);

#endif
