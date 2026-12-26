/* Internet Services: a Plug-In for Mill with six protocols.
     finger://host/user         RFC 1288   the answer as text
     whois://host/query         RFC 954    the answer as text
     dict://host/d:word[:db]    RFC 2229   definitions as HTML; m:word[:db[:strategy]] matches
     time://host/               RFC 868    the server's time, and a button to set this Mac's clock
     ftp://host/path            RFC 959    folders as pages, files; uploads with a name and password (ftp.c)
     gopher://host/             RFC 1436   menus as pages, text, files, searches (gopher.c)
   Every address names its server. plugin://internet-services/about explains the addresses and has a
   form for each, filled in with the protocol's Default server setting. */
#include <string.h>
#include <OSUtils.h>

#include "MillPlugIn.h"

/* ftp.c and gopher.c: what each protocol says about itself, and a state for one request */
const MillProtocol *ftp_protocol(void);
MillPlugIn *ftp_state(const MillHost *host);
OSErr ftp_request(MillPlugIn *self, MillRequest *r);
const MillProtocol *gopher_protocol(void);
MillPlugIn *gopher_state(const MillHost *host);
OSErr gopher_request(MillPlugIn *self, MillRequest *r);

enum { kFinger = 0, kWhois, kDict, kTime, kFtp, kGopher, kProtocols };
enum { LINE = 768, ESC = 4700, HOST = 256, BUF = 1024 };
/* 1900 to 1904: four years, none of them leap */
#define EPOCH_GAP 126144000UL
#define MAX_OFFSET 315576000L       /* ten years, in seconds */

typedef struct {
    MillPlugIn base;            /* first, so this is a MillPlugIn too */
    MillMethods methods;        /* filled in by PlugInNew (see MillPlugIn.h's rules) */
    MillProtocol protocol[kProtocols];
    MillSetting whoisSet[1], dictSet[1], timeSet[1];
    MillReqRef r;
    short stopped;
    char line[LINE];
    char esc[ESC];
    char buf[BUF];
    char host[HOST];
} Inet;

static void inet_close(MillPlugIn *self) { self->host->FreeMem(self); }

/* ---- helpers ---- */

static void putn(Inet *me, const char *s, long n)
{
    if (!me->stopped && !me->base.host->Write(me->r, s, n)) me->stopped = 1;
}

static void put(Inet *me, const char *s) { putn(me, s, strlen(s)); }

/* Printf's arguments are longs */
static void put1(Inet *me, const char *fmt, long a)
{
    long args[1];
    args[0] = a;
    if (!me->stopped && !me->base.host->Printf(me->r, fmt, args)) me->stopped = 1;
}

static void put2(Inet *me, const char *fmt, long a, long b)
{
    long args[2];
    args[0] = a;
    args[1] = b;
    if (!me->stopped && !me->base.host->Printf(me->r, fmt, args)) me->stopped = 1;
}

/* s, made safe for HTML, to the response */
static void put_esc(Inet *me, const char *s)
{
    if (me->base.host->HtmlEscape(s, me->esc, ESC) < 0) me->esc[0] = 0;
    put(me, me->esc);
}

static void header(Inet *me, const char *type)
{
    put1(me, "HTTP/1.0 200 OK" MILL_CRLF "Content-Type: %s" MILL_CRLF MILL_CRLF, (long)type);
}

static void failf(Inet *me, const char *fmt, const char *arg)
{
    char text[200];
    long a[1];
    a[0] = (long)arg;
    me->base.host->Format(text, sizeof text, fmt, a);
    me->base.host->Fail(me->r, text);
}

/* Receive into me->buf; 0 bytes or an error ends it */
static OSErr recv_some(Inet *me, MillConn c, long *n)
{
    *n = BUF;
    return me->base.host->TcpRecv(c, me->buf, n);
}

