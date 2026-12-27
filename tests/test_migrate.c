/* Host tests for bringing an older Mill's settings up to this one's and reading the settings
   file (src/core/migrate.c), and for the bookmark slots in the settings (src/core/bookmarks.c). Each upgrade case is a settings
   file's lines, what Web Fonts makes the defaults, and what settings_upgrade should leave. */
#include <stdio.h>
#include <string.h>

#include "../src/core/bookmarks.h"
#include "../src/core/migrate.h"
#include "../src/core/url.h"

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); failures++; } } while (0)

#define AGENT "Mozilla/4.0 (compatible; Mill/3.0; Macintosh; 68K)"

static char names[32][32], values[32][128];
static int n;

static const char *get(const char *name, const char *dflt)
{
    int i;
    for (i = 0; i < n; i++) if (!strcmp(names[i], name)) return values[i];
    return dflt;
}

static void put(const char *name, const char *value)
{
    int i;
    for (i = 0; i < n && strcmp(names[i], name); i++) {}
    if (i == n) strcpy(names[n++], name);
    strcpy(values[i], value);
}

static const SettingsIO io = { get, put };

/* lines: "name=value", ending with NULL */
static void load(const char *const *lines)
{
    n = 0;
    for (; *lines; lines++) {
        const char *eq = strchr(*lines, '=');
        sprintf(names[n], "%.*s", (int)(eq - *lines), *lines);
        strcpy(values[n++], eq + 1);
    }
}

/* 2.1.4's starting bookmarks */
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

/* Mill's starting bookmarks (mac_local.c's first_bookmarks) */
static const char *const first30[] = {
    "http://welcome.1in1e6.com/ Welcome to the Internet",
    "http://frogfind.com/ FrogFind",
    "http://info.cern.ch/ The First Web Site",
    "gopher://gopher.floodgap.com/ Floodgap Gopher",
    "ftp://ftp.funet.fi/pub/mac/info-mac/ Info-Mac Archive",
    "finger://graph.no/oslo Weather by Finger",
    "dict://dict.org/d:internet Dictionary",
    "time://time-a-wwv.nist.gov/ Correct Time"
};

static void upgrade(const char *const *lines, int web_fonts)
{
    load(lines);
    settings_upgrade(&io, get("version", NULL), AGENT, web_fonts ? "Mill Serif" : "Times", web_fonts ? "Mill Mono" : "Courier");
}

/* Whether bookmark1 to bookmark10 are all saved, as want's ten */
static int slots(const char *const *want)
{
    char name[16];
    int i;
    for (i = 0; i < 10; i++) {
        const char *v;
        sprintf(name, "bookmark%d", i + 1);
        v = get(name, NULL);
        if (!v) { printf("  %s isn't saved\n", name); return 0; }
        if (strcmp(v, want[i])) { printf("  %s=%s, not %s\n", name, v, want[i]); return 0; }
    }
    return 1;
}

/* Whether Mill shows want's ten, with first as its starting bookmarks */
static int shown(const char *const *first, int n_first, const char *const *want)
{
    int i;
    for (i = 0; i < 10; i++) {
        const char *v = bookmark_get(&io, first, n_first, i);
        if (strcmp(v, want[i])) { printf("  slot %d shows %s, not %s\n", i + 1, v, want[i]); return 0; }
    }
    return 1;
}

static int is(const char *name, const char *want)
{
    const char *v = get(name, NULL);
    if (!want) return v == NULL;
    return v && !strcmp(v, want);
}

/* settings_parse's names and values, as it gave them */
static int parsed;
static long parsed_len[200];
static char parsed_last[64];

static void parse_put(const char *name, long nlen, const char *value, long vlen)
{
    if (parsed < 200) parsed_len[parsed] = vlen;
    parsed++;
    snprintf(parsed_last, sizeof parsed_last, "%.*s=%.*s", (int)nlen, name, vlen > 20 ? 20 : (int)vlen, value);
}

/* A settings file as long as Mill's can be: a home page and ten bookmarks with the longest
   addresses, each with a long title, and many more settings. All of it fits in
   SETTINGS_FILE_MAX, and all of it is read, past the 16 KB that Mill once read. */
