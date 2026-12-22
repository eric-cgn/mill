/* MillPlugIn.h: how Mill and its Plug-Ins talk (interface kMillInterface, MillInterface.h).

   A Plug-In is a code resource of type 'MPlg' with its entry point at byte 0, in a
   file in the "Mill Plug-Ins" folder next to Mill. It provides protocols, formats,
   or both; or, in a font file, fonts (see Fonts, below).

   Interface: the file also has an 'MIfc' resource, ID 128, of 2 bytes: the interface
   it was built for, kMillInterface (MillInterface.h). MillPlugIn.r makes it. Mill reads
   it before it loads any code, and skips a file without it or with another number.

   A protocol is a URL scheme with its own heading and settings under Protocols on
   Mill's settings page. For each request it is given the whole HTTP request and
   writes back a whole HTTP response, like a small web server or proxy.

   A format reads a kind of file as it arrives, a piece at a time, and gives Mill
   a picture, HTML (elements), or a stream of other bytes (see Formats, below). It
   has its own heading under Formats.

   A Plug-In may also hold a picture stage, which makes and draws Mill's pictures
   in place of Mill's own 1-bit stage (see Picture stages, below).

   Rules for every compiler (MPW and CodeWarrior):
   - No int in this interface: short is 16 bits, long is 32.
   - Every call between Mill and a Plug-In uses the pascal convention.
   - Mill calls only the entry point, MillMain. A pointer to any other function
     inside a Plug-In must never reach Mill. (What GzData inflates comes back
     through the entry point too, as millGzOut.)
   - No static or global data that holds an address (a table of strings or
     functions): MPW's and CodeWarrior's code resources can't fix it up. Fill
     such tables in at run time (see Examples/Finger).
   - '\r' and '\n' are swapped in MPW C ('\n' is CR there), so
     write HTTP's CR LF as MILL_CRLF.
   - Pointers Mill passes stay valid for the call they come with, unless a
     comment below says otherwise.
   - Host functions marked "moves memory" may compact the heap, so don't hold
     dereferenced handles across them.

   License: a Plug-In file carries its license text in a resource named "License", ID 129:
   'TXGZ' (the text as a gzip file; Mill reads it with its own gzip code) or 'TEXT' (plain,
   CR line ends). Mill reads it only when it builds mill://license, which has a section for
   each Plug-In file (anchor: its name in lower case, spaces as hyphens), and
   mill://plugins links each Plug-In to its section. Finger's .r file shows a Rez 'read'.

   About: plugin://NAME/about is the Plug-In's About page, linked from mill://plugins. Make it
   yourself (set millHasAbout and answer the address), or put plain text in the file as
   'TEXT' 128 and Mill shows that instead: CR line ends, a blank line between paragraphs,
   lines that start with a space kept as lines. NAME should be the Plug-In's name in lower
   case with hyphens for spaces ("Internet Services" is internet-services).

   Lifetime: Mill opens each Plug-In at startup to read its MillInfo, then closes
   it and unloads its code. It opens the Plug-In again for its first request and
   keeps it loaded while any window shows a page it made or any request to it is
   running. When the last such window closes or goes elsewhere, Mill closes it
   and unloads its code again. Anything that has to outlast a close goes in
   settings (SetSetting), or with a connection Mill keeps (TcpKeep).

   Settings: each protocol lists its settings in MillProtocol, and each format in
   MillFormat. Mill shows them under that protocol's or format's heading, after its
   own "Enable" checkbox (SCHEME.enable or KEY.enable, on at first), checks them, and
   saves them; the Plug-In reads them with GetSetting. A protocol that's turned off is
   never loaded or called for, nor is a format. A protocol that can go through Mill's HTTP proxy
   lists the standard setting (kMillProxySetting) and, when it's on, answers
   with ProxyRequest instead of its own TCP.

   Parts of files: a request may carry "Range: bytes=first-last" (or "first-", to
   the end; RFC 2068 14.36), and only ever one range. A protocol that can seek
   answers 206 Partial Content with Content-Range and just those bytes; one that
   can't answers 200 with the whole file, as for no Range. A protocol that can seek
   says so on every file it sends whole: Content-Length and Accept-Ranges: bytes
   when it knows the size. FileHead writes each of these heads. It gives its
   blockSize in MillProtocol and lists kMillRandomAccessSetting: Mill reads parts
   only while that is on. */

#ifndef MILL_PLUGIN_H
#define MILL_PLUGIN_H

#include <Types.h>
#include <Quickdraw.h>

#include "MillInterface.h"      /* kMillInterface */

/* CR LF, the same with every compiler */
#define MILL_CRLF "\015\012"

/* Selectors, the first argument to MillMain */
enum {
    millOpen    = 0,    /* params: MillOpenParams */
    millClose   = 1,    /* params: NULL */
    millRequest = 2,    /* params: MillRequest */
    millPurge   = 3,    /* params: MillPurgeParams */
    millFormatBegin = 4,    /* params: MillFormatParams */
    millFormatData  = 5,    /* params: MillFormatParams */
    millFormatEnd   = 6,    /* params: MillFormatParams */
    millFormatPull  = 7,    /* params: MillFormatParams */
    millFont        = 8,    /* params: MillFontParams */
    millGzOut       = 9,    /* params: MillGzOutParams */
    millStage       = 10    /* params: MillStageParams */
};
/* A selector a Plug-In doesn't know is answered with millUnknown, so later
   versions of Mill can add selectors without breaking older Plug-Ins. */
enum { millUnknown = -4 };     /* unimpErr */
enum { millNoProxy = -30000 };  /* ProxyRequest with no proxy set */

/* The entry point, at byte 0 of the code resource. self is the Plug-In's own
   pointer: set by millOpen, then passed back on every call. */
