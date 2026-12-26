/* Settings an older Mill saved, brought up to this one's (mac_init.c's settings_migrate) */
#ifndef MILL_MIGRATE_H
#define MILL_MIGRATE_H

#include "bookmarks.h"

/* What changes in settings saved by version saved_by. It's NULL before 2.1, which saved none.
   - An older Mill's own User-Agent becomes agent, this one's. One the user wrote is kept.
   - Before 2.1, welcome=yes, so the welcome page opens once. 2.0's default fonts,
     font_prop=Times and font_fixed=Courier, become serif and mono, the defaults now. That's
     Mill Serif and Mill Mono with Web Fonts, or Times and Courier without, which changes nothing.
   - 2.1 to 2.1.4 showed their starting bookmarks in any slot the user never saved. If the user
     saved some, the rest are saved now as those versions showed them, so the user's own list
     looks the same. Without any saved, the list is still Mill's starting one. Mills before 2.1
     had no starting bookmarks, so their settings stay as they are.
   The caller saves the version. */
void settings_upgrade(const SettingsIO *io, const char *saved_by, const char *agent, const char *serif, const char *mono);

/* The longest settings file Mill reads. It reads all of a file up to this size, and turns
   away a longer one rather than read part of it. Ten bookmarks with the longest addresses,
   a home page as long and every other setting fit with room to spare. */
#define SETTINGS_FILE_MAX 65536L

/* Reads the text of a settings file, len bytes at text, and gives put each name and value.
   Each line holds one name=value. Lines that start with # are notes. Spaces before a name,
   after it, and before a value are skipped. */
void settings_parse(const char *text, long len, void (*put)(const char *name, long nlen, const char *value, long vlen));

#endif