static void test_parse(void)
{
    static char text[SETTINGS_FILE_MAX + 1];
    long len = 0;
    int i, j;
    len += sprintf(text, "# Mill\325s settings\rhomepage=http://example.com/");
    for (j = (int)strlen("http://example.com/"); j < URL_MAX - 1; j++) text[len++] = 'h';
    text[len++] = '\r';
    for (i = 1; i <= 10; i++) {
        len += sprintf(text + len, "bookmark%d=http://example.com/", i);
        for (j = (int)strlen("http://example.com/"); j < URL_MAX - 1; j++) text[len++] = 'a' + i;
        text[len++] = ' ';
        for (j = 0; j < 140; j++) text[len++] = 'T';
        text[len++] = '\r';
    }
    for (i = 0; i < 140; i++) len += sprintf(text + len, "plugin.setting%d=%064d\r", i, i);
    len += sprintf(text + len, "  last = one");
    CHECK(len > 16384);
    CHECK(len <= SETTINGS_FILE_MAX);
    parsed = 0;
    settings_parse(text, len, parse_put);
    CHECK(parsed == 1 + 10 + 140 + 1);
    CHECK(parsed_len[0] == URL_MAX - 1);
    CHECK(parsed_len[10] == URL_MAX - 1 + 1 + 140);
    CHECK(!strcmp(parsed_last, "last=one"));

    /* notes, blank lines, lines without =, and line ends of each kind */
    parsed = 0;
    {
        static const char lines[] = "#a=b\r\n\r= x\nnone\r k =v \r";
        settings_parse(lines, sizeof lines - 1, parse_put);
    }
    CHECK(parsed == 1);
    CHECK(!strcmp(parsed_last, "k=v "));
}