typedef pascal OSErr (*MillMainProc)(short selector, void *params, void **self);

/* Kinds of setting */
enum {
    millText     = 0,       /* a line of text */
    millCheckbox = 1,       /* "yes" or "no" */
    millNumber   = 2,       /* a whole number from min to max */
    millChoice   = 3        /* one of choices */
};

/* One setting, shown as a row under its protocol's or format's heading. C strings.
   Saved in Mill Settings as SCHEME.KEY ("ftp.passive"), or a format's KEY.KEY
   ("png.crc"). */
typedef struct MillSetting {
    const char *key;        /* letters, digits, and _ */
    const char *label;      /* "Passive mode" */
    const char *note;       /* the short line under it; may be NULL */
    short kind;
    const char *dflt;       /* the value until it's changed */
    long min, max;          /* millNumber */
    const char *choices;    /* millChoice: separated by '|', "Binary|Text" */
} MillSetting;

/* The standard setting for going through Mill's HTTP proxy: a checkbox, key
   "proxy", shown as "Use HTTP Proxy" */
#define kMillProxySetting { "proxy", "Use HTTP Proxy", "Send URLs with HTTP verbs to the configured HTTP proxy", \
                           millCheckbox, "no", 0, 0, NULL }

/* The standard setting for reading parts of files (see Parts of files, above): a
   checkbox, key "random_access", shown as "Support Random Access", on ("yes") or off
   ("no") at first */
#define kMillRandomAccessSetting(dflt) { "random_access", "Support Random Access", \
                                         "Browse archives in place.", millCheckbox, dflt, 0, 0, NULL }

/* One protocol a Plug-In provides */
typedef struct MillProtocol {
    const char *scheme;     /* "ftp", lower case */
    const char *heading;    /* its heading under Protocols: "FTP" */
    const char *description;    /* under its Enable row: the protocol, and its version
                                   or RFC ("File Transfer Protocol (RFC 959)") */
    long blockSize;         /* parts of files: the most it reads well in one request, in
                               bytes (Mill asks for parts this size); 0 if it can't seek */
    short settingCount;
    const MillSetting *settings;
} MillProtocol;

/* ---- Formats --------------------------------------------------------------
   Mill picks a format by the reply's Content-Type. Only when there's none, or
   it's application/octet-stream, does it go by the address's extension (or, for
   file:, the Finder type). An explicit other type is never overridden.

   A run starts with millFormatBegin, when the reply's headers and its first bytes
   are in. Mill gives the input's size (-1 if not known), whether it's seekable,
   and its first bytes (up to 512; fewer only when that is all of it), and the
   format answers what Mill is to do with it (MillFormatParams.answer):
   - millShowNow: Data follows for each piece, from the start (the first bytes
     again), then End. A picture, HTML, a stream, or a member's bytes.
   - millBrowseNow: Mill shows the listing, or the member the address names.
     With pull set, the stream ends and Mill calls millFormatPull once; the format
     reads with ReadAt and Size (only when seekable). Without it, Data and End
     follow as for millShowNow.
   - millBrowseAfterSaving: it can't be browsed from here (an archive whose
     directory is at its end, from a stream).
     Mill offers to save it, then to browse the saved copy; reason, if set, says
     why (Mill says why when the source can't seek).
   - millSaveOnly: Mill saves it (Save As); an inline picture shows broken.
   End follows every Begin that returned noErr, whatever the answer.
   Format Plug-Ins are loaded for a run and unloaded when it ends.
   What a format writes during Begin is kept, and sent on once Mill has its answer
   and knows where the output goes; it's dropped if the output goes nowhere (Mill
   saves the input, or stops).

   Formats are known by key. A format with the key of one Mill already has
   replaces that one whole: its types, extensions, Finder types, Enable, and
   settings are the new one's. Mill's own come first, then the Plug-Ins folder's in
   its order; of several with one key, the last wins. mill://plugins says which
   replaced which.

   What a format gives (MillFormat.gives, one or more):
   - millGivesPicture: when it knows the picture's own size it calls PictureSize,
     and Mill answers with the size to draw at (both WIDTH and HEIGHT given: that;
     one: the other kept in proportion; neither: its own size; reduced to fit
     Mill's picture memory). It then gives pixels at its own size with
     PictureRect, in any order. Pixels say what they are: grays, or red, green,
     and blue. Give grays for a picture that has only grays, and Mill's picture
     stage makes them into what the screen shows: on a
     black-and-white Mac it scales them as grays and dithers the whole when the
     data ends. Mill keeps the picture only at the size it's drawn.
   - millGivesElements: HTML, written with Write as it goes. Begin may set outType
     to say its character set ("text/html; charset=macintosh"); Mill reads it so,
     where it would otherwise guess (a META tag, else UTF-8 if it is, else
     Latin-1). Mill shows it, but
     the original bytes stay the document (View Source, Save, Back, Reload), the
     HTML's relative addresses go by the original's, and it's never a page the
     Plug-In made (PlugInPage). Where only a picture will do (IMG, BACKGROUND,
     image maps), Mill asks for millGivesPicture only.
   - millGivesStream: other bytes, written with Write, whose type is
     MillFormatParams.outType, set by millFormatBegin. Mill passes them to the
     format for that type, and so on. Text a page shows takes its character set
     from outType too ("text/plain; charset=macintosh").
   - millGivesMembers: an archive. Mill makes the listing page from Entry calls,
     and a member is named in the address after "#/":
     http://host/kit.tar#/docs/readme.txt. Mill fetches the address without its
     fragment and gives the format the whole of it (url), and the member path
     meant for it (path): the fragment after "#/", %-decoded, up to any second '#'
     (an anchor in the member); for an archive inside another, what the outer one
     left. A path that is empty or ends in '/' asks for the listing: call Entry for
     every member (Mill shows those in the folder named). Any other path names a
     member: take names from it until one is a file, set rest to what's left (a
     pointer into path, "" if nothing), call Entry once for that member, then
     Write its bytes: its data fork, or with forks set (Mill sets it during that
     Entry call, to save the member as a Mac file) its data fork and then its
     resource fork. Mill gives the bytes to the format for the member's type, so
     an archive inside another continues the path. A member name with a ".." part
     is refused, never followed. */

