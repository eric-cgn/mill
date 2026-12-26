#include <stdio.h>
#include <string.h>

#include "url.h"

static int prefix_ci(const char *s, const char *p)
{
    while (*p) { if ((*s | 32) != *p) return 0; s++; p++; }
    return 1;
}

static const char *SCHEMES[] = { "http://", "file://", "mill://", "https://" };
#define NSCHEMES 4

int url_is_web(int scheme) { return scheme == SCHEME_HTTP || scheme == SCHEME_HTTPS; }

static const char *others = "";
void url_schemes(const char *names) { others = names ? names : ""; }

unsigned short url_port(const Url *u)
{
    if (u->port) return u->port;
    return u->scheme == SCHEME_HTTPS ? 443 : u->scheme == SCHEME_HTTP ? 80 : 0;
}

/* The n characters at s, a scheme's name, if it's one of the Plug-Ins': into name, in
   lower case */
static int other_named(const char *s, long n, char *name)
{
    const char *p = others;
    long i;
    if (n < 1 || n > 11) return 0;
    for (i = 0; i < n; i++) name[i] = (char)(s[i] >= 'A' && s[i] <= 'Z' ? s[i] | 32 : s[i]);
    name[n] = 0;
    while (*p) {
        const char *e;
        while (*p == ' ') p++;
        for (e = p; *e && *e != ' '; e++) {}
        if (e - p == n && !memcmp(p, name, n)) return 1;
        p = e;
    }
    return 0;
}

static int same_ci(const char *a, const char *b, long n)
{
    while (n-- > 0) { if ((*a | 32) != (*b | 32)) return 0; a++; b++; }
    return 1;
}

/* n characters of s as a dotted IPv4 address into *a; 0 if they aren't one */
static int ipv4(const char *s, long n, unsigned long *a)
{
    unsigned long v = 0, part = 0;
    int parts = 0, digits = 0;
    long i;
    for (i = 0; i <= n; i++) {
        if (i == n || s[i] == '.') {
            if (!digits || part > 255) return 0;
            v = (v << 8 | part) & 0xFFFFFFFFUL;
            parts++;
            part = 0;
            digits = 0;
        } else if (s[i] >= '0' && s[i] <= '9' && digits < 3) {
            part = part * 10 + (s[i] - '0');
            digits++;
        } else {
            return 0;
        }
    }
    if (parts != 4) return 0;
    *a = v;
    return 1;
}

int url_host_in(const char *host, const char *list)
{
    long hn = strlen(host);
    unsigned long ip, net;
    int host_ip = ipv4(host, hn, &ip);
    while (*list) {
        const char *d, *slash;
        long n;
        while (*list == ' ' || *list == ',') list++;
        for (d = list; *list && *list != ' ' && *list != ','; list++) {}
        n = list - d;
        slash = memchr(d, '/', n);
        if (ipv4(d, slash ? slash - d : n, &net)) {
            /* an address, or a range of them: only ever an address's match */
            long bits = 32;
            unsigned long mask;
            if (slash) {
                const char *b = slash + 1;
                if (b == d + n || d + n - b > 2) continue;
                for (bits = 0; b < d + n; b++) {
                    if (*b < '0' || *b > '9') break;
                    bits = bits * 10 + (*b - '0');
                }
                if (b < d + n || bits > 32) continue;
            }
            mask = bits ? (0xFFFFFFFFUL << (32 - bits)) & 0xFFFFFFFFUL : 0;
            if (host_ip && (ip & mask) == (net & mask)) return 1;
            continue;
        }
        if (host_ip) continue;  /* a name never matches an address */
        if (n && *d == '.') { d++; n--; }
        if (!n) continue;
        if (hn == n && same_ci(host, d, n)) return 1;
        if (hn > n && host[hn - n - 1] == '.' && same_ci(host + hn - n, d, n)) return 1;
    }
    return 0;
}

static int hex(char c)
{
    return c >= '0' && c <= '9' ? c - '0' : (c | 32) >= 'a' && (c | 32) <= 'f' ? (c | 32) - 'a' + 10 : -1;
}