/* One CR LF line into me->line (cut to fit). Returns 0 at the end of the data. */
static short get_line(Inet *me, MillConn c, long *have, long *at, short *eof)
{
    long k = 0;
    for (;;) {
        while (*at < *have) {
            char ch = me->buf[(*at)++];
            if (ch == 10) { me->line[k] = 0; return 1; }
            if (ch != 13 && k < LINE - 1) me->line[k++] = ch;
        }
        if (*eof) { me->line[k] = 0; return k > 0; }
        {
            OSErr err = recv_some(me, c, have);
            *at = 0;
            if (err != noErr || *have == 0) { *eof = 1; *have = 0; if (err == -128) me->stopped = 1; }
        }
        if (me->stopped) { me->line[k] = 0; return 0; }
    }
}

/* ---- finger and whois: send a line, show the reply as text ---- */

/* The query is in me->line, with room after it for its CR LF */
static OSErr ask_text(Inet *me, MillRequest *r, const char *host, short port)
{
    const MillHost *h = me->base.host;
    long n, k;
    MillConn c;
    OSErr err;
    char *q = me->line;
    k = strlen(q);
    q[k++] = 13;    /* CR LF (see MILL_CRLF) */
    q[k++] = 10;
    if ((err = h->TcpOpen(r->ref, host, r->port ? r->port : port, &c)) != noErr) return err;
    if ((err = h->TcpSend(c, q, k)) != noErr) { h->TcpClose(c); return err; }
    header(me, "text/plain");
    for (;;) {
        err = recv_some(me, c, &n);
        if (err != noErr || n == 0) break;
        putn(me, me->buf, n);
        if (me->stopped) break;
    }
    h->TcpClose(c);
    return err == -128 ? err : noErr;
}

static OSErr do_finger(Inet *me, MillRequest *r)
{
    char *who = me->line;
    long k;
    if (me->base.host->UrlDecode(r->path + 1, who, 128) < 0) return millTooLong;
    for (k = 0; who[k]; k++) if (who[k] == '?' || (unsigned char)who[k] < 32) who[k] = 0;
    return ask_text(me, r, r->host, 79);
}

static OSErr do_whois(Inet *me, MillRequest *r)
{
    const MillHost *h = me->base.host;
    char *q = me->line;
    long k;
    const char *host = r->host;
    const char *p = strchr(r->path, '?');
    /* the words after '?' (from ISINDEX, with + for space), else the path. Decoded,
       they may be as long as a domain name (253) and a little more. */
    strcpy(me->esc, p ? p + 1 : r->path + 1);
    if (p) for (k = 0; me->esc[k]; k++) if (me->esc[k] == '+') me->esc[k] = ' ';
    if (h->UrlDecode(me->esc, q, 257) < 0) return millTooLong;
    for (k = 0; q[k]; k++) if ((unsigned char)q[k] < 32) q[k] = ' ';
    if (!q[0]) {
        header(me, "text/html");
        put(me, "<TITLE>Whois</TITLE><ISINDEX PROMPT=\"Whois: \">");
        return noErr;
    }
    return ask_text(me, r, host, 43);
}

/* ---- dict ---- */

/* the next word of s (quoted, or up to a space) into out; returns where it ended */
static const char *token(const char *s, char *out, long size)
{
    long k = 0;
    while (*s == ' ') s++;
    if (*s == '"') {
        for (s++; *s && *s != '"'; s++) {
            if (*s == '\\' && s[1]) s++;
            if (k < size - 1) out[k++] = *s;
        }
        if (*s) s++;
    } else {
        for (; *s && *s != ' '; s++) if (k < size - 1) out[k++] = *s;
    }
    out[k] = 0;
    return s;
}

static short is_code(const char *s)
{
    return s[0] >= '1' && s[0] <= '5' && s[1] >= '0' && s[1] <= '9' && s[2] >= '0' && s[2] <= '9' && (s[3] == ' ' || !s[3]);
}

/* in, for DICT's command line: no quotes, backslashes, or control characters (in place is fine) */
static void clean(const char *in, char *out, long size)
{
    long k = 0;
    for (; *in && k < size - 1; in++) if (*in != '"' && *in != '\\' && (unsigned char)*in >= 32) out[k++] = *in;
    out[k] = 0;
}

