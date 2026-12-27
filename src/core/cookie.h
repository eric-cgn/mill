/* Cookies, the basic parts of RFC 6265: each goes back to the host (or the domain) and path
   it came from, until it expires. One without an expiry date goes when Mill quits. Those with
   a date are saved in the Cookies file beside Mill (jar_save) and read back when Mill starts
   (jar_load). A cookie marked Secure is only kept from an https reply and only sent back over
   https. Times are seconds since 1904 in GMT (see cookie_gmt), and now is the time now. */
#ifndef MILL_COOKIE_H
#define MILL_COOKIE_H

typedef struct {
    char *name, *value, *domain, *path;
    unsigned long expires;          /* 0: when Mill quits */
    char host_only;                 /* for that host alone, not its subdomains */
    char secure;                    /* for https only */
} Cookie;

typedef struct {
    Cookie *c;
    int n;
    long bytes;
    unsigned long changes;          /* goes up when a cookie with a date changes, and the Cookies file is out of date */
} Jar;

#define JAR_MAX_COOKIES 64
#define JAR_MAX_BYTES (16L * 1024)
/* The longest cookie Mill keeps, counting its name and value, as Netscape's cookie spec asks.
   A longer one is left out whole, so it can't push every other cookie out of the jar. */
#define COOKIE_MAX 4096

/* Take a Set-Cookie header's value (line, len bytes) from a response from host for path
   (https if it came by https) */
void jar_set(Jar *j, const char *host, const char *path, int https, const char *line, long len, unsigned long now);
/* The most of a Cookie header's value Mill sends */
#define JAR_HEADER_MAX 1024
/* The Cookie header's value for a request to host and path (by https or not): its length
   in out (0 if none); cookies that don't fit are left out */
int jar_header(Jar *j, const char *host, const char *path, int https, unsigned long now, char *out, int size);
/* Puts a cookie in the jar, as jar_set and jar_load do. The jar takes domain (in lowercase)
   and cpath, both malloc'd, and frees them if it doesn't keep the cookie. When the jar is
   full, the oldest cookies go first. */
void jar_add(Jar *j, const char *name, long nlen, const char *value, long vlen, char *domain, char *cpath,
             unsigned long expires, int host_only, int secure, unsigned long now);
/* Forgets every cookie (and counts it as a change, so the saved file empties too) */
void jar_free(Jar *j);

/* The Cookies file holds one cookie with a date on each line, in the fields of Netscape's
   cookies.txt, separated by tabs: the domain (with a leading dot when its subdomains have it
   too), TRUE or FALSE for those subdomains, the path, TRUE or FALSE for Secure, the expiry
   in seconds since 1970, the name, and the value. Lines starting with # are notes.
   jar_save hands the file's text to put a piece at a time. It leaves out expired cookies and
   those without a date, and it returns how many cookies it saved. */
#define COOKIE_UNIX_EPOCH 2082844800UL  /* 1970-01-01 in seconds since 1904 */
int jar_save(const Jar *j, unsigned long now, void (*put)(void *ref, const char *s, long n), void *ref);
/* Reads a file jar_save wrote (text, len bytes) into the jar. It skips expired cookies and
   lines it can't read, and it doesn't count as a change. It's in cookieload.c. */
void jar_load(Jar *j, const char *text, long len, unsigned long now);
/* The most of the Cookies file Mill reads. A file jar_save writes from a full jar stays well
   under it. When a file is longer, Mill reads only its first COOKIE_FILE_MAX bytes, and
   jar_whole_lines says how much of those to give jar_load: up to the last line break, so a
   line cut at the bound is never read as a cookie. */
#define COOKIE_FILE_MAX 32768L
long jar_whole_lines(const char *text, long len);

/* An HTTP date ("Sun, 06 Nov 1994 08:49:37 GMT", also with dashes or a two-digit year)
   in seconds since 1904; 0 if it isn't one */
unsigned long cookie_date(const char *s, long len);

/* The Mac's clock keeps local time, but cookie dates are in GMT. This turns the clock's time
   (local) into GMT, given the gmtFlags long of the Map control panel's location record
   (Inside Macintosh: Operating System Utilities, "ReadLocation"). Its low three bytes are a
   signed offset in seconds east of GMT, and they already count the daylight saving hour when
   it's in effect. Its top byte is dlsDelta, which only says whether daylight saving time is
   on. A location that was never set is all zeros, and then the clock is taken to be GMT. */
unsigned long cookie_gmt(unsigned long local, long gmt_flags);

#endif