/* n bytes of s, with %XX decoded, go into out. It returns 0 if they didn't all fit, else 1. */
static int decode(const char *s, long n, char *out, int size)
{
    int o = 0;
    long i;
    for (i = 0; i < n && o < size - 1; i++) {
        if (s[i] == '%' && i + 2 < n && hex(s[i + 1]) >= 0 && hex(s[i + 2]) >= 0) {
            out[o++] = (char)(hex(s[i + 1]) * 16 + hex(s[i + 2]));
            i += 2;
        } else out[o++] = s[i];
    }
    out[o] = 0;
    return i >= n;
}

int url_has_scheme(const char *s)
{
    const char *p = s;
    if (!((*p | 32) >= 'a' && (*p | 32) <= 'z')) return 0;
    while (((*p | 32) >= 'a' && (*p | 32) <= 'z') || (*p >= '0' && *p <= '9') || *p == '+' || *p == '-' || *p == '.') p++;
    return p[0] == ':' && p[1] == '/' && p[2] == '/' ? (int)(p + 3 - s) : 0;
}

/* Where an address's host part starts and ends (after "scheme://", before the path) */
static const char *authority(const char *url, const char **end)
{
    const char *s = url + url_has_scheme(url);
    for (*end = s; **end && **end != '/' && **end != '?' && **end != '#'; (*end)++) {}
    return s;
}

int url_parse(const char *s, Url *u)
{
    const char *p, *end;
    long n;
    int k;
    memset(u, 0, sizeof *u);
    while (*s == ' ') s++;
    if (strlen(s) >= URL_MAX) return URL_LONG;
    for (k = 0; k < NSCHEMES && !prefix_ci(s, SCHEMES[k]); k++) {}
    if (k < NSCHEMES) { u->scheme = (char)k; s += strlen(SCHEMES[k]); }
    else if ((k = url_has_scheme(s)) != 0) {
        if (!other_named(s, k - 3, u->name)) return -1;  /* a scheme no Plug-In has */
        u->scheme = SCHEME_OTHER;
        s += k;
    }
    for (end = s; *end && *end != '/' && *end != '?' && *end != '#'; end++) {}
    /* user:password@ before the host (the last @, as a password may hold one) */
    for (p = end; p > s && p[-1] != '@'; p--) {}
    if (p > s) {
        const char *colon = memchr(s, ':', p - 1 - s);
        if (colon) {
            decode(s, colon - s, u->user, sizeof u->user);
            decode(colon + 1, p - 1 - colon - 1, u->pass, sizeof u->pass);
        } else decode(s, p - 1 - s, u->user, sizeof u->user);
        s = p;
    }
    n = end - s;
    if (n >= (long)sizeof u->host || (n == 0 && u->scheme != SCHEME_FILE)) return -1;
    memcpy(u->host, s, n);
    if (u->scheme == SCHEME_MILL) for (k = 0; u->host[k]; k++) u->host[k] |= 32;  /* mill://About is mill://about */
    if ((url_is_web(u->scheme) || u->scheme == SCHEME_OTHER) && (p = strchr(u->host, ':'))) {
        /* 1 to 65535; nothing after the colon is no port */
        long port = 0;
        char *colon = (char *)p;
        for (p++; *p; p++) {
            if (*p < '0' || *p > '9' || (port = port * 10 + (*p - '0')) > 65535) return -1;
        }
        if (p > colon + 1 && !port) return -1;
        u->port = (unsigned short)port;
        *colon = 0;
        if (!u->host[0]) return -1;
    }
    p = end;
    {
        const char *hash = strchr(p, '#');
        u->path = p;
        u->path_len = (int)(hash ? hash - p : (long)strlen(p));
        u->path_root = *p != '/';
        if (hash) { strncpy(u->fragment, hash + 1, sizeof u->fragment - 1); }
    }
    return 0;
}

int url_path(const Url *u, char *out, int size)
{
    int n = u->path_root + u->path_len;
    if (n >= size) return -1;
    if (u->path_root) out[0] = '/';
    memcpy(out + u->path_root, u->path, u->path_len);
    out[n] = 0;
    return n;
}

int url_set_query(char *url, int size, const char *query)
{
    size_t n = strcspn(url, "?#"), q = strlen(query);
    if ((long)(n + 1 + q) >= (size < URL_MAX ? size : URL_MAX)) return URL_LONG;
    url[n] = '?';
    memcpy(url + n + 1, query, q + 1);
    return 0;
}

