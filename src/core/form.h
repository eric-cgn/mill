/* Forms: the state of each control on a page, and what submitting a form sends. */
#ifndef MILL_FORM_H
#define MILL_FORM_H

#include "html.h"

enum { FIELD_TEXT, FIELD_PASSWORD, FIELD_HIDDEN, FIELD_CHECKBOX, FIELD_RADIO, FIELD_SUBMIT, FIELD_RESET,
       FIELD_IMAGE, FIELD_FILE, FIELD_TEXTAREA, FIELD_SELECT, FIELD_BUTTON };

typedef struct {
    long node;          /* the INPUT, SELECT, TEXTAREA or BUTTON */
    long form;          /* its FORM, or -1 for a control outside any form */
    char type;
    char checked;       /* checkboxes and radio buttons */
    char multiple;      /* SELECT MULTIPLE */
    char disabled;      /* DISABLED (HTML 4.0): shown dimmed, can't be changed, isn't sent */
    char *value;        /* what's typed (text, password, textarea), a hidden value, or a chosen file's path */
    long *options;      /* SELECT: its OPTION nodes */
    char *selected;     /* SELECT: whether each option is chosen */
    short noptions;
    short size, maxlength, rows, cols;
    long scroll;        /* TEXTAREA: how far its text is scrolled up, in lines (the Mac side's), so it holds at every zoom */
} Field;

typedef struct { Field *fields; long n; } Forms;

/* Every control on the page, in document order, with its initial state. Returns 0 or -1. */
int forms_build(Forms *F, const Doc *d);
void forms_free(Forms *F);
/* The field for a control node, or -1 */
long forms_find(const Forms *F, long node);
/* Whether anything has been typed or chosen since the page came (or was reset) */
int forms_changed(const Forms *F, const Doc *d);
/* Back to the page's own values (a Reset button) */
void forms_reset(Forms *F, const Doc *d, long form);
int forms_set_value(Field *f, const char *value);
/* A click on a checkbox (toggles) or radio button (chosen, and the others of its name not) */
void forms_click(Forms *F, const Doc *d, long index);
/* A field's NAME, or NULL. It's read from the Doc each time, as the Doc's memory can move. */
const char *forms_name(const Doc *d, const Field *f);
/* What an OPTION shows */
void forms_option_label(const Doc *d, long option, char *out, int size);

/* What's been typed and chosen on a page, kept with its history entry so Back and
   Forward can bring it back: compact text, one entry per changed field (its place among
   the page's fields, its form's place among the page's forms, its type, name, and
   value). Text fields, text areas, checkboxes, radio buttons, and menus are kept;
   passwords, files, hidden fields, and disabled fields never are. malloc'd, or NULL when
   nothing has changed, it would be longer than FORMS_STATE_MAX (then nothing is kept),
   or memory ran out. */
#define FORMS_STATE_MAX 4096
char *forms_save(const Forms *F, const Doc *d);
/* Put kept state back. A field takes its entry only if its place, form, type, and name
   all still match (the page may have changed since); others are left as they are. */
void forms_restore(Forms *F, const Doc *d, const char *state);

/* One part of a multipart/form-data body: a field's name and text, as they're sent;
   or, for a file, its field's name and the file's Mac path ("Disk:Folder:File") */
typedef struct {
    char *name, *value;
    int file;
} FormPart;

typedef struct {
    char *data;         /* the query string (GET) or the request body (POST); "" for multipart */
    long len;
    int post, multipart;
    char boundary[40];
    const char *action; /* FORM ACTION as written ("" for the page itself) */
    FormPart *parts;    /* multipart: its parts, whose bytes are made as they're sent */
    int nparts;
} Submission;

/* What submitting the form sends, by the field that submitted it (a submit button or an
   image, at x,y), or -1 for Return in a text field. Text is sent as ISO 8859-1. Files
   aren't read: a multipart body is its parts (form_part_head). */
int forms_submit(const Forms *F, const Doc *d, long form, long by, short x, short y, Submission *out);

/* A part's head in the body: its boundary line and headers, and the blank line. For a
   file, filename and type are as it's sent (with .bin, application/macbinary...); for
   a field, NULL. Its length, or -1 if it won't fit. The part's contents follow, then
   CR LF; after the last part, form_end. */
long form_part_head(const Submission *s, const FormPart *p, const char *filename, const char *type, char *out, long size);
long form_end(const Submission *s, char *out, long size);
void submission_free(Submission *s);

#endif