enum {
    millGivesPicture  = 1L << 0,
    millGivesElements = 1L << 1,
    millGivesStream   = 1L << 2,
    millGivesMembers  = 1L << 3
};

/* One format a Plug-In reads */
typedef struct MillFormat {
    const char *key;        /* for its settings, KEY.SETTING: "gif"; one that's taken replaces
                               that format (see Formats) */
    const char *heading;    /* its heading under Formats: "GIF"; with millGivesMembers, Mill's
                               dialog calls it "a HEADING archive" */
    const char *description;    /* "Graphics Interchange Format (GIF87a, GIF89a)" */
    const char *types;      /* content types, first is its own, by spaces: "image/gif" */
    const char *extensions; /* by spaces, lower case, no dots: "gif" */
    const char *fileTypes;  /* Finder types, 4 characters, by spaces: "GIFf" */
    long gives;             /* millGives..., one or more */
    short settingCount;
    const MillSetting *settings;
} MillFormat;

/* Identifies one run in calls to the host */
typedef struct MillFormatRun *MillFormatRef;

/* Why a run ended early (MillFormatParams.cut) */
enum { millCutNone = 0, millCutStop = 1, millCutLimit = 2, millCutMemory = 3, millCutBroken = 4,
       millCutClosed = 5 /* the connection closed early (EndedEarly) */ };

/* millFormatBegin's answer (MillFormatParams.answer) */
enum { millShowNow = 0, millBrowseNow = 1, millBrowseAfterSaving = 2, millSaveOnly = 3 };

/* millFormatBegin, Data, End, and Pull: the same block each time */
typedef struct MillFormatParams {
    MillFormatRef ref;      /* for host calls (and Write: it's a MillReqRef too) */
    short format;           /* which of the Plug-In's formats, from 0 */
    const char *type;       /* the content type, with its parameters ("; charset=") */
    const char *url;        /* where it came from: the whole address, with its fragment */
    short width, height;    /* WIDTH and HEIGHT asked for; 0 if not given */
    long wants;             /* what Mill can use: millGives..., one or more */
    long size;              /* Begin: the input's length, -1 if not known */
    short seekable;         /* Begin: nonzero if ReadAt and Size work (and pull may be set) */
    const char *data;       /* Begin: the first bytes; Data: this piece */
    long len;
    short answer;           /* Begin, out: millShowNow... */
    short pull;             /* Begin, out: with millBrowseNow, millFormatPull instead of Data */
    char reason[100];       /* Begin, out: with millBrowseAfterSaving, why (a sentence), or "" */
    const char *path;       /* millGivesMembers: the member path for this format ("" lists) */
    const char *rest;       /* out: what's left of path after the member opened */
    unsigned long pos;      /* the member's Entry pos, when hasPos: a hint, checked by name */
    short hasPos;
    short forks;            /* set during the member's Entry: write both forks */
    short cut;              /* End: millCut..., if it ended early */
    char outType[64];       /* set by millFormatBegin: millGivesStream's type; millGivesElements'
                               "text/html; charset=...", or "" to let Mill guess */
    void *state;            /* the format's own, for this run: kept between calls */
} MillFormatParams;
/* millFormatData returns noErr to go on, millDone when it needs no more, or an
   error; millFormatEnd follows either way. millFormatPull returns noErr when it
   has listed or given the member, or an error (fnfErr: no such member). */
enum { millDone = 1 };

/* One member of an archive, for Entry. Strings are valid for the call. */
enum { millMemberFile = 0, millMemberFolder = 1, millMemberLink = 2 };
enum {
    millMemberMac = 1,      /* fileType, creator, finderFlags, dataLen, and rsrcLen are set */
    millMemberClosed = 2    /* listed, but it can't be opened (encrypted, or packed a way not read) */
};
typedef struct MillEntry {
    const char *name;       /* its path in the archive, '/' between folders, none at the end */
    short charset;          /* the name's bytes: millMacRoman, millLatin1, millCP437, millUTF8 */
    short kind;             /* millMemberFile, Folder, or Link */
    long size;              /* its length, -1 if not known */
    long packed;            /* its length in the archive, -1 if not known */
    unsigned long modified; /* seconds since 1904, 0 if not known */
    long mode;              /* Unix permission bits, -1 if none */
    const char *comment;    /* NULL if none */
    short flags;            /* millMember... */
    OSType fileType, creator;
    unsigned short finderFlags;
    long dataLen, rsrcLen;
    unsigned long pos;      /* the format's own: Mill hands it back to open this member */
} MillEntry;