static int put_login(char *url, int size, const char *user, const char *pass);

int url_format(const Url *u, char *out, int out_size)
{
    /* the part before the path, then the path moved into place after it (it may be in out) */
    char o[160];
    int n, root = u->path_root, plen = u->path_len;
    if (u->scheme == SCHEME_FILE) n = sprintf(o, "file://");
    else if (u->scheme == SCHEME_MILL) {
        n = sprintf(o, "mill://%s", u->host);
        if (root ? !plen : plen == 1) root = plen = 0;  /* mill://about, not mill://about/ */
    }
    else if (u->scheme == SCHEME_OTHER) {
        if (u->port) n = sprintf(o, "%s://%s:%u", u->name, u->host, u->port);
        else n = sprintf(o, "%s://%s", u->name, u->host);
    }
    else if (!u->port || u->port == (u->scheme == SCHEME_HTTPS ? 443 : 80)) n = sprintf(o, "%s%s", SCHEMES[(int)u->scheme], u->host);
    else n = sprintf(o, "%s%s:%u", SCHEMES[(int)u->scheme], u->host, u->port);
    if (n + root + plen >= out_size) return -1;
    memmove(out + n + root, u->path, plen);
    if (root) out[n] = '/';
    memcpy(out, o, n);
    out[n + root + plen] = 0;
    if (u->user[0]) return put_login(out, out_size, u->user, u->pass);
    return n + root + plen;
}

void url_strip_login(char *url)
{
    const char *end, *s = authority(url, &end), *at;
    for (at = end; at > s && at[-1] != '@'; at--) {}
    if (at > s) memmove((char *)s, at, strlen(at) + 1);
}

/* s %-encoded so it can't end the user or password early, into out (NULL: only counted).
   Its length. */
static int encode(const char *s, char *out)
{
    static const char digits[] = "0123456789ABCDEF";
    int o = 0;
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        if (c <= ' ' || c >= 127 || strchr(":@/?#%[]\\", c)) {
            if (out) { out[o] = '%'; out[o + 1] = digits[c >> 4]; out[o + 2] = digits[c & 15]; }
            o += 3;
        } else {
            if (out) out[o] = (char)c;
            o++;
        }
    }
    return o;
}

/* url (in size bytes) with user:password@ put in, in place of any there: its length, or -1
   if it won't fit (url is then without a login) */
static int put_login(char *url, int size, const char *user, const char *pass)
{
    const char *end;
    char *s;
    int len, n;
    url_strip_login(url);
    len = (int)strlen(url);
    if (!user[0]) return len;
    n = encode(user, NULL) + (pass[0] ? 1 + encode(pass, NULL) : 0) + 1;
    if (len + n >= size) return -1;
    s = (char *)authority(url, &end);
    memmove(s + n, s, strlen(s) + 1);
    s += encode(user, s);
    if (pass[0]) { *s++ = ':'; s += encode(pass, s); }
    *s = '@';
    return len + n;
}

int url_with_login(const char *url, const char *user, const char *pass, char *out, int out_size)
{
    size_t n = strlen(url);
    if ((int)n >= out_size) return -1;
    memmove(out, url, n + 1);
    return put_login(out, out_size, user, pass) < 0 ? -1 : 0;
}

int url_referer(const char *page, const char *target, char *out, int out_size)
{
    Url p, t;
    char *c;
    if (!page || !url_has_scheme(page) || url_parse(page, &p) || !url_is_web(p.scheme)) return 0;
    memset(p.pass, 0, sizeof p.pass);
    /* an https: page's address doesn't go out over plain http: */
    if (p.scheme == SCHEME_HTTPS && (url_parse(target, &t) || t.scheme != SCHEME_HTTPS)) return 0;
    if ((int)strlen(page) >= out_size) return 0;
    strcpy(out, page);
    url_strip_login(out);
    if ((c = strchr(out, '#'))) *c = 0;
    for (c = out; *c; c++) if ((unsigned char)*c < ' ' || *c == 127) return 0;  /* one header line */
    return 1;
}