static void dict_form(Inet *me, const char *host, const char *word)
{
    char hh[HOST], ww[200];
    me->base.host->HtmlEscape(host, hh, sizeof hh);
    me->base.host->HtmlEscape(word, ww, sizeof ww);
    put(me, "<FORM ACTION=\"dict://");
    put(me, hh);
    put(me, "/\"><P>Word: <INPUT NAME=w VALUE=\"");
    put(me, ww);
    put(me, "\" SIZE=24> <INPUT TYPE=SUBMIT NAME=a VALUE=\"Define\"> <INPUT TYPE=SUBMIT NAME=a VALUE=\"Match\"></P></FORM><HR>\n");
}

static void dict_link(Inet *me, const char *host, const char *word, const char *db)
{
    char enc[300], w[340], hh[HOST];
    long i, o = 0;
    me->base.host->UrlEncode(word, enc, sizeof enc);
    for (i = 0; enc[i] && o < (long)sizeof w - 4; i++) {
        if (enc[i] == ':') { w[o++] = '%'; w[o++] = '3'; w[o++] = 'A'; }
        else w[o++] = enc[i];
    }
    w[o] = 0;
    me->base.host->HtmlEscape(host, hh, sizeof hh);
    put(me, "<LI><A HREF=\"dict://");
    put(me, hh);
    put(me, "/d:");
    put(me, w);
    put(me, "\">");
    put_esc(me, word);
    put(me, "</A> (");
    put_esc(me, db);
    put(me, ")\n");
}

