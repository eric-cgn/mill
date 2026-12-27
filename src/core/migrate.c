/* Settings an older Mill saved, brought up to this one's (see migrate.h) */
#include <stdlib.h>
#include <string.h>

#include "migrate.h"

/* The starting bookmarks of Mill 2.1 to 2.1.4 */
static const char *const first21[] = {
    "http://welcome.1in1e6.com/ Welcome to the Internet",
    "http://frogfind.com/ FrogFind",
    "http://info.cern.ch/ The First Web Site",
    "gopher://gopher.floodgap.com/ Floodgap Gopher",
    "ftp://ftp.funet.fi/pub/mac/info-mac/ Info-Mac Archive",
    "finger://graph.no/oslo Weather by Finger",
    "dict://dict.org/d:internet Dictionary",
    "time://time.nist.gov/ Correct Time"
};

void settings_upgrade(const SettingsIO *io, const char *saved_by, const char *agent, const char *serif, const char *mono)
{
    static const char old[] = "Mozilla/1.22", now[] = "Mozilla/4.0", pre[] = " (compatible; Mill/", post[] = "; Macintosh; 68K)";
    const char *ua = io->get("user_agent", NULL), *ver = NULL;
    /* an older Mill's own User-Agent: Mozilla/1.22 before 3.0, Mozilla/4.0 since, then one
       version with no spaces between pre and post */
    if (ua && !strncmp(ua, old, sizeof old - 1)) ver = ua + sizeof old - 1;
    else if (ua && !strncmp(ua, now, sizeof now - 1)) ver = ua + sizeof now - 1;
    if (ver && !strncmp(ver, pre, sizeof pre - 1)) {
        const char *e = strchr(ver += sizeof pre - 1, ';');
        if (e && e > ver && !strcmp(e, post) && !memchr(ver, ' ', e - ver)) io->put("user_agent", agent);
    }
    if (saved_by) {
        /* the only versions before 3.0 that saved their version are 2.1 to 2.1.4 */
        if (atoi(saved_by) < 3 && bookmarks_saved(io)) bookmarks_keep(io, first21, sizeof first21 / sizeof *first21);
        return;
    }
    io->put("welcome", "yes");
    /* 2.0 saved its defaults by name when Settings was saved; a font chosen since stays */
    if (!strcmp(io->get("font_prop", ""), "Times")) io->put("font_prop", serif);
    if (!strcmp(io->get("font_fixed", ""), "Courier")) io->put("font_fixed", mono);
}

void settings_parse(const char *text, long len, void (*put)(const char *name, long nlen, const char *value, long vlen))
{
    const char *p = text, *end = text + len, *e, *eq;
    while (p < end) {
        long n, nl, vs;
        for (e = p; e < end && *e != '\r' && *e != '\n'; e++) {}
        n = e - p;
        while (n > 0 && *p == ' ') { p++; n--; }
        if (n > 0 && *p != '#' && (eq = memchr(p, '=', n)) != NULL) {
            nl = eq - p;
            vs = nl + 1;
            while (nl > 0 && p[nl - 1] == ' ') nl--;
            while (vs < n && p[vs] == ' ') vs++;
            if (nl) put(p, nl, p + vs, n - vs);
        }
        p = e + (e < end);
    }
}
