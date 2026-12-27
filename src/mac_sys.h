/* What differs between System 6 and System 7, behind one set of calls. sys_init looks
   once for each System 7 feature Mill uses; where one is missing, these fall back to
   what System 6.0.8 and the Plus's ROM have. Files always go through the HFS "H" calls,
   which both have, so only dialogs, folders, resource files, and waiting for events
   take two paths. An FSSpec here is plain data (volume, folder ID, name). */
#ifndef MILL_SYS_H
#define MILL_SYS_H

#include <Multiverse.h>

void sys_init(void);
/* Font packs (mac_init.c): font suitcases ('FFIL') in the Plug-In folder, opened read-only and
   kept open for the session. Every family in them that checks out (each FOND and the FONTs it
   names) is offered in the font settings with the System's. sizes has a bit for each size a
   family has a plain strike for, the Nth bit for the Nth of 9, 10, 12, 14, 18, 24, and 36 point.
   fixed is 1 or 0 once known, -1 before (every letter one width: measured when first needed,
   with the file current). */
typedef struct { short id, ref, sizes, fixed; char name[32]; } PackFam;
typedef struct { short ref; char file[32]; } PackFile;
#define PACK_FAMS 16
#define PACK_FILES 4
extern PackFam pack_fams[PACK_FAMS];
extern short npack_fams;
extern PackFile pack_files[PACK_FILES];
extern short npack_files;
#ifdef MILL_MEMREPORT
extern Handle fonts_map;        /* the suitcase's resource map, for the report */
#endif
extern Boolean sys_fsspec;      /* the File Manager's FSSpec calls */
extern Boolean sys_new_sf;      /* StandardGetFile and StandardPutFile */
extern Boolean sys_find_folder; /* FindFolder, and so a Preferences folder */
extern Boolean sys_wne;         /* WaitNextEvent (System 7, or MultiFinder on System 6) */
extern Boolean sys_outlines;    /* TrueType: the Font Manager's outline calls */
extern Boolean sys_seven;       /* System 7 or later, whose System file has the Finder's generic icons */
extern long sys_gmt_flags;      /* the time zone set in the Map control panel, as cookie_gmt takes it, or 0 */
/* The time now in seconds since 1904 in GMT, as cookie dates count it */
unsigned long sys_gmt_now(void);
/* Apple Events (mac_events.c): sys_init installs the handlers where System 7 has them */
void ae_install(void);
void ae_go(const char *url);    /* mac_main.c: open an address, as Open Location does */
Boolean ae_quit(void);          /* mac_main.c: quit, as Quit does; false if a form stops it */

/* Like FSMakeFSSpec: name is a file's name in folder dir, or a full path ("Disk:a:b")
   with vref and dir 0. fnfErr means only the file itself doesn't exist (spec is filled). */
OSErr file_spec(short vref, long dir, ConstStr255Param name, FSSpec *spec);
OSErr file_open(const FSSpec *spec, SInt8 perm, short *ref);       /* the data fork */
OSErr file_open_rf(const FSSpec *spec, SInt8 perm, short *ref);    /* the resource fork, as bytes */
OSErr file_create(const FSSpec *spec, OSType creator, OSType type);
OSErr file_delete(const FSSpec *spec);
OSErr file_get_info(const FSSpec *spec, FInfo *fi);
OSErr file_set_info(const FSSpec *spec, const FInfo *fi);
OSErr file_rename(const FSSpec *spec, ConstStr255Param name);
/* Sets a folder's modification date to now, or a second past its date when that isn't
   earlier. The Finder reads an open folder again only when its date changes, and a
   rename alone doesn't change it. */
OSErr dir_touch(short vref, long dir);
/* Its forks' lengths; fnfErr if there's no such file */
OSErr file_lengths(const FSSpec *spec, long *data, long *rsrc);
/* Open a file's resources for the Resource Manager; its refNum, or -1 */
short file_open_res(const FSSpec *spec, SInt8 perm);

/* A system folder (FindFolder's kinds; Preferences is made if it's missing). System 6
   has only the System Folder, which stands in for the others. */
OSErr sys_folder(OSType which, short *vref, long *dir);

/* Ask for a file to open, or where to save; false if the person cancels */
Boolean sys_choose_file(FSSpec *spec);
Boolean sys_choose_save(ConstStr255Param prompt, ConstStr255Param name, FSSpec *spec);

/* The next event, waiting up to sleep ticks where the system lets other programs run */
Boolean sys_next_event(EventRecord *ev, long sleep);

/* A reserve of memory, the Mac's "rainy day" block: when the heap is full, the Memory
   Manager is given it (through a grow-zone function), so the Toolbox can still draw,
   put up an alert, and keep Mill working. Before the reserve, the grow-zone function
   calls release_one, again each time it frees something, until it returns 0: it lets go
   of one thing Mill can do without (a cached image) and returns the bytes that freed. It
   must not allocate, or free busy. mem_short takes the reserve back if there's room, and
   says whether it's still gone: memory has run out. */
void mem_init(long (*release_one)(Handle busy));
Boolean mem_short(void);
/* For mill://about: what's free in Mill's heap, counting what can be purged, and the heap's whole size */
void mem_report(long *free, long *total);

#endif