static OSErr do_dict(Inet *me, MillRequest *r)
{
    const MillHost *h = me->base.host;
    const char *host = r->host;
    char cmd[560], word[160], db[64], strat[32], shown[160];
    const char *q;
    short mode = 0;     /* 0 database list, 1 define, 2 match */
    long have = 0, at = 0;
    short eof = 0, section = 0, any = 0;
    MillConn c;
    OSErr err;
    word[0] = 0;
    strcpy(db, "*");
    strcpy(strat, ".");
    if ((q = strchr(r->path, '?')) != 0) {
        /* a form's /?w=word&a=Define, or ISINDEX's words alone */
        long ql = strlen(++q), n;
        char a[16];
        if (h->FormField(q, ql, "w", word, sizeof word) > 0) {
            mode = 1;
            if (h->FormField(q, ql, "a", a, sizeof a) > 0 && (a[0] == 'M' || a[0] == 'm')) mode = 2;
        } else if (!strchr(q, '=')) {
            strcpy(me->esc, q);
            for (n = 0; me->esc[n]; n++) if (me->esc[n] == '+') me->esc[n] = ' ';
            if (h->UrlDecode(me->esc, word, sizeof word) < 0) return millTooLong;
            mode = 1;
        }
    } else if ((r->path[1] == 'd' || r->path[1] == 'm') && r->path[2] == ':') {
        /* /d:word[:db] or /m:word[:db[:strategy]]. A part too long once decoded is refused. */
        char *part[3], *s = me->esc;
        short np = 0;
        mode = r->path[1] == 'd' ? 1 : 2;
        strcpy(s, r->path + 3);
        for (;;) {
            part[np++] = s;
            s += strcspn(s, ":");
            if (!*s) break;
            *s++ = 0;
            if (np == 3) break;
        }
        if (h->UrlDecode(part[0], word, sizeof word) < 0 || (np > 1 && h->UrlDecode(part[1], db, sizeof db) < 0) ||
            (np > 2 && h->UrlDecode(part[2], strat, sizeof strat) < 0)) return millTooLong;
    }
    clean(word, shown, sizeof shown);
    if (mode && !shown[0]) mode = 0;
    clean(db, db, sizeof db);
    clean(strat, strat, sizeof strat);
    if (!db[0]) strcpy(db, "*");
    if (!strat[0]) strcpy(strat, ".");
    cmd[0] = 0;
    if (mode == 1) {
        strcat(cmd, "DEFINE "); strcat(cmd, db); strcat(cmd, " \""); strcat(cmd, shown); strcat(cmd, "\"\015\012");
    } else if (mode == 2) {
        strcat(cmd, "MATCH "); strcat(cmd, db); strcat(cmd, " "); strcat(cmd, strat);
        strcat(cmd, " \""); strcat(cmd, shown); strcat(cmd, "\"\015\012");
    } else strcat(cmd, "SHOW DB\015\012");
    strcat(cmd, "QUIT\015\012");
    if ((err = h->TcpOpen(r->ref, host, r->port ? r->port : 2628, &c)) != noErr) return err;
    /* the greeting, 220 */
    if (!get_line(me, c, &have, &at, &eof) || strncmp(me->line, "220", 3)) {
        h->TcpClose(c);
        if (me->stopped) return -128;
        failf(me, "The server refused it: %s", me->line[0] ? me->line + (me->line[3] == ' ' ? 4 : 0) : "no greeting.");
        return noErr;
    }
    if ((err = h->TcpSend(c, cmd, strlen(cmd))) != noErr) { h->TcpClose(c); return err; }
    header(me, "text/html; charset=utf-8");
    put(me, "<HTML><HEAD><TITLE>");
    if (mode) put_esc(me, shown); else put(me, "Dictionary");
    put(me, "</TITLE></HEAD><BODY><H2>Dictionary</H2>\n");
    dict_form(me, host, shown);
    while (!me->stopped && get_line(me, c, &have, &at, &eof)) {
        if (section == 0) {
            /* a status line */
            if (!is_code(me->line)) continue;
            if (!strncmp(me->line, "151", 3)) {
                /* 151 "word" database "description" */
                char w[160], dname[64], desc[160];
                const char *s = token(me->line + 4, w, sizeof w);
                s = token(s, dname, sizeof dname);
                token(s, desc, sizeof desc);
                put(me, "<P><B>");
                put_esc(me, desc[0] ? desc : dname);
                put(me, "</B> (");
                put_esc(me, dname);
                put(me, ")</P>\n<PRE><FONT SIZE=2>");
                section = 1;
                any = 1;
            } else if (!strncmp(me->line, "152", 3)) {
                put(me, "<UL>\n");
                section = 2;
                any = 1;
            } else if (!strncmp(me->line, "110", 3)) {
                put(me, "<P>Databases on ");
                put_esc(me, host);
                put(me, ":</P><UL>\n");
                section = 3;
                any = 1;
            } else if (me->line[0] == '5' || me->line[0] == '4') {
                if (!strncmp(me->line, "552", 3)) put(me, "<P>No match.</P>\n");
                else { put(me, "<P>"); put_esc(me, me->line[3] ? me->line + 4 : me->line); put(me, "</P>\n"); }
                any = 1;
            } else if (!strncmp(me->line, "250", 3)) break;
            continue;
        }
        if (me->line[0] == '.' && !me->line[1]) {
            put(me, section == 1 ? "</FONT></PRE>\n" : "</UL>\n");
            section = 0;
            continue;
        }
        {
            const char *t = me->line[0] == '.' ? me->line + 1 : me->line;   /* undo dot stuffing */
            if (section == 1) { put_esc(me, t); put(me, "\n"); }
            else {
                char d[64], w[160];
                const char *s = token(t, d, sizeof d);
                token(s, w, sizeof w);
                if (section == 2) dict_link(me, host, w, d);
                else {
                    put(me, "<LI><B>");
                    put_esc(me, d);
                    put(me, "</B> ");
                    put_esc(me, w);
                    put(me, "\n");
                }
            }
        }
    }
    if (section) put(me, section == 1 ? "</FONT></PRE>\n" : "</UL>\n");
    if (!any && !me->stopped) put(me, "<P>No answer from the server.</P>\n");
    put(me, "</BODY></HTML>\n");
    h->TcpClose(c);
    return me->stopped ? -128 : noErr;
}

/* ---- time ---- */

/* seconds since 1904 as "Sat 2026-11-14 12:00:00" */
static void show_time(Inet *me, unsigned long secs, char *out, long size)
{
    DateTimeRec d;
    long a[8];
    static const char days[] = "SunMonTueWedThuFriSat";
    SecondsToDate(secs, &d);
    a[0] = 3;
    a[1] = (long)(days + 3 * (d.dayOfWeek - 1));
    a[2] = d.year;
    a[3] = d.month;
    a[4] = d.day;
    a[5] = d.hour;
    a[6] = d.minute;
    a[7] = d.second;
    me->base.host->Format(out, size, "%.*s %04d-%02d-%02d %02d:%02d:%02d", a);
}