/* ---- Fonts ----------------------------------------------------------------
   A font file (type 'FFIL' in the Plug-Ins folder, like Web Fonts) may also hold a
   Plug-In ('MPlg' 128 and 'MIfc' beside its fonts) that draws font families itself, from
   outlines of its own. Its MillInfo lists them (fontCount, fonts); a family of the same
   name in the file's FONDs gives the bitmaps. Mill opens it when a run of text first
   needs it and keeps it until Mill quits, or until memory is short. The font file's
   resources stay open all along: resFile is the font file's own. It draws only its own
   families, never the System's fonts, TrueType or not.

   The file may hold a second Plug-In, 'MPlg' 129, that Mill loads in place of the first
   when it draws in color. Web Fonts' Smooth Fonts is one, and it smooths the letters'
   edges. Mill asks only 'MPlg' 128 for the families. It has 'MPlg' 129 draw them from the
   size the Smooth text setting gives (General, on the Settings page) up to maxSize.

   Mill picks what draws each run of text, a size and a style at a time. In a font
   file's family (Mill Serif, Mill Mono): the Plug-In from minSize to maxSize, in every
   style; its bitmaps at their other sizes; any other size, the nearest of those. A run the
   Plug-In draws is measured and drawn with millFont in place of QuickDraw's text calls:
   - millFontOpen: get ready to draw font at size in face. An error if it can't (no
     memory): Mill uses the nearest bitmap then.
   - millFontWidth: text's width in pixels, as Draw would advance.
   - millFontDraw: draw text in the current port from pen, on the baseline, in mode
     (srcOr; srcBic for white text on a dark background at 1 bit), and give its
     width. In color it's given the text's color, the color behind it (the page's,
     or a table cell's), and the screen's depth.
   A face without outlines is the Plug-In's to make (Web Fonts: bold italic is the
   italic made bold, as QuickDraw makes it: one pixel wider). Mill draws underlines.
   millFontOpen also gives the size's ascent, descent, and leading, which Mill makes
   lines of; at a bitmap size, the bitmap's own (GetFontInfo). millPurge is a good
   time to free what it keeps of drawn letters. */

/* One family a Plug-In draws */
typedef struct MillFont {
    const char *name;       /* "Mill Serif" */
    short minSize, maxSize; /* the sizes it draws, in points (pixels per em) */
    short fixed;            /* nonzero if every letter is one width */
} MillFont;

enum { millFontOpen = 0, millFontWidth = 1, millFontDraw = 2 };

/* millFont */
typedef struct MillFontParams {
    short what;             /* millFontOpen, Width, or Draw */
    short font;             /* which of MillInfo's fonts, from 0 */
    short size;             /* in points */
    short face;             /* bold 1 and italic 2, as QuickDraw's */
    const unsigned char *text;  /* Width and Draw: Mac Roman */
    long len;
    Point pen;              /* Draw: where the baseline starts, in the port's coordinates */
    short mode;             /* Draw: srcOr or srcBic */
    long width;             /* out: Width and Draw */
    short ascent, descent, leading; /* out: Open, in pixels, as FontInfo's */
    /* Draw, when Mill draws in color: the text's color and the color behind it, and the
       main screen's depth in bits a pixel. Mill has set the port's foreground color to
       color, so a 1-bit letter drawn with srcOr (mode, then) comes out in it. On a
       black-and-white screen depth is 0, and mode says black or white. */
    RGBColor color, back;
    short depth;
} MillFontParams;

/* Flags in MillInfo */
enum {
    millHasAbout = 1L << 0, /* serves plugin://NAME/about */
    millHasStage = 1L << 1  /* holds a picture stage (see Picture stages) */
};

/* What a Plug-In tells Mill about itself, filled in by millOpen. Mill copies
   all of it, strings and tables, before millOpen's call returns, so they may
   point into the Plug-In's code or data. */
typedef struct MillInfo {
    const char *name;       /* NAME in plugin://NAME/ (see About above); unique, up to 31 characters */
    const char *version;    /* "1.0" */
    const char *copyright;
    const char *by;         /* who made it: "OneInAMillion Software" */
    const char *description;    /* what it provides, a line on mill://plugins */
    long flags;
    short protocolCount;
    const MillProtocol *protocols;
    short formatCount;
    const MillFormat *formats;
    short fontCount;        /* in a font file (see Fonts) */
    const MillFont *fonts;
} MillInfo;

/* Identifies one request in calls to the host; Mill's own, not to be looked into */
typedef struct MillRequestRef *MillReqRef;
/* An open TCP connection */
typedef long MillConn;
/* The most a kept connection's note (and its bye) may hold: TcpKeep */
#define kMillNoteMax 512
/* One inflate (GzBegin), and the memory it needs */
typedef struct MillGz *MillGzRef;
#define kMillGzMem 36864L

