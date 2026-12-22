/* Mill's ten bookmark slots, kept in the settings as bookmark1 to bookmark10. Each holds
   "address title", or "" when it's empty. Until a bookmark is saved, Mill shows its starting
   bookmarks. The first save saves all ten slots as they're shown, and from then on the list
   is the user's own and Mill shows only what's saved. */
#ifndef MILL_BOOKMARKS_H
#define MILL_BOOKMARKS_H

/* Mill's settings, as mac_local.c keeps them. get gives dflt for one that isn't there. */
typedef struct {
    const char *(*get)(const char *name, const char *dflt);
    void (*put)(const char *name, const char *value);
} SettingsIO;

#define BOOKMARK_SLOTS 10

/* Says whether any slot was ever saved. One saved slot makes the list the user's own. */
int bookmarks_saved(const SettingsIO *io);

/* Gives slot n, counting from 0. Until a slot is saved, that's first[n], or "" past the
   n_first starting bookmarks. */
const char *bookmark_get(const SettingsIO *io, const char *const *first, int n_first, int n);

/* Saves v in slot n. If no slot was saved before, all ten are saved first as they're shown. */
void bookmark_save(const SettingsIO *io, const char *const *first, int n_first, int n, const char *v);

/* Saves each slot that was never saved with what list has for it, or "" past its n_list */
void bookmarks_keep(const SettingsIO *io, const char *const *list, int n_list);

#endif