/* the server's time, seconds since 1900. If port 37 won't do and the address names no port,
   *daytime is set and the server's answer on port 13 (RFC 867) is in me->line. If port 13
   won't answer either, or says nothing, the error is port 37's. */
static OSErr read_server_time(Inet *me, MillRequest *r, const char *host, unsigned long *srv, short *daytime)
{
    const MillHost *h = me->base.host;
    MillConn c;
    OSErr err, first;
    long got = 0, n;
    unsigned char t[4];
    *daytime = 0;
    err = h->TcpOpen(r->ref, host, r->port ? r->port : 37, &c);
    first = err;
    if (err == noErr) {
        while (got < 4) {
            n = 4 - got;
            err = h->TcpRecv(c, t + got, &n);
            if (err != noErr || n == 0) break;
            got += n;
        }
        h->TcpClose(c);
        if (got == 4) {
            *srv = ((unsigned long)t[0] << 24) | ((unsigned long)t[1] << 16) | ((unsigned long)t[2] << 8) | t[3];
            return noErr;
        }
    }
    if (err == -128 || r->port) return err ? err : -1;
    if (h->TcpOpen(r->ref, host, 13, &c) != noErr) return first ? first : -1;
    got = 0;
    for (;;) {
        n = LINE - 1 - got;
        if (n <= 0 || h->TcpRecv(c, me->line + got, &n) != noErr || n == 0) break;
        got += n;
    }
    h->TcpClose(c);
    /* If the daytime service says nothing, Mill reports why port 37 failed. */
    if (got == 0) return first ? first : -1;
    me->line[got] = 0;
    *daytime = 1;
    return noErr;
}

static void time_page(Inet *me, const char *title)
{
    me->base.host->PlugInPage(me->r);   /* the clock is set only from a page marked like this */
    header(me, "text/html");
    put(me, "<HTML><HEAD><TITLE>");
    put(me, title);
    put(me, "</TITLE></HEAD><BODY><H2>");
    put(me, title);
    put(me, "</H2>\n");
}

/* The Map control panel's time zone, as ReadLocation reads it. Retro68 has no ReadLocation, and
   Inside Macintosh gives it as the trap words 205F 203C 000C 00E4 A051: ReadXPRam, 12 bytes at
   offset $E4 of extended parameter RAM, into a MachineLocation: latitude and longitude (Fract,
   4 bytes each), then a long that is both dlsDelta (its top byte; bit 7 set when Date & Time has
   daylight saving time on) and gmtDelta (its low 3 bytes: a signed number of seconds east of GMT).
   gmtDelta is already the current offset, daylight saving time or not (Apple Q&A OPS 24), so
   the dlsDelta byte is not added. Returns the seconds east of UTC; *set is 0 when latitude,
   longitude, and gmtDelta are all zero, which is how Inside Macintosh says it is before the
   Map has been used (UTC). The registers are loaded inside the asm: values put in them before it
   do not survive the code the compiler puts between. */
static long map_offset(short *set)
{
    unsigned char loc[12];
    long delta, i, any = 0, err;
    *set = 0;
    /* ReadXPRam, if this System has it (an unimplemented trap points where an unused one does) */
    if (GetTrapAddress(0xA051) == GetTrapAddress(0xA89F)) return 0;
    for (i = 0; i < 12; i++) loc[i] = 0;
    __asm__ volatile (
        "move.l %1,%%a0\n\t"
        "move.l #0x000C00E4,%%d0\n\t"
        ".short 0xA051\n\t"
        "move.l %%d0,%0"
        : "=r"(err) : "g"(loc) : "d0", "d1", "d2", "a0", "a1", "cc", "memory");
    if ((short)err != 0) return 0;
    for (i = 0; i < 12; i++) if (i != 8) any |= loc[i];     /* latitude, longitude, and gmtDelta (not the dlsDelta byte) */
    *set = any != 0;
    delta = ((long)loc[9] << 16) | ((long)loc[10] << 8) | loc[11];
    if (delta & 0x800000L) delta -= 0x1000000L;
    return delta;
}