/* Remove "." and ".." segments from an absolute path (and any query after it), in place.
   It never grows: what's written is never past what's read. */
static void normalize(char *path)
{
    char *q = path + strcspn(path, "?"), *r = path, *w = path;
    if (*path != '/') return;
    while (r < q) {
        char *seg = r + 1, *e = seg;
        long len;
        int last;
        while (e < q && *e != '/') e++;
        len = e - seg;
        last = e >= q;
        if (len == 1 && seg[0] == '.') { if (last) *w++ = '/'; }
        else if (len == 2 && seg[0] == '.' && seg[1] == '.') {
            /* drop the last segment written */
            while (w > path && w[-1] != '/') w--;
            if (w > path) w--;
            if (last) *w++ = '/';
        } else {
            *w++ = '/';
            memmove(w, seg, len);
            w += len;
        }
        r = e;
    }
    if (w == path) *w++ = '/';
    memmove(w, q, strlen(q) + 1);
}

/* The path of an address made by url_format, to normalize */
static char *path_of(char *url)
{
    const char *end;
    authority(url, &end);
    return (char *)end;
}

/* A colon before any '/', '?' or '#' means a scheme Mill doesn't know */
static int other_scheme(const char *href)
{
    const char *colon = strchr(href, ':'), *first = strpbrk(href, "/?#");
    return colon && (!first || colon < first);
}

/* ---- members of archives: kit.zip#/docs/readme.txt (Mill 2.1) ---- */

/* Where a member path starts (after "#/"), or NULL */
static const char *member_at(const char *url)
{
    const char *h = strchr(url, '#');
    return h && h[1] == '/' ? h + 2 : NULL;
}

size_t url_doc_len(const char *url)
{
    const char *m = member_at(url), *h;
    if (m) return (h = strchr(m, '#')) ? (size_t)(h - url) : strlen(url);
    return (h = strchr(url, '#')) ? (size_t)(h - url) : strlen(url);
}

const char *url_anchor(const char *url)
{
    const char *m = member_at(url), *h = strchr(m ? m : url, '#');
    return h ? h + 1 : "";
}

int url_member(const char *url, char *path, int size)
{
    const char *m = member_at(url);
    if (!m) { if (size > 0) path[0] = 0; return 0; }
    return decode(m, (long)strcspn(m, "#"), path, size) ? 1 : -1;
}

int url_member_encode(const char *path, char *out, int size)
{
    static const char hexd[] = "0123456789ABCDEF";
    int o = 0;
    for (; *path; path++) {
        unsigned char c = (unsigned char)*path;
        if (c <= ' ' || c >= 127 || strchr("%#?\"<>&", c)) {
            if (o + 3 >= size) return -1;
            out[o++] = '%';
            out[o++] = hexd[c >> 4];
            out[o++] = hexd[c & 15];
        } else {
            if (o + 1 >= size) return -1;
            out[o++] = (char)c;
        }
    }
    out[o] = 0;
    return o;
}

/* href (no scheme, not starting with '/' or '?') against base's member path: the folder of
   the member, then href's parts; ".." stops at the archive's top, never above it */
static int member_resolve(const char *base, const char *m, const char *href, char *out, int out_size)
{
    char *path;
    const char *hash = strchr(href, '#'), *p;
    long n = 0, hlen = hash ? hash - href : (long)strlen(href);
    int o = (int)(m - base);
    if (hlen == 0) {
        /* "#name": an anchor in the same member */
        size_t d = url_doc_len(base);
        if ((int)(d + strlen(href) + 1) > out_size || d + strlen(href) >= URL_MAX) return URL_LONG;
        memcpy(out, base, d);
        strcpy(out + d, href);
        return 0;
    }
    /* the member's folder, then href, after the archive's address in out */
    for (p = m; *p && *p != '#'; p++) {}
    while (p > m && p[-1] != '/') p--;
    if ((p - base) + hlen + (hash ? (long)strlen(hash) : 0) >= (out_size < URL_MAX ? out_size : URL_MAX)) return URL_LONG;
    memcpy(out, base, p - base);
    memcpy(out + (p - base), href, hlen);
    out[(p - base) + hlen] = 0;
    path = out + o;
    /* "." and ".." parts, in place */
    {
        char *r = path, *w = path;
        while (*r) {
            char *e = strchr(r, '/');
            long len = e ? e - r : (long)strlen(r);
            if (len == 1 && r[0] == '.') {}
            else if (len == 2 && r[0] == '.' && r[1] == '.') {
                if (w > path) { w--; while (w > path && w[-1] != '/') w--; }
            } else if (len > 0) {
                memmove(w, r, len);
                w += len;
                if (e) *w++ = '/';
            }
            if (!e) break;
            r = e + 1;
        }
        *w = 0;
        n = w - path;
    }
    (void)n;
    if (hash) strcat(out, hash);
    return 0;
}