/* The functions Mill provides. Valid from millOpen until millClose. */
typedef struct MillHost {
    long size;              /* sizeof(MillHost) in this Mill; fields past it are missing */
    long version;           /* kMillInterface of this Mill */
    QDGlobals *qd;          /* Mill's QuickDraw globals */

    /* Memory: nonrelocatable blocks. NewMem moves memory and returns NULL if
       there's no room. */
    pascal void *(*NewMem)(long size);
    pascal void (*FreeMem)(void *p);

    /* The status line, and how far along a request is (total 0 if unknown) */
    pascal void (*Status)(MillReqRef r, const char *text);
    pascal void (*Progress)(MillReqRef r, long done, long total);
    /* Call during long work that isn't network I/O: spins the windmill, redraws
       windows, and checks Command-period. Returns nonzero if the person asked to
       stop. Moves memory. */
    pascal short (*Busy)(MillReqRef r);

    /* TCP through MacTCP. All of these wait, calling Busy as they go, and return
       userCanceledErr (-128) if the person stops. After that, they work for a
       few seconds more, to tidy up (FTP deletes a stopped upload's part), and
       then return userCanceledErr again. Mill closes any connections a request
       leaves open when it ends. All move memory. */
    pascal OSErr (*TcpOpen)(MillReqRef r, const char *host, unsigned short port, MillConn *conn);
    pascal OSErr (*TcpSend)(MillConn conn, const void *data, long len);
    /* *len: in, the room in buf; out, the bytes received, 0 when the other side
       has closed */
    pascal OSErr (*TcpRecv)(MillConn conn, void *buf, long *len);
    pascal void (*TcpClose)(MillConn conn);
    /* Wait for a connection from elsewhere (FTP's PORT): this Mac's address and
       the port Mill picked, to tell the other side. TcpAccept waits until it
       connects, then conn works like one from TcpOpen. */
    pascal OSErr (*TcpListen)(MillReqRef r, unsigned long *addr, unsigned short *port, MillConn *conn);
    pascal OSErr (*TcpAccept)(MillConn conn);

    /* Kept connections. Between requests each window may keep one idle connection,
       to its page's server, so the next page there needn't connect and log in again.
       The key is the address's scheme, host, and port, and login: a string the
       Plug-In makes from who it logged in as ("" for anonymous); Mill only
       compares it.
       TcpKept gives the window's kept connection for this address and login, with
       the note it was kept with (*noteLen: in, the room in note; out, its length),
       and it works like one from TcpOpen. fnfErr if there's none (*conn 0): open
       one with TcpOpen as usual.
       TcpKeep: when the request ends, keep conn instead of closing it, with a note
       of up to kMillNoteMax bytes (what state it's in: "logged in, in /pub") and
       bye, sent if Mill closes it later (FTP's "QUIT" CR LF), up to kMillNoteMax
       too. Call it once the conversation is at rest, nothing left unread. Mill
       keeps it only if the request ends without being stopped, and only for the
       window's page (an image's request may give back the kept connection it was
       given, but not keep a new one). TcpClose on it after cancels the keeping.
       Mill closes a kept connection after the idle time in its settings, when the
       window goes to another server or closes, on Clear Logins, and on Quit. One
       that the server has closed or spoken on meanwhile is never given out.
       If a kept connection fails before anything comes back on it, Mill asks the
       Plug-In again, once, with a new connection (GET only, never POST); whatever
       it wrote or said (Fail, AskLogin) the first time is dropped. */
    pascal OSErr (*TcpKept)(MillReqRef r, const char *login, MillConn *conn, void *note, long *noteLen);
    pascal void (*TcpKeep)(MillReqRef r, MillConn conn, const char *login, const void *note, long noteLen,
                           const void *bye, long byeLen);

    /* The response: status line, headers, blank line, then the body, in pieces
       of any size. Returns 0 when Mill wants no more (stopped, or over the page
       limit); finish up then. Moves memory. */
    pascal short (*Write)(MillReqRef r, const void *data, long len);

    /* Send this request to Mill's HTTP proxy (Settings, Protocols, HTTP) and
       write the proxy's answer as the response. Mill's http Plug-In does the
       sending. Returns millNoProxy if no proxy is set. Moves memory. */
    pascal OSErr (*ProxyRequest)(MillReqRef r);
    /* millNoProxy also when the proxy is off, or the host is one of its
       exclusions: go direct then. */

    /* A protocol's or a format's settings (by scheme, or by format key): those it
       lists, and any others it keeps for itself (not shown). GetSetting returns the
       value's length (the default if unchanged), or -1 if there's none. SetSetting
       moves memory. */
    pascal long (*GetSetting)(const char *scheme, const char *key, char *out, long size);
    pascal OSErr (*SetSetting)(const char *scheme, const char *key, const char *value);

    /* Mill's printf. Arguments go in an array, one long or pointer each, so
       every compiler agrees: %d %u %x take a long (an l is allowed), %s a
       string, %c a character; - and 0 flags, a width, and for %s a precision
       (%.*s: the length comes first in args).
       Format writes into out (always ended with 0) and returns the length it
       wanted; Printf writes to the response, like Write. */
    pascal long (*Format)(char *out, long size, const char *fmt, const long *args);
    pascal short (*Printf)(MillReqRef r, const char *fmt, const long *args);

    /* The head of a reply that carries a file of size bytes (-1 if unknown) as type,
       blank line and all (see Parts of files, above): 206 with Content-Range if the
       request asks for a part of it, else 200, and Content-Length and Accept-Ranges:
       bytes when the size is known. Returns 1 for a part, 0 for the whole; either way
       send the bytes *first to *last (-1 when the size is unknown: all there is). A
       range that starts past the end is ignored, as RFC 2068 has it. With type NULL
       it writes nothing, only says which bytes, to ask for them first (FTP's REST);
       then call it again with the type and the same size. Moves memory. */
    pascal short (*FileHead)(MillReqRef r, const char *type, long size, long *first, long *last);

    /* Helpers a Plug-In may use or ignore. Each returns the length written to
       out, or -1 if not found or it won't fit. */
    /* A header's value from the request, by name in any case */
    pascal long (*Header)(MillReqRef r, const char *name, char *out, long size);
    /* A field from a query string or form body (name=value&...), decoded to
       Mac Roman */
    pascal long (*FormField)(const char *form, long len, const char *name, char *out, long size);
    /* in, with < > & " made safe to put in HTML (for names that come from a server) */
    pascal long (*HtmlEscape)(const char *in, char *out, long size);
    /* Where the request came from (its Referer), as one of millFrom... */
    pascal short (*From)(MillReqRef r);
    /* %XX for what can't go in a URL path as it is (space, %, ", <, >, #, ?,
       and bytes outside ASCII); UrlDecode turns %XX back (in place is fine) */
    pascal long (*UrlEncode)(const char *in, char *out, long size);
    pascal long (*UrlDecode)(const char *in, char *out, long size);
    /* Base64 (RFC 2045), as in Basic authorization: Base64Decode skips
       anything that isn't a base64 character */
    pascal long (*Base64Encode)(const void *in, long len, char *out, long size);
    pascal long (*Base64Decode)(const char *in, long len, void *out, long size);
    /* MD5 of len bytes into 16 */
    pascal void (*MD5)(const void *in, long len, unsigned char digest[16]);
    /* Text in charset (millUTF8, millLatin1, or millGuess: UTF-8 if it is, else
       Latin-1) as Mac Roman, which is what Mill draws */
    pascal long (*ToMacRoman)(const char *in, long len, short charset, char *out, long size);

    /* This reply is a page the Plug-In made itself (a listing, a menu), so it
       may use the Plug-In's plugin://NAME/ addresses (its icons, say). Never
       call it for anything passed through from a server: a file, a document,
       or a ProxyRequest reply. The mark goes to Mill directly, not in a header,
       so no server can forge it. */
    pascal void (*PlugInPage)(MillReqRef r);

    /* Formats (millGivesPicture): the picture's own size, and whether it's a
       photo (its tones are stretched before dithering); the size Mill will draw
       it at comes back in *drawW, *drawH. memFullErr if there's no room. A format
       that can shrink as it decodes (JPEG) calls it again with the size it'll
       give pixels at; the drawn size stays. A format's run may also call Write,
       Status, Progress, and Busy, with its MillFormatRef as the MillReqRef. */
    pascal OSErr (*PictureSize)(MillFormatRef f, short w, short h, short photo, short *drawW, short *drawH);
    /* Pixels at the picture's own size: rows of w pixels at x, y, of kind
       millPixelsGray (a byte each, 0 black, 255 white) or millPixelsRGB (three
       bytes each, red, green, and blue). opaque, if not NULL, is 0 where the page
       shows through (give it from the first call on, or never); the pixel there
       doesn't matter. */
    pascal void (*PictureRect)(MillFormatRef f, short x, short y, short w, short h, short kind,
                               const unsigned char *pixels, const unsigned char *opaque);
    /* Formats (millGivesMembers): a member, listed or about to be given (see Formats).
       Returns noErr to go on, or userCanceledErr to stop. Moves memory. */
    pascal OSErr (*Entry)(MillFormatRef f, const MillEntry *e);
    /* Formats, in millFormatPull: len bytes at offset into buf; the count read (fewer
       only at the end), or -1 if the read failed (end then, returning ioErr). Mill
       reads whole blocks of the protocol's size and keeps the last, so small reads
       near each other cost little. Size: the input's length. Both move memory. */
    pascal long (*ReadAt)(MillFormatRef f, unsigned long offset, void *buf, long len);
    pascal long (*Size)(MillFormatRef f);

    /* The content type for a file name, from Mill's own table and every format's
       extensions ("application/octet-stream" if none), and for a Finder type
       (likewise; for file:). Each returns its length. */
    pascal long (*TypeForName)(const char *name, char *out, long size);
    pascal long (*TypeForFinderType)(OSType type, char *out, long size);

    /* A POST's body, made as it's read: *len in, the room in buf; out, the bytes
       put there, 0 at the end. These are the raw bytes, as HTTP sends them;
       after NextPart, the contents of that part. buf NULL starts it over (to
       send it again). userCanceledErr if the person stops; Mill shows
       "Sending..." as it goes. */
    pascal OSErr (*ReadBody)(MillReqRef r, void *buf, long *len);
    /* A multipart/form-data body a part at a time: its field name, and for a
       file its name and type as sent (with .bin and application/macbinary, or
       .hqx and application/mac-binhex40, as Mill's settings encode it; a TEXT
       file is text/plain); filename and type are NULL for a field. eofErr after
       the last part, paramErr if the body isn't multipart. */
    pascal OSErr (*NextPart)(MillReqRef r, const char **name, const char **filename, const char **type);

    /* The request failed: Mill drops any response written so far and says text
       in an alert, leaving the page and its history as they were (as Stop
       does). Write nothing after it. Use the server's own words where it gave
       some: "The server refused it: Operation not permitted." A server's own
       error page (HTTP's 404 or 403) is written as a page instead. A network
       error returned before any reply (from TcpOpen and the rest) is an alert
       too, worded by Mill. A login refused is AskLogin, not Fail. A format's run
       may call it too: its decode just stops, with no alert. */
    pascal void (*Fail)(MillReqRef r, const char *text);

    /* The response ended early (the connection closed before all of it came): Mill
       shows what was written, marked as cut off, as after Stop, and doesn't save it
       to a file. Write nothing after it. */
    pascal void (*EndedEarly)(MillReqRef r);

    /* Logins. A Plug-In names who is asking for one with a loginKey: a string
       Mill never reads, only compares, so a protocol makes it say what it
       needs (which server, which realm, which proxy) and keeps it the same each
       time. For example:
         a site's 401           http://www.example.com:80 "Members"
         a proxy's 407          proxy proxy.lab:8080 "Squid"
         an FTP server          ftp://ftp.example.com:21
       A login may be kept under more than one key, one per line (HTTP adds
       one for the folder where Basic worked, to send it there unasked).
       Logins are kept in memory until Mill quits, never shown or saved. */

    /* The request needs a name and password: a way it ends, like Fail. Write
       the server's own page first if there is one (status, headers, HTML),
       then call AskLogin, and write nothing after. Mill shows its dialog with
       prompt (the Plug-In's own words: "Log in to www.example.com (Members).")
       and the two labels (NULL: Mill's own), the fields filled in with
       defaultName and defaultPassword (NULL: empty). On OK Mill runs the
       request again, and SavedLogin gives what was typed for loginKey; if it
       ends without AskLogin, Mill keeps it under loginKey. On Cancel Mill shows
       the page written, if any, and otherwise stays where it was; a kept login
       that SavedLogin gave for loginKey is forgotten. Mill asks once per
       action: AskLogin on that second run counts as Cancel. */
    pascal void (*AskLogin)(MillReqRef r, const char *prompt, const char *nameLabel, const char *passwordLabel,
                            const char *loginKey, const char *defaultName, const char *defaultPassword);
    /* The login kept under loginKey (or just typed for it): nonzero if there's
       one. Whether to send it before being asked is the Plug-In's choice. */
    pascal short (*SavedLogin)(const char *loginKey, char *name, long nameSize, char *password, long passwordSize);

    /* Inflate: deflate data (RFC 1951), in a gzip file (RFC 1952) unless raw, read as
       it comes, for request r (a format's run: its MillFormatRef). mem is the caller's, kMillGzMem bytes or more (the 32K window and
       the state), and stays so: free it after GzEnd. ref comes back with the output,
       which Mill gives through the entry point (millGzOut) in pieces of up to 1K, during
       GzData. GzBegin: NULL if memSize is too small. GzData, with each piece: 0 to go on,
       1 at the end of the data (of the first member, for gzip), -1 for data it can't
       read, -2 if millGzOut said to stop. GzUnused, after 1: how many bytes at the end
       of that piece weren't deflate data (a gzip trailer, or what follows). */
    pascal MillGzRef (*GzBegin)(MillReqRef r, void *mem, long memSize, short raw, void *ref);
    pascal short (*GzData)(MillGzRef gz, const void *data, long len);
    pascal long (*GzUnused)(MillGzRef gz);
    pascal void (*GzEnd)(MillGzRef gz);

    /* Colors: the main screen's pixel values for count colors evenly between back
       (the first) and fore (the last), for drawing letters smoothed into what's
       behind them. At 1 bit each is 0 (white) or 1 (black), whichever is nearer. */
    pascal void (*ColorRamp)(const RGBColor *fore, const RGBColor *back, short count, long *pixels);
} MillHost;