static OSErr do_time(Inet *me, MillRequest *r)
{
    const MillHost *h = me->base.host;
    const char *host = r->host;
    unsigned long srv, mac, local;
    long tz, diff;
    short zone_set;
    short daytime;
    char hh[HOST], t1[48], t2[48];
    OSErr err;
    if (!strncmp(r->text, "POST ", 5)) {
        /* set the clock by the offset the page measured: the Mac's time now, plus offset */
        char body[64], v[24];
        long n = sizeof body - 1, off = 0;
        const char *p = v;
        short neg = 0, digits = 0;
        if (h->From(r->ref) != millFromOwnPage) { h->Fail(r->ref, "Time: Only this Plug-In\325s own page can set the clock."); return noErr; }
        if (h->ReadBody(r->ref, body, &n) != noErr || n < 0) n = 0;
        body[n] = 0;
        if (h->FormField(body, n, "offset", v, sizeof v) <= 0) { h->Fail(r->ref, "Time: The offset is missing."); return noErr; }
        if (*p == '-') { neg = 1; p++; } else if (*p == '+') p++;
        for (; *p >= '0' && *p <= '9'; p++) {
            if (off <= MAX_OFFSET) off = off * 10 + (*p - '0');
            digits++;
        }
        if (*p || !digits || off > MAX_OFFSET) { h->Fail(r->ref, "Time: The offset is not a number within ten years."); return noErr; }
        if (neg) off = -off;
        GetDateTime(&mac);
        mac += (unsigned long)off;
        SetDateTime(mac);
        time_page(me, "Time");
        show_time(me, mac, t2, sizeof t2);
        put1(me, "<P>This Mac&rsquo;s clock is set: %s</P>\n", (long)t2);
        h->HtmlEscape(host, hh, sizeof hh);
        put2(me, "<P><A HREF=\"time://%s/\">Check again</A></P></BODY></HTML>\n", (long)hh, 0);
        return noErr;
    }
    if ((err = read_server_time(me, r, host, &srv, &daytime)) != noErr) return err;
    h->HtmlEscape(host, hh, sizeof hh);
    time_page(me, "Time");
    if (daytime) {
        put(me, "<P>No time service on port 37. The daytime service (RFC 867) says:</P><PRE><FONT SIZE=2>");
        put_esc(me, me->line);
        put(me, "</FONT></PRE></BODY></HTML>\n");
        return noErr;
    }
    tz = map_offset(&zone_set);
    local = srv - EPOCH_GAP + (unsigned long)tz;
    GetDateTime(&mac);
    diff = (long)(local - mac);
    show_time(me, local, t1, sizeof t1);
    show_time(me, mac, t2, sizeof t2);
    put2(me, "<P>Server %s: <B>%s</B>", (long)hh, (long)t1);
    put1(me, "<BR>This Mac: <B>%s</B>", (long)t2);
    put2(me, "<BR>Difference: %ld second%s, ", diff < 0 ? -diff : diff, (long)(diff == 1 || diff == -1 ? "" : "s"));
    put(me, diff < 0 ? "the Mac is ahead." : diff > 0 ? "the Mac is behind." : "none.");
    put(me, "</P>\n");
    if (!zone_set && (diff > 1800 || diff < -1800)) put(me, "<P>Set the time zone in the Map control panel before setting the clock.</P>\n");
    put1(me, "<FORM METHOD=POST ACTION=\"time://%s/\">", (long)hh);
    put1(me, "<INPUT TYPE=HIDDEN NAME=offset VALUE=\"%ld\">", diff);
    put(me, "<INPUT TYPE=SUBMIT VALUE=\"Set this Mac&rsquo;s clock\"></FORM>\n</BODY></HTML>\n");
    return noErr;
}

/* ---- plugin://internet-services/about, and the forms on it ---- */

/* the Default server setting of a protocol, or its public server */
static const char *default_server(Inet *me, const char *scheme, const char *dflt)
{
    if (!dflt) return "";
    if (me->base.host->GetSetting(scheme, "server", me->host, HOST) <= 0 || !me->host[0]) strcpy(me->host, dflt);
    return me->host;
}

