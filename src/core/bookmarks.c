/* Mill's bookmark slots in the settings (see bookmarks.h) */
#include <stdio.h>

#include "bookmarks.h"

static void slot_name(int n, char *name)
{
    sprintf(name, "bookmark%d", n + 1);
}

static const char *slot(const SettingsIO *io, int n)
{
    char name[16];
    slot_name(n, name);
    return io->get(name, NULL);
}

int bookmarks_saved(const SettingsIO *io)
{
    int n;
    for (n = 0; n < BOOKMARK_SLOTS; n++) if (slot(io, n)) return 1;
    return 0;
}

const char *bookmark_get(const SettingsIO *io, const char *const *first, int n_first, int n)
{
    const char *v;
    if (n < 0 || n >= BOOKMARK_SLOTS) return "";
    if ((v = slot(io, n))) return v;
    if (bookmarks_saved(io)) return "";
    return n < n_first ? first[n] : "";
}

void bookmark_save(const SettingsIO *io, const char *const *first, int n_first, int n, const char *v)
{
    char name[16];
    if (n < 0 || n >= BOOKMARK_SLOTS) return;
    if (!bookmarks_saved(io)) bookmarks_keep(io, first, n_first);
    slot_name(n, name);
    io->put(name, v);
}

void bookmarks_keep(const SettingsIO *io, const char *const *list, int n_list)
{
    char name[16];
    int n;
    for (n = 0; n < BOOKMARK_SLOTS; n++) {
        if (slot(io, n)) continue;
        slot_name(n, name);
        io->put(name, n < n_list ? list[n] : "");
    }
}