int main(void)
{
    /* 2.0.1's settings, saved in Settings with its default fonts: Web Fonts' now */
    static const char *const v201[] = { "homepage=mill://about", "font_prop=Times", "font_fixed=Courier",
        "user_agent=Mozilla/1.22 (compatible; Mill/2.0.1; Macintosh; 68K)", NULL };
    static const char *const v201_mono[] = { "font_fixed=Courier", NULL };
    static const char *const v20_chosen[] = { "font_prop=Geneva", "font_fixed=Monaco", NULL };
    static const char *const v20_none[] = { "homepage=http://example.com/", NULL };
    static const char *const v20_off[] = { "welcome=no", NULL };
    static const char *const v21[] = { "version=2.1", "font_prop=Times", "font_fixed=Courier", "welcome=no", NULL };
    static const char *const v21_unset[] = { "version=2.1", NULL };
    static const char *const own_agent[] = { "user_agent=Mozilla/1.22 (compatible; Mill/2.0 beta; Macintosh; 68K)", NULL };
    static const char *const other_agent[] = { "user_agent=Lynx/2.7", NULL };
    static const char *const v19_agent[] = { "version=1.9", "user_agent=Mozilla/1.22 (compatible; Mill/1.9; Macintosh; 68K)", NULL };
    static const char *const v214_agent[] = { "version=2.1.4", "user_agent=Mozilla/1.22 (compatible; Mill/2.1.4; Macintosh; 68K)", NULL };
    static const char *const v30_agent[] = { "version=3.0d1", "user_agent=Mozilla/4.0 (compatible; Mill/3.0d1; Macintosh; 68K)", NULL };
    static const char *const typed_agent[] = { "version=2.1.4", "user_agent=Mozilla/1.22 (compatible; MyMac/1.0; Macintosh; 68K)", NULL };
    static const char *const typed4_agent[] = { "version=2.1.4", "user_agent=Mozilla/4.0 (compatible; MSIE 4.0; Mac_68000)", NULL };

    upgrade(v201, 1);
    CHECK(is("font_prop", "Mill Serif"));
    CHECK(is("font_fixed", "Mill Mono"));
    CHECK(is("welcome", "yes"));
    CHECK(is("user_agent", AGENT));
    CHECK(is("homepage", "mill://about"));

    /* the upgrade the user tested: only Courier saved */
    upgrade(v201_mono, 1);
    CHECK(is("font_fixed", "Mill Mono"));
    CHECK(is("font_prop", NULL));

    /* without Web Fonts the defaults are still Times and Courier */
    upgrade(v201, 0);
    CHECK(is("font_prop", "Times"));
    CHECK(is("font_fixed", "Courier"));
    CHECK(is("welcome", "yes"));

    /* fonts the user chose in 2.0 stay */
    upgrade(v20_chosen, 1);
    CHECK(is("font_prop", "Geneva"));
    CHECK(is("font_fixed", "Monaco"));

    /* no fonts saved: none are written (the defaults apply) */
    upgrade(v20_none, 1);
    CHECK(is("font_prop", NULL));
    CHECK(is("font_fixed", NULL));
    CHECK(is("welcome", "yes"));
    CHECK(is("user_agent", NULL));

    /* before 2.1 there was no welcome setting: on once, whatever the file says */
    upgrade(v20_off, 1);
    CHECK(is("welcome", "yes"));

    /* 2.1's own settings: fonts chosen in 2.1 and the welcome setting stay */
    upgrade(v21, 1);
    CHECK(is("font_prop", "Times"));
    CHECK(is("font_fixed", "Courier"));
    CHECK(is("welcome", "no"));
    upgrade(v21_unset, 1);
    CHECK(is("welcome", NULL));

    /* User-Agents: an older Mill's becomes this one's; one the user wrote stays */
    upgrade(own_agent, 1);
    CHECK(is("user_agent", "Mozilla/1.22 (compatible; Mill/2.0 beta; Macintosh; 68K)"));   /* a space: not Mill's */
    upgrade(other_agent, 1);
    CHECK(is("user_agent", "Lynx/2.7"));
    upgrade(v19_agent, 1);
    CHECK(is("user_agent", AGENT));
    CHECK(is("welcome", NULL));     /* a version was saved: not before 2.1 */
    /* 2.1.4's Mozilla/1.22 becomes Mozilla/4.0, and a 3.0 build's is brought up to date */
    upgrade(v214_agent, 1);
    CHECK(is("user_agent", AGENT));
    upgrade(v30_agent, 1);
    CHECK(is("user_agent", AGENT));
    /* ones the user typed stay, whatever Mozilla version they start with */
    upgrade(typed_agent, 1);
    CHECK(is("user_agent", "Mozilla/1.22 (compatible; MyMac/1.0; Macintosh; 68K)"));
    upgrade(typed4_agent, 1);
    CHECK(is("user_agent", "Mozilla/4.0 (compatible; MSIE 4.0; Mac_68000)"));

    /* bookmarks */
    {
        static const char *const none[] = { NULL };
        static const char *const want30[] = { first30[0], first30[1], first30[2], first30[3], first30[4], first30[5],
            first30[6], first30[7], "", "" };
        static const char *const mine30[] = { first30[0], first30[1], first30[2], "http://example.com/ Mine", first30[4],
            first30[5], first30[6], first30[7], "", "" };
        /* a later Mill with one more starting bookmark, in the middle */
        static const char *const later[] = { first30[0], first30[1], "http://example.org/ New", first30[2], first30[3],
            first30[4], first30[5], first30[6], first30[7] };
        static const char *const blank10[] = { "", "", "", "", "", "", "", "", "", "" };
        /* 2.1.4's settings with CERN retitled, Floodgap emptied and one added in slot 9 */
        static const char *const v214[] = { "version=2.1.4",
            "bookmark3=http://info.cern.ch/ CERN", "bookmark4=", "bookmark9=http://example.com/ Mine", NULL };
        static const char *const v214_want[] = { first21[0], first21[1], "http://info.cern.ch/ CERN", "",
            first21[4], first21[5], first21[6], first21[7], "http://example.com/ Mine", "" };
        /* 2.1.4's with all ten saved as its starting list, which is the user's own and stays */
        static const char *const v214_all[] = { "version=2.1.4",
            "bookmark1=http://welcome.1in1e6.com/ Welcome to the Internet",
            "bookmark2=http://frogfind.com/ FrogFind",
            "bookmark3=http://info.cern.ch/ The First Web Site",
            "bookmark4=gopher://gopher.floodgap.com/ Floodgap Gopher",
            "bookmark5=ftp://ftp.funet.fi/pub/mac/info-mac/ Info-Mac Archive",
            "bookmark6=finger://graph.no/oslo Weather by Finger",
            "bookmark7=dict://dict.org/d:internet Dictionary",
            "bookmark8=time://time.nist.gov/ Correct Time",
            "bookmark9=", "bookmark10=", NULL };
        static const char *const v214_all_want[] = { first21[0], first21[1], first21[2], first21[3], first21[4],
            first21[5], first21[6], first21[7], "", "" };
        /* the 2.1 builds still called 2.0.1 saved their own starting seven, and those stay */
        static const char *const dev201[] = { "font_fixed=Courier",
            "user_agent=Mozilla/1.22 (compatible; Mill/2.0.1; Macintosh; 68K)",
            "bookmark1=http://welcome.1in1e6.com/ Welcome to the Internet",
            "bookmark2=http://frogfind.com/ FrogFind",
            "bookmark3=http://info.cern.ch/ The First Web Site",
            "bookmark4=http://www.textfiles.com/ textfiles.com",
            "bookmark5=gopher://gopher.floodgap.com/ Floodgap Gopher",
            "bookmark6=ftp://ftp.jussieu.fr/pub/mac/info-mac/ Info-Mac Archive",
            "bookmark7=time://time.nist.gov/ Correct Time",
            "bookmark8=", "bookmark9=", "bookmark10=", NULL };
        static const char *const dev201_want[] = {
            "http://welcome.1in1e6.com/ Welcome to the Internet", "http://frogfind.com/ FrogFind",
            "http://info.cern.ch/ The First Web Site", "http://www.textfiles.com/ textfiles.com",
            "gopher://gopher.floodgap.com/ Floodgap Gopher", "ftp://ftp.jussieu.fr/pub/mac/info-mac/ Info-Mac Archive",
            "time://time.nist.gov/ Correct Time", "", "", "" };
        /* released 2.0.1, which had no starting bookmarks, with the user's own in 1 and 9 */
        static const char *const own20[] = { "bookmark1=http://example.com/ Mine",
            "bookmark9=gopher://gopher.floodgap.com/ Gopher", NULL };
        static const char *const own20_want[] = { "http://example.com/ Mine", "", "", "", "", "", "", "",
            "gopher://gopher.floodgap.com/ Gopher", "" };
        /* released 2.0.1 saved all ten empty from its Settings page, and they stay empty */
        static const char *const empty[] = { "bookmark1=", "bookmark2=", "bookmark3=", "bookmark4=", "bookmark5=",
            "bookmark6=", "bookmark7=", "bookmark8=", "bookmark9=", "bookmark10=", NULL };
        static const char *const v30[] = { "version=3.0d1", "bookmark2=http://example.com/ Mine", NULL };

        /* a new Mill shows its eight, and slots 9 and 10 are empty */
        load(none);
        CHECK(!bookmarks_saved(&io));
        CHECK(shown(first30, 8, want30));
        CHECK(!strcmp(bookmark_get(&io, first30, 8, -1), "") && !strcmp(bookmark_get(&io, first30, 8, 10), ""));
        /* saving one saves all ten as they were shown */
        bookmark_save(&io, first30, 8, 3, "http://example.com/ Mine");
        CHECK(bookmarks_saved(&io));
        CHECK(slots(mine30));
        /* a later change to the starting bookmarks doesn't touch the saved list */
        CHECK(shown(later, 9, mine30));
        bookmark_save(&io, later, 9, 9, "http://example.net/ Ten");
        CHECK(!strcmp(get("bookmark3", ""), first30[2]) && !strcmp(get("bookmark10", ""), "http://example.net/ Ten"));
        /* an emptied slot stays empty */
        load(none);
        bookmark_save(&io, first30, 8, 0, "");
        CHECK(!strcmp(bookmark_get(&io, first30, 8, 0), ""));
        CHECK(!strcmp(bookmark_get(&io, first30, 8, 1), first30[1]));
        /* a slot missing from a saved list shows empty, not a starting bookmark */
        load(own20);
        CHECK(shown(first30, 8, own20_want));

        /* 2.1.4's settings with some slots saved look as 2.1.4 showed them */
        upgrade(v214, 1);
        CHECK(slots(v214_want));
        CHECK(shown(first30, 8, v214_want));
        upgrade(v214_all, 1);
        CHECK(slots(v214_all_want));
        /* 2.x settings without bookmarks get the new list */
        upgrade(v214_agent, 1);
        CHECK(!bookmarks_saved(&io));
        CHECK(shown(first30, 8, want30));
        upgrade(v21_unset, 1);
        CHECK(!bookmarks_saved(&io));
        upgrade(v20_none, 1);
        CHECK(!bookmarks_saved(&io));
        CHECK(shown(first30, 8, want30));
        /* settings from before 2.1 stay as they are */
        upgrade(dev201, 1);
        CHECK(slots(dev201_want));
        CHECK(is("user_agent", AGENT));
        CHECK(is("font_fixed", "Mill Mono"));
        upgrade(own20, 1);
        CHECK(shown(first30, 8, own20_want));
        CHECK(is("bookmark2", NULL));
        upgrade(empty, 1);
        CHECK(slots(blank10));
        /* a 3.0 build's settings aren't filled in */
        upgrade(v30, 1);
        CHECK(is("bookmark1", NULL));
    }

    test_parse();

    if (failures) { printf("%d failures\n", failures); return 1; }
    printf("migrate: all passed\n");
    return 0;
}