/* millGzOut: inflated bytes for the ref given to GzBegin. Return noErr to go on,
   anything else to stop (GzData returns -2). */
typedef struct MillGzOutParams {
    void *ref;
    const unsigned char *data;
    long len;
} MillGzOutParams;

/* Mill's shared listing icons, for every Plug-In's pages:
   <IMG SRC="mill://icon/64" WIDTH=16 HEIGHT=16>. On System 7 and later Mill shows
   the System's own icon where it has one (a folder, a document, an application, a
   disk), as the Finder does, and otherwise its own. They show even when pictures
   are off. Mill's own are 'ics#' resources (a 16x16 picture and its mask), IDs 64 to
   79, and plugin://NAME/rsrc?type=ics%23&id=64 gives those. A Plug-In's own
   resources are 128 and up, and one of its own with the same type and ID is found
   first there. */
enum {
    kMillIconFolder = 64,
    kMillIconDocument = 65,
    kMillIconText = 66,
    kMillIconPicture = 67,
    kMillIconBinary = 68,
    kMillIconApplication = 69,
    kMillIconParent = 70,
    kMillIconDisk = 71,
    kMillIconSearch = 72,
    kMillIconLink = 73,
    kMillIconFloppy = 74
};

/* What PictureRect's pixels are */
enum { millPixelsGray = 0, millPixelsRGB = 1 };