/* One protocol's form: a server field, a second field (named w), and a button; the page sends it
   to plugin://internet-services/go, which answers with the full address */
static void about_form(Inet *me, const char *scheme, const char *dflt, const char *label, const char *button)
{
    char hh[HOST];
    me->base.host->HtmlEscape(default_server(me, scheme, dflt), hh, sizeof hh);
    put(me, "<FORM ACTION=\"plugin://internet-services/go\"><P><INPUT TYPE=HIDDEN NAME=p VALUE=");
    put(me, scheme);
    put(me, "><B>");
    put(me, scheme);
    put(me, "</B> server <INPUT NAME=host VALUE=\"");
    put(me, hh);
    put(me, "\" SIZE=20>");
    if (label) { put(me, " "); put(me, label); put(me, " <INPUT NAME=w SIZE=16>"); }
    put(me, " <INPUT TYPE=SUBMIT VALUE=\"");
    put(me, button);
    put(me, "\"></P></FORM>\n");
}

static OSErr do_about(Inet *me)
{
    me->base.host->PlugInPage(me->r);
    header(me, "text/html");
    put(me, "<HTML><HEAD><TITLE>Internet Services</TITLE></HEAD><BODY><H2>Internet Services</H2>\n"
        "<P>Address formats:<UL>"
        "<LI>finger://host/user"
        "<LI>whois://host/query"
        "<LI>dict://host/d:word, or m:word for the words that match"
        "<LI>time://host/, to check this Mac&rsquo;s clock"
        "<LI>ftp://host/path"
        "<LI>gopher://host/"
        "</UL>The forms below fill in the address.</P>\n");
    about_form(me, "finger", 0, "user", "Finger");
    about_form(me, "whois", "whois.iana.org", "query", "Look up");
    about_form(me, "dict", "dict.org", "word", "Define");
    about_form(me, "time", "time-a-wwv.nist.gov", 0, "Check");
    put(me, "</BODY></HTML>\n");
    return noErr;
}

/* plugin://internet-services/go?p=scheme&host=server&w=word, from a form on the about page: a redirect
   to the address in full, which Mill follows (it only refuses a redirect into plugin://) */
static OSErr do_go(Inet *me, MillRequest *r)
{
    const MillHost *h = me->base.host;
    const char *q = strchr(r->path, '?');
    char scheme[12], host[HOST], word[160], enc[300], esc[340], url[HOST + 360];
    long args[3];
    long ql = q ? (long)strlen(++q) : 0, i, o = 0;
    if (h->From(r->ref) != millFromOwnPage) { h->Fail(r->ref, "Internet Services: Only its own page can send this."); return noErr; }
    if (!q || h->FormField(q, ql, "p", scheme, sizeof scheme) <= 0 || h->FormField(q, ql, "host", host, sizeof host) < 0) {
        h->Fail(r->ref, "Internet Services: The submitted data was invalid.");
        return noErr;
    }
    if (h->FormField(q, ql, "w", word, sizeof word) < 0) word[0] = 0;
    for (i = 0; host[i]; i++) {     /* a host name, and a port after a colon */
        char c = host[i];
        if ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '.' || c == '-' || c == ':') host[o++] = c;
    }
    host[o] = 0;
    if (!host[0]) { h->Fail(r->ref, "Internet Services: Enter a server name."); return noErr; }
    for (i = 0; word[i]; i++) if ((unsigned char)word[i] < 32) word[i] = ' ';
    h->UrlEncode(word, enc, sizeof enc);
    for (i = o = 0; enc[i] && o < (long)sizeof esc - 4; i++) {      /* dict's colons separate the word from the database */
        if (enc[i] == ':' && !strcmp(scheme, "dict")) { esc[o++] = '%'; esc[o++] = '3'; esc[o++] = 'A'; }
        else esc[o++] = enc[i];
    }
    esc[o] = 0;
    args[0] = (long)(strcmp(scheme, "dict") ? scheme : "dict");
    args[1] = (long)host;
    args[2] = (long)esc;
    if (!strcmp(scheme, "dict") && esc[0]) h->Format(url, sizeof url, "dict://%s/d:%s", args + 1);
    else if (!strcmp(scheme, "dict") || !strcmp(scheme, "time")) h->Format(url, sizeof url, "%s://%s/", args);
    else if (!strcmp(scheme, "whois") || !strcmp(scheme, "finger")) h->Format(url, sizeof url, "%s://%s/%s", args);
    else { h->Fail(r->ref, "Internet Services: Unknown protocol."); return noErr; }
    put1(me, "HTTP/1.0 302 Found" MILL_CRLF "Location: %s" MILL_CRLF MILL_CRLF, (long)url);
    return noErr;
}

