/* Reading the Cookies file, which Mill does once as it starts. It's apart from cookie.c so it
   can go in the Start code segment (mill.segmap) with the rest of what Mill does once. */
#include <stdlib.h>
#include <string.h>

#include "cookie.h"

static char *copy(const char *s, long n, int lowercase)
{
    char *c = malloc(n + 1);
    long i;
    if (!c) return NULL;
    for (i = 0; i < n; i++) c[i] = lowercase && s[i] >= 'A' && s[i] <= 'Z' ? (char)(s[i] + 32) : s[i];
    c[n] = 0;
    return c;
}

long jar_whole_lines(const char *text, long len)
{
    while (len > 0 && text[len - 1] != '\r' && text[len - 1] != '\n') len--;
    return len;
}

void jar_load(Jar *j, const char *text, long len, unsigned long now)
{
    const char *p = text, *end = text + len;
    unsigned long before = j->changes;
    while (p < end) {
        const char *f[7], *line = p, *s;
        long fl[7], i;
        int n = 0;
        while (p < end && *p != '\r' && *p != '\n') p++;
        /* seven fields, split at tabs, with no more after them */
        for (s = line; n < 7; s++) {
            f[n] = s;
            while (s < p && *s != '\t') s++;
            fl[n] = s - f[n];
            n++;
            if (s == p) break;
        }
        if (n == 7 && f[6] + fl[6] == p && *line != '#' && fl[2] && *f[2] == '/' && fl[4] && fl[5]) {
            unsigned long unix = 0, expires;
            int sub = fl[1] == 4 && !memcmp(f[1], "TRUE", 4), secure = fl[3] == 4 && !memcmp(f[3], "TRUE", 4);
            for (i = 0; i < fl[4] && f[4][i] >= '0' && f[4][i] <= '9'; i++)
                unix = unix > 400000000UL ? 0xFFFFFFFFUL : unix * 10 + (unsigned long)(f[4][i] - '0');
            expires = unix > 0xFFFFFFFFUL - COOKIE_UNIX_EPOCH ? 0xFFFFFFFFUL : unix + COOKIE_UNIX_EPOCH;
            if (*f[0] == '.') { f[0]++; fl[0]--; }
            if (i == fl[4] && fl[0] && expires > now) {
                char *domain = copy(f[0], fl[0], 1), *cpath = copy(f[2], fl[2], 0);
                if (domain && cpath) jar_add(j, f[5], fl[5], f[6], fl[6], domain, cpath, expires, !sub, secure, now);
                else { free(domain); free(cpath); }
            }
        }
        if (p < end) p++;
    }
    j->changes = before;
}