/* ---- Picture stages -------------------------------------------------------
   A picture stage makes pictures from the pixels formats give, and draws them.
   Mill's own draws in black and white: it keeps a gray for each pixel at the
   size the picture is drawn, then dithers them into a bitmap. A Plug-In with
   millHasStage in its MillInfo flags holds a stage of its own, for a color
   screen. Mill uses it when it draws in color, which it decides once, at launch:
   Color QuickDraw is there, the main screen shows 256 colors or more, and a
   Plug-In with a stage is installed. Then Mill keeps that Plug-In open until it
   quits, and every picture goes through it.

   Mill holds each picture as a MillPicture. Its width and height are the size
   it's drawn at, and Mill reads only those and whether mask is NULL (NULL: it
   covers its whole box). The rest is the stage's own.

   Each call is millStage with what set to one of these:
   - millStageBegin: a picture to be drawn at w x h, from pixels at sw x sh. Set
     canvas to what you keep while it's made. memFullErr if there's no room;
     paramErr for a size you won't make.
   - millStageSource: the pixels will come at sw x sh after all (a JPEG that
     shrinks as it decodes).
   - millStageRect: x, y, w, h, kind, pixels, and opaque, as PictureRect gives them.
   - millStageFinish: the pixels are all in. Make picture from canvas (photo: as
     PictureSize said). Mill still ends the canvas after.
   - millStageEnd: free canvas, finished or not.
   - millStageDraw: draw picture into bounds in the current port. The page under
     it is already drawn.
   - millStageFree: free what picture holds.
   - millStageIcon: make picture from a Mac icon resource of type, len bytes at
     pixels ('ics4', 'ics8', 'icl4', 'icl8', or 'cicn'). opaque, if not NULL, is
     the 'ics#' or 'ICN#' of the same icon, whose mask it takes. paramErr for a
     type it doesn't draw, and Mill uses the black-and-white icon then. */
enum { millStageBegin = 0, millStageSource = 1, millStageRect = 2, millStageFinish = 3,
       millStageEnd = 4, millStageDraw = 5, millStageFree = 6, millStageIcon = 7 };

typedef struct MillPicture {
    short width, height;    /* the size it's drawn at */
    short rowBytes;         /* the stage's own, from here on */
    void *bits;
    void *mask;             /* NULL if it covers its whole box */
} MillPicture;