/* ---- the Plug-In ---- */

static OSErr inet_request(MillPlugIn *self, MillRequest *r)
{
    Inet *me = (Inet *)self;
    me->r = r->ref;
    me->stopped = 0;
    if (r->protocol < 0) {
        if (!strcmp(r->path, "/about")) return do_about(me);
        if (!strncmp(r->path, "/go?", 4)) return do_go(me, r);
        return millUnknown;
    }
    switch (r->protocol) {
    case kFinger: return do_finger(me, r);
    case kWhois: return do_whois(me, r);
    case kDict: return do_dict(me, r);
    case kTime: return do_time(me, r);
    case kFtp: case kGopher: {
        const MillHost *h = me->base.host;
        MillPlugIn *s = r->protocol == kFtp ? ftp_state(h) : gopher_state(h);
        OSErr err;
        if (!s) return memFullErr;
        err = r->protocol == kFtp ? ftp_request(s, r) : gopher_request(s, r);
        h->FreeMem(s);
        return err;
    }
    }
    return millUnknown;
}

static void setting(MillSetting *s, const char *key, const char *label, const char *note, short kind,
                    const char *dflt, long min, long max)
{
    s->key = key;
    s->label = label;
    s->note = note;
    s->kind = kind;
    s->dflt = dflt;
    s->min = min;
    s->max = max;
    s->choices = 0;
}

static void protocol(MillProtocol *p, const char *scheme, const char *heading, const char *desc,
                     short n, const MillSetting *s)
{
    p->scheme = scheme;
    p->heading = heading;
    p->description = desc;
    p->blockSize = 0;       /* none of these can seek */
    p->settingCount = n;
    p->settings = s;
}

MillPlugIn *PlugInNew(const MillHost *host, short resFile, MillInfo *info)
{
    Inet *me = host->NewMem(sizeof *me);
    (void)resFile;
    if (!me) return 0;
    me->methods.close = inet_close;
    me->methods.request = inet_request;
    me->methods.purge = 0;
    me->methods.format = 0;
    me->methods.font = 0;
    me->methods.gzOut = 0;
    me->base.methods = &me->methods;
    setting(&me->whoisSet[0], "server", "Default server", "Fills in the form on plugin://internet-services/about", millText, "whois.iana.org", 0, 0);
    setting(&me->dictSet[0], "server", "Default server", "Fills in the form on plugin://internet-services/about", millText, "dict.org", 0, 0);
    setting(&me->timeSet[0], "server", "Default server", "Fills in the form on plugin://internet-services/about", millText, "time-a-wwv.nist.gov", 0, 0);
    protocol(&me->protocol[kFinger], "finger", "Finger", "Finger User Information Protocol (RFC 1288)", 0, 0);
    protocol(&me->protocol[kWhois], "whois", "Whois", "Whois (RFC 954)", 1, me->whoisSet);
    protocol(&me->protocol[kDict], "dict", "Dict", "Dictionary Server Protocol (RFC 2229)", 1, me->dictSet);
    protocol(&me->protocol[kTime], "time", "Time", "Time Protocol (RFC 868)", 1, me->timeSet);
    me->protocol[kFtp] = *ftp_protocol();
    me->protocol[kGopher] = *gopher_protocol();
    info->name = "internet-services";
    info->version = "1.0";
    info->copyright = "Copyright 2026 OneInAMillion Software";
    info->by = "OneInAMillion Software";
    info->description = "FTP, Gopher, finger, whois, dict, and time.";
    info->flags = millHasAbout;
    info->protocolCount = kProtocols;
    info->protocols = me->protocol;
    info->formatCount = 0;
    info->formats = 0;
    return &me->base;
}