int url_resolve(const char *base, const char *href, char *out, int out_size)
{
    Url b, r;
    const char *frag = NULL, *m;
    int e;
    while (*href == ' ') href++;
    if ((m = member_at(base)) != NULL && !url_has_scheme(href) && !other_scheme(href) && href[0] != '/' && href[0] != '?')
        return member_resolve(base, m, href, out, out_size);
    if (url_has_scheme(href)) {
        frag = strchr(href, '#');
        if ((e = url_parse(href, &r)) != 0) return e;  /* a scheme Mill doesn't know, or too long */
        if (url_format(&r, out, out_size) < 0) return URL_LONG;
        if (r.scheme != SCHEME_OTHER) normalize(path_of(out));  /* a Plug-In's paths are its own */
    } else if (other_scheme(href)) {
        return -1;  /* mailto:, ftp:, javascript: ... */
    } else {
        if ((e = url_parse(base, &b)) != 0) return e;
        r = b;
        r.fragment[0] = 0;
        if (href[0] == '#') {
            frag = href;
            if (url_format(&r, out, out_size) < 0) return URL_LONG;
        } else if (href[0] == '/' && href[1] == '/') {
            /* the base's scheme, then href: made in out, then put in order there */
            int n;
            if (b.scheme == SCHEME_OTHER) n = snprintf(out, out_size, "%s:%s", b.name, href);
            else n = snprintf(out, out_size, "%.*s%s", (int)(strchr(SCHEMES[(int)b.scheme], ':') + 1 - SCHEMES[(int)b.scheme]),
                              SCHEMES[(int)b.scheme], href);
            if (n >= out_size) return URL_LONG;
            if ((e = url_parse(out, &r)) != 0) return e;
            if (url_format(&r, out, out_size) < 0) return URL_LONG;
        } else {
            /* the new path in out (the base's folder or path, then href), then the rest put before it */
            const char *hash = strchr(href, '#');
            long hlen = hash ? hash - href : (long)strlen(href), keep;
            if (href[0] == '/') keep = 0;
            else {
                keep = (long)(memchr(b.path, '?', b.path_len) ? (const char *)memchr(b.path, '?', b.path_len) - b.path : b.path_len);
                if (href[0] != '?') while (keep > 0 && b.path[keep - 1] != '/') keep--;
            }
            if (b.path_root && href[0] != '/') keep = 0;
            if (keep + hlen + 1 >= out_size) return URL_LONG;
            if (b.path_root && href[0] != '/') out[keep++] = '/';
            else memmove(out, b.path, keep);
            memcpy(out + keep, href, hlen);
            r.path = out;
            r.path_len = (int)(keep + hlen);
            r.path_root = 0;
            if (url_format(&r, out, out_size) < 0) return URL_LONG;
            normalize(path_of(out));
            frag = hash;
        }
    }
    /* the fragment as it was written (a member path may be longer than Url's) */
    if (frag && frag[1]) {
        if ((int)(strlen(out) + strlen(frag)) >= out_size) return URL_LONG;
        strcat(out, frag);
    }
    return strlen(out) >= URL_MAX ? URL_LONG : 0;
}

int url_scroll_only(const char *url, const char *shown, int how)
{
    /* the document's part: a member's "#/" path is in it (a new member is a new page) */
    size_t n = url_doc_len(url);
    if (how == URL_OPEN_RELOAD || (how == URL_OPEN_LINK && url[n] != '#')) return 0;
    return n == url_doc_len(shown) && !strncmp(url, shown, n);
}