typedef struct MillStageParams {
    short what;             /* millStageBegin... */
    void *canvas;           /* Begin: out; then in, until End */
    short w, h;             /* Begin: the size to draw at; Rect: the rows' size */
    short sw, sh;           /* Begin, Source: the size the pixels come at */
    short x, y;             /* Rect */
    short kind;             /* Rect: millPixels... */
    const unsigned char *pixels;    /* Rect, Icon */
    const unsigned char *opaque;    /* Rect, Icon */
    short photo;            /* Finish */
    MillPicture *picture;   /* Finish: out; Draw, Free: in */
    Rect bounds;            /* Draw */
    OSType type;            /* Icon */
    long len;               /* Icon */
} MillStageParams;

/* For ToMacRoman, and MillEntry.charset (millMacRoman and millCP437 there only) */
enum { millGuess = 0, millMacRoman = 1, millLatin1 = 2, millUTF8 = 3, millCP437 = 4 };

/* Answers from From() */
enum {
    millFromNone    = 0,    /* typed, a bookmark, or a menu */
    millFromOwnPage = 1,    /* a page this Plug-In marked with PlugInPage */
    millFromOwn     = 2,    /* one of its own plugin://NAME/ pages */
    millFromLocal   = 3,    /* one of Mill's own mill: pages */
    millFromOther   = 4     /* anything else, such as a web page or a file */
};

/* millOpen. The first two fields never change in any version, so Mill and a
   Plug-In can always agree on which interface they share. */
typedef struct MillOpenParams {
    long interface;         /* in: Mill's kMillInterface; out: the Plug-In's (Mill opens
                               only Plug-Ins made for its own) */
    const MillHost *host;   /* in */
    short resFile;          /* in: the Plug-In file's resource refnum */
    MillInfo info;          /* out */
} MillOpenParams;

/* millRequest. The request is complete when MillMain returns. An address the
   protocol can't use (a port it doesn't take, a path it doesn't understand)
   gets an error page in the response, such as 400 Bad Request. */
typedef struct MillRequest {
    MillReqRef ref;         /* for host calls */
    short protocol;         /* which of the Plug-In's protocols, from 0, in MillInfo's
                               order; -1 for its own plugin://NAME/ addresses */
    /* The request as a server would receive it, up to the blank line: request
       line ("GET /path HTTP/1.0") and headers (Host, User-Agent, Referer when a
       page asked for it, cookies, Content-Type and Content-Length with a
       body); never Authorization, which is the Plug-In's to send. A POST's
       body is read with ReadBody, as it's made: it's never all in memory. */
    const char *text;
    long len;
    /* The address, already taken apart. user and password are the address's
       own (ftp://name:password@host/), "" if not given; kept and typed logins
       come from SavedLogin. */
    const char *url;
    const char *scheme;     /* "ftp", the same as protocols[protocol].scheme */
    const char *user;
    const char *password;
    const char *host;
    unsigned short port;    /* 0 if the address gives none: use the protocol's usual one */
    const char *path;       /* starts with '/', includes any query */
    /* Nonzero only for Mill's own http Plug-In, when another Plug-In called
       ProxyRequest: send this request (url is whole, scheme is the asking
       Plug-In's) to the HTTP proxy, or answer millNoProxy without writing. */
    short forward;
    /* If the Plug-In logged in with the address's user and password, the key
       they're for (see AskLogin): Mill keeps them under it if the request
       ends without AskLogin, so the server's other pages log in the same way */
    char loginKey[256];
} MillRequest;

/* millPurge: memory is short. Free what you can do without. */
typedef struct MillPurgeParams {
    long wanted;            /* in: bytes Mill is looking for */
    long freed;             /* out: bytes the Plug-In gave back */
} MillPurgeParams;

/* ---- For authors -------------------------------------------------------
   The SDK's glue file (MillGlue.c) supplies MillMain and does each
   compiler's setup for globals. You write a "subclass": a struct that begins
   with MillPlugIn, plus the functions below.

   The glue answers plugin://NAME/rsrc?type=TYPE&id=ID (or &name=NAME) itself,
   with the resource as the body and content type x-rsrc/TYPE (TYPE shorter
   than 4 characters is padded with spaces: x-rsrc/snd is 'snd '). It looks the
   resource up with GetResource, so the Plug-In's file is searched first, then
   Mill, then the System.

   Who may use plugin://NAME/: a typed address (or a bookmark or menu), a mill:
   page, or a page NAME marked as its own with PlugInPage. Mill turns anything
   else away with 403 Forbidden before NAME is called, and never follows a
   redirect into plugin://. The glue checks From() as well.
   Every other plugin://NAME/ address goes to your request method, with
   protocol -1; return millUnknown there for 404 Not Found. */

typedef struct MillPlugIn MillPlugIn;

typedef struct MillMethods {
    void (*close)(MillPlugIn *self);                        /* free self */
    OSErr (*request)(MillPlugIn *self, MillRequest *r);     /* protocols; else NULL */
    long (*purge)(MillPlugIn *self, long wanted);           /* may be NULL */
    /* formats (else NULL): millFormatBegin, Data, End, or Pull */
    OSErr (*format)(MillPlugIn *self, short selector, MillFormatParams *f);
    OSErr (*font)(MillPlugIn *self, MillFontParams *f);    /* fonts; else NULL */
    OSErr (*gzOut)(MillPlugIn *self, MillGzOutParams *g);  /* with GzBegin; else NULL */
    OSErr (*stage)(MillPlugIn *self, MillStageParams *s);  /* with millHasStage; else NULL */
} MillMethods;

struct MillPlugIn {
    const MillMethods *methods;
    const MillHost *host;
    short resFile;
};

/* Yours to write: make self (with host->NewMem), set its methods, and fill in
   info. Return NULL if it can't start. */
MillPlugIn *PlugInNew(const MillHost *host, short resFile, MillInfo *info);

#endif
