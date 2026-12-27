/* What Mill does once, as it starts: reading its settings, connecting at launch,
   and finding the Plug-Ins and copying what each says about itself. In the Start code
   segment with the splash (mill.segmap), which is unloaded once the browser is up. */
#include <Multiverse.h>
#include <stdlib.h>
#include <string.h>

#include "mac_local.h"
#include "mac_net.h"
#include "mac_plugin.h"
#include "mac_screen.h"
#include "mac_sys.h"
#include "mac_start.h"
#include "version.h"
#include "core/migrate.h"

/* ------------------------------------------------------------ Plug-Ins */

static char scheme_list[128];   /* for url_schemes, which keeps it */

static char *dup(const char *s)
{
    char *c;
    if (!s) s = "";
    if ((c = malloc(strlen(s) + 1))) strcpy(c, s);
    return c;
}

/* Mill's own copy of what millOpen said, as the Plug-In's code goes after */
static Boolean keep_info(Plug *p, const MillInfo *in)
{
    short i, k;
    p->name = dup(in->name);
    p->version = dup(in->version);
    p->copyright = dup(in->copyright);
    p->by = dup(in->by);
    p->description = dup(in->description);
    p->flags = in->flags;
    p->nproto = in->protocolCount > 0 ? in->protocolCount : 0;
    if (!p->name || !p->version || !p->copyright || !p->by || !p->description) return false;
    if (strlen(p->name) > 31) p->name[31] = 0;
    if (p->nproto && !(p->protos = calloc(p->nproto, sizeof(PlugProto)))) return false;
    for (i = 0; i < p->nproto; i++) {
        PlugProto *pp = &p->protos[i];
        const MillProtocol *mp = &in->protocols[i];
        char *c;
        pp->plug = p;
        if (!(pp->scheme = dup(mp->scheme)) || !(pp->heading = dup(mp->heading)) || !(pp->description = dup(mp->description)))
            return false;
        for (c = pp->scheme; *c; c++) if (*c >= 'A' && *c <= 'Z') *c |= 32;
        pp->block = mp->blockSize > 0 ? mp->blockSize : 0;
        pp->nset = mp->settingCount > 0 ? mp->settingCount : 0;
        if (pp->nset && !(pp->sets = calloc(pp->nset, sizeof(MillSetting)))) return false;
        for (k = 0; k < pp->nset; k++) {
            const MillSetting *ms = &mp->settings[k];
            MillSetting *s = &pp->sets[k];
            *s = *ms;
            if (!(s->key = dup(ms->key)) || !(s->label = dup(ms->label)) || !(s->dflt = dup(ms->dflt))) return false;
            s->note = ms->note ? dup(ms->note) : NULL;
            s->choices = ms->choices ? dup(ms->choices) : NULL;
        }
    }
    p->nformat = in->formatCount > 0 ? in->formatCount : 0;
    if (p->nformat && !(p->formats = calloc(p->nformat, sizeof(PlugFormat)))) return false;
    for (i = 0; i < p->nformat; i++) {
        PlugFormat *pf = &p->formats[i];
        const MillFormat *mf = &in->formats[i];
        pf->plug = p;
        pf->gives = mf->gives;
        if (!(pf->key = dup(mf->key)) || !(pf->heading = dup(mf->heading)) || !(pf->description = dup(mf->description)) ||
            !(pf->types = dup(mf->types)) || !(pf->extensions = dup(mf->extensions)) || !(pf->fileTypes = dup(mf->fileTypes)))
            return false;
        pf->nset = mf->settingCount > 0 ? mf->settingCount : 0;
        if (pf->nset && !(pf->sets = calloc(pf->nset, sizeof(MillSetting)))) return false;
        for (k = 0; k < pf->nset; k++) {
            const MillSetting *ms = &mf->settings[k];
            MillSetting *s = &pf->sets[k];
            *s = *ms;
            if (!(s->key = dup(ms->key)) || !(s->label = dup(ms->label)) || !(s->dflt = dup(ms->dflt))) return false;
            s->note = ms->note ? dup(ms->note) : NULL;
            s->choices = ms->choices ? dup(ms->choices) : NULL;
        }
    }
    return true;
}

static Plug *add_plug(void)
{
    Plug *more = realloc(plugs, (nplugs + 1) * sizeof(Plug));
    if (!more) return NULL;
    plugs = more;
    memset(&plugs[nplugs], 0, sizeof(Plug));
    return &plugs[nplugs++];
}

/* Open it once for its MillInfo, then close it again */
static void read_plug(Plug *p)
{
    MillOpenParams op;
    short i, k;
    if (!plugin_load(p, &op)) {
        p->status = op.interface > kMillInterface ? PLUG_NEWER : op.interface < kMillInterface ? PLUG_OLDER : PLUG_FAILED;
        return;
    }
    if (op.interface != kMillInterface) {
        /* made for another version of the interface: no compatibility (MillGlue.c says which) */
        p->status = op.interface > kMillInterface ? PLUG_NEWER : PLUG_OLDER;
        plugin_close(p);
        return;
    }
    if (!keep_info(p, &op.info)) p->status = PLUG_FAILED;
    plugin_close(p);
    if (p->status != PLUG_READY) return;
    /* a name or a scheme another already has: the first one keeps it */
    for (i = 0; i < nplugs && &plugs[i] != p; i++) {
        if (plugs[i].status != PLUG_READY) continue;
        if (!strcmp(plugs[i].name, p->name)) p->status = PLUG_CONFLICT;
        for (k = 0; k < p->nproto; k++) {
            short j;
            for (j = 0; j < plugs[i].nproto; j++) if (!strcmp(plugs[i].protos[j].scheme, p->protos[k].scheme)) p->status = PLUG_CONFLICT;
        }
    }
}

/* The folder Mill is in, from its open file */
static OSErr app_folder(short *vref, long *dir)
{
    FCBPBRec fcb;
    Str63 name;
    OSErr err;
    memset(&fcb, 0, sizeof fcb);
    fcb.ioNamePtr = name;
    fcb.ioRefNum = CurResFile();
    if ((err = PBGetFCBInfoSync(&fcb)) != noErr) return err;
    *vref = fcb.ioFCBVRefNum;
    *dir = fcb.ioFCBParID;
    return noErr;
}

/* ------------------------------------------------------------ Web Fonts */

/* Optional: font suitcases ('FFIL') in the Plug-In folder, read-only and kept open for the
   session. Mill runs the same without them. The font settings list each family in them that
   the Font Manager finds, with the System's. One may also hold a Plug-In that draws its
   families' outlines (Web Fonts does): read here, like a Plug-In's MillInfo. */
PackFam pack_fams[PACK_FAMS];
short npack_fams;
PackFile pack_files[PACK_FILES];
short npack_files;
#ifdef MILL_MEMREPORT
Handle fonts_map;
#endif
static const short pack_sizes[7] = { 9, 10, 12, 14, 18, 24, 36 };

/* Whether a FONT resource is a sane strike (Inside Macintosh: Text, "Font Resources"): a
   damaged one can hang the Font Manager, so what's in it is checked before it's trusted.
   Every table has to lie inside the resource, and the glyph locations must rise. */
static Boolean font_sane(Handle h)
{
    const unsigned char *p;
    long size = GetHandleSize(h), n, i, loc_at, ow_at, bits;
    short first, last, rect_h, asc, desc, row_words, ow_loc;
    unsigned short type, prev, v;
    if (size < 26 + 4 * 2) return false;
    p = (const unsigned char *)*h;
#define W(o) ((short)((p[o] << 8) | p[(o) + 1]))
    type = (unsigned short)W(0);
    first = W(2);
    last = W(4);
    rect_h = W(14);
    ow_loc = W(16);
    asc = W(18);
    desc = W(20);
    row_words = W(24);
    if (type != 0x9000 && type != 0xB000) return false;
    if (first < 0 || last > 255 || first >= last) return false;
    if (asc < 0 || desc < 0 || rect_h < 1 || rect_h > 255 || asc + desc != rect_h) return false;
    if (row_words < 1 || row_words > 1024) return false;
    n = (long)last - first + 3;                     /* the characters, the missing glyph, and the end */
    loc_at = 26 + (long)row_words * 2 * rect_h;     /* the strike, then the locations... */
    ow_at = 16 + (long)ow_loc * 2;                  /* ...then the offsets and widths */
    if (ow_loc < 0 || ow_at != loc_at + n * 2 || ow_at + n * 2 > size) return false;
    bits = (long)row_words * 16;
    for (prev = 0, i = 0; i < n; i++) {
        v = (unsigned short)W(loc_at + i * 2);
        if (v < prev || v > bits) return false;
        prev = v;
    }
#undef W
    return true;
}

/* A family's FOND with nothing the Font Manager would have to chase outside it, and every
   FONT its association table names there and sound (the current resource file is the
   suitcase). Returns the sizes it has plain strikes for (a bit each, as PackFont says), or 0. */
static short family_sizes(Handle fond, short family)
{
    const unsigned char *p = (const unsigned char *)*fond;
    long size = GetHandleSize(fond), count, i;
    short mask = 0, k;
    if (size < 54 + 6) return 0;
#define W(o) ((short)((p[o] << 8) | p[(o) + 1]))
#define L(o) (((long)p[o] << 24) | ((long)p[(o) + 1] << 16) | ((long)p[(o) + 2] << 8) | p[(o) + 3])
    if (W(2) != family) return 0;
    if ((L(16) != 0 && (L(16) < 0 || L(16) >= size)) || (L(20) != 0 && (L(20) < 0 || L(20) >= size)) ||
        (L(24) != 0 && (L(24) < 0 || L(24) >= size)))
        return 0;
    count = (long)W(52) + 1;
    if (count < 1 || count > 64 || 54 + count * 6 > size) return 0;
    for (i = 0; i < count; i++) {
        short strike_size = W(54 + i * 6), style = W(56 + i * 6), id = W(58 + i * 6);
        Handle f;
        Boolean ok;
        if (style < 0 || style > 3 || id < 0) return 0;
        if (!(f = Get1Resource('FONT', id))) return 0;
        ok = font_sane(f);
        ReleaseResource(f);
        if (!ok) return 0;
        p = (const unsigned char *)*fond;           /* (loading may have moved it) */
        if (style == 0)
            for (k = 0; k < 7; k++) if (pack_sizes[k] == strike_size) mask |= 1 << k;
    }
#undef W
#undef L
    return mask;
}

/* The font file's Plug-In ('MPlg'), if it has one and none is known yet: opened once for
   the families it draws, then closed, its code unloaded; the file stays open */
static void read_font_plug(short ref, const char *file)
{
    MillOpenParams op;
    short was = CurResFile(), i, n;
    if (font_plug.res) return;
    UseResFile(ref);
    n = Count1Resources('MPlg');
    UseResFile(was);
    if (!n) return;
    font_plug.res = ref;
    font_plug.shared = true;
    font_plug.code_id = font_code;
    strcpy(font_plug.file, file);
    font_plug.status = PLUG_FAILED;
    if (!plugin_load(&font_plug, &op)) {
        /* a font file without smooth letters: its 1-bit ones */
        if (font_plug.code_id == 128) return;
        font_plug.code_id = 128;
        if (!plugin_load(&font_plug, &op)) return;
    }
    if (op.interface == kMillInterface)
        for (i = 0; i < op.info.fontCount && nplug_fonts < PLUG_FONTS; i++) {
            const MillFont *mf = &op.info.fonts[i];
            PlugFont *pf = &plug_fonts[nplug_fonts];
            if (!mf->name || strlen(mf->name) >= sizeof pf->name || mf->minSize < 1 || mf->maxSize < mf->minSize) continue;
            strcpy(pf->name, mf->name);
            pf->min = mf->minSize;
            pf->max = mf->maxSize;
            nplug_fonts++;
        }
    plugin_close(&font_plug);
    if (nplug_fonts) font_plug.status = PLUG_READY;
}

static void open_fonts(const FSSpec *spec, ConstStr255Param name)
{
    short was = CurResFile(), ref, i, k, n, first = npack_fams;
    if (npack_files >= PACK_FILES) return;
    ref = file_open_res(spec, fsRdPerm);
    if (ref == -1) { UseResFile(was); return; }
    /* it's on top of the chain and current. Each family's FOND and FONTs are checked before
       the Font Manager sees them, then the Font Manager is asked for each size, while the
       suitcase is current. */
    if (ResError() == noErr) {
        n = Count1Resources('FOND');
        for (i = 1; i <= n && npack_fams < PACK_FAMS; i++) {
            Handle d = Get1IndResource('FOND', i);
            short id, mask, j;
            ResType t;
            Str255 nm;
            if (!d) continue;
            GetResInfo(d, &id, &t, nm);
            for (j = 0; j < npack_fams; j++) if (pack_fams[j].id == id) break;   /* an ID already taken */
            if (j < npack_fams || nm[0] == 0 || nm[0] >= sizeof pack_fams[0].name) { ReleaseResource(d); continue; }
            HLock(d);
            mask = family_sizes(d, id);
            HUnlock(d);
            for (k = 0; k < 7; k++)
                if ((mask & (1 << k)) && !RealFont(id, pack_sizes[k])) mask &= ~(1 << k);
            if (mask) {
                PackFam *f = &pack_fams[npack_fams++];
                f->id = id;
                f->ref = ref;
                f->sizes = mask;
                f->fixed = -1;
                memcpy(f->name, nm + 1, nm[0]);
                f->name[nm[0]] = 0;
            }
            ReleaseResource(d);
        }
    }
    UseResFile(was);
    if (npack_fams == first) { CloseResFile(ref); UseResFile(was); return; }
    pack_files[npack_files].ref = ref;
    if (name[0] < sizeof pack_files[0].file) { memcpy(pack_files[npack_files].file, name + 1, name[0]); pack_files[npack_files].file[name[0]] = 0; }
    npack_files++;
    read_font_plug(ref, pack_files[npack_files - 1].file);
#ifdef MILL_MEMREPORT
    if (!fonts_map) fonts_map = (Handle)LMGetTopMapHndl();
#endif
}

/* "Loading: name" on the splash, while it's up */
static void say_loading(ConstStr255Param name)
{
    char s[64];
    short n = name[0] < 63 ? name[0] : 63;
    if (!splash_say) return;
    memcpy(s, name + 1, n);
    s[n] = 0;
    splash_say(s);
}

static void read_folder(Boolean skip)
{
    short vref, i;
    long dir;
    CInfoPBRec pb;
    Str63 name;
    if (app_folder(&vref, &dir) != noErr) return;
    memset(&pb, 0, sizeof pb);
    pb.dirInfo.ioNamePtr = (StringPtr)"\pMill Plug-Ins";
    pb.dirInfo.ioVRefNum = vref;
    pb.dirInfo.ioDrDirID = dir;
    if (PBGetCatInfoSync(&pb) != noErr || !(pb.dirInfo.ioFlAttrib & 0x10)) return;
    dir = pb.dirInfo.ioDrDirID;
    for (i = 1; ; i++) {
        Plug *p;
        memset(&pb, 0, sizeof pb);
        pb.hFileInfo.ioNamePtr = name;
        pb.hFileInfo.ioVRefNum = vref;
        pb.hFileInfo.ioDirID = dir;
        pb.hFileInfo.ioFDirIndex = i;
        if (PBGetCatInfoSync(&pb) != noErr) break;
        if (pb.hFileInfo.ioFlAttrib & 0x10) continue;
        if (pb.hFileInfo.ioFlFndrInfo.fdType == 'FFIL') {
            /* not a Plug-In, and not listed: Web Fonts */
            FSSpec fs;
            if (!skip && file_spec(vref, dir, name, &fs) == noErr) {
                say_loading(name);
                open_fonts(&fs, name);
            }
            continue;
        }
        if (!(p = add_plug())) break;
        memcpy(p->file, name + 1, name[0]);
        p->file[name[0]] = 0;
        if (file_spec(vref, dir, name, &p->spec) != noErr) { p->status = PLUG_FAILED; continue; }
        if (skip) { p->status = PLUG_SKIPPED; continue; }
        say_loading(name);
        read_plug(p);
        if (p->status != PLUG_READY && !p->name) p->name = dup(p->file);
    }
}

void plugins_init(void)
{
    short i, k;
    unsigned char keys[16];
    plugin_host_init();
    for (i = 1; i <= BUILTINS; i++) {
        Plug *p = add_plug();
        if (!p) break;
        p->builtin = i;
        read_plug(p);
    }
    GetKeys(keys);
    read_folder((keys[7] & 1) != 0);    /* Shift (key code 56) */
    /* the array has moved as it grew: each protocol points at its Plug-In again */
    for (i = 0; i < nplugs; i++) {
        for (k = 0; k < plugs[i].nproto; k++) plugs[i].protos[k].plug = &plugs[i];
        for (k = 0; k < plugs[i].nformat; k++) plugs[i].formats[k].plug = &plugs[i];
    }
    /* a format whose key a later one has is replaced by it (MillPlugIn.h, Formats) */
    formats_overlap();
    /* the schemes for url.c: all but file:, which it knows already */
    strcpy(scheme_list, "plugin");
    for (i = 0; i < nplugs; i++) {
        if (plugs[i].status != PLUG_READY) continue;
        for (k = 0; k < plugs[i].nproto; k++) {
            const char *s = plugs[i].protos[k].scheme;
            if (!strcmp(s, "file") || !strcmp(s, "mill") || !strcmp(s, "http") || !strcmp(s, "https")) continue;
            if (strlen(scheme_list) + strlen(s) + 2 > sizeof scheme_list) continue;
            if (scheme_list[0]) strcat(scheme_list, " ");
            strcat(scheme_list, s);
        }
    }
    url_schemes(scheme_list);
}

/* ------------------------------------------------------------ where the settings are */

/* Mill keeps its files in its own folder, which may be on its Program Disk: the settings in
   "Preferences", and its cookies in "Cookies". Mill 3.1 and earlier kept the settings in
   "Mill Settings" in the Preferences folder, or the System Folder on System 6. */
#define IS_FOLDER 0x10
#define VOL_LOCKED 0x8080              /* ioVAtrb: locked by its switch, or by software */

/* 1 if it's a file, 0 if nothing has its name, or -1 if a folder has it or it can't be told.
   A file's last change is put in *changed, if that isn't NULL. */
static short file_there(const FSSpec *spec, unsigned long *changed)
{
    CInfoPBRec pb;
    Str63 name;
    OSErr err;
    memcpy(name, spec->name, spec->name[0] + 1);
    memset(&pb, 0, sizeof pb);
    pb.hFileInfo.ioNamePtr = name;
    pb.hFileInfo.ioVRefNum = spec->vRefNum;
    pb.hFileInfo.ioDirID = spec->parID;
    err = PBGetCatInfoSync(&pb);
    if (err == fnfErr) return 0;
    if (changed) *changed = pb.hFileInfo.ioFlMdDat;
    return err == noErr && !(pb.hFileInfo.ioFlAttrib & IS_FOLDER) ? 1 : -1;
}

static Boolean vol_locked(short vref)
{
    HParamBlockRec pb;
    memset(&pb, 0, sizeof pb);
    pb.volumeParam.ioVRefNum = vref;
    return PBHGetVInfoSync(&pb) != noErr || (pb.volumeParam.ioVAtrb & VOL_LOCKED);
}

/* Whether a file that's there can be written (not on a locked disk or a server's read-only folder) */
static Boolean file_writable(const FSSpec *spec)
{
    short ref;
    if (vol_locked(spec->vRefNum) || file_open(spec, fsRdWrPerm, &ref) != noErr) return false;
    FSClose(ref);
    return true;
}

static OSErr cat_move(const FSSpec *spec, long to_dir)
{
    CMovePBRec pb;
    Str63 name;
    memcpy(name, spec->name, spec->name[0] + 1);
    memset(&pb, 0, sizeof pb);
    pb.ioNamePtr = name;
    pb.ioVRefNum = spec->vRefNum;
    pb.ioDirID = spec->parID;
    pb.ioNewDirID = to_dir;
    return PBCatMoveSync(&pb);
}

/* Moves the file from to to. On one disk the File Manager moves it and renames it. From another
   disk it's copied, and the old one is deleted. noErr once it's in its new place. */
static OSErr move_file(const FSSpec *from, const FSSpec *to)
{
    FSSpec moved = *from;
    short in, out;
    long len;
    char buf[512];
    OSErr err;
    if (from->vRefNum == to->vRefNum) {
        moved.parID = to->parID;
        if (from->parID == to->parID || cat_move(from, to->parID) == noErr) {
            if (file_rename(&moved, to->name) == noErr) return noErr;
            if (from->parID != to->parID) cat_move(&moved, from->parID);
        }
    }
    if ((err = file_open(from, fsRdPerm, &in)) != noErr) return err;
    if ((err = file_create(to, 'ttxt', 'TEXT')) == noErr) {
        if ((err = file_open(to, fsWrPerm, &out)) == noErr) {
            /* a piece at a time, to the end of the file */
            do {
                len = sizeof buf;
                if ((err = FSRead(in, &len, buf)) == eofErr) err = noErr;
                else if (err != noErr) break;
                if (len > 0) err = FSWrite(out, &len, buf);
            } while (err == noErr && len == (long)sizeof buf);
            FSClose(out);
            if (err == noErr) err = FlushVol(NULL, to->vRefNum);
        }
        if (err != noErr) file_delete(to);
    }
    FSClose(in);
    if (err == noErr) file_delete(from);
    return err;
}

/* Finds the settings file, and moves an old one to Mill's folder. If Mill's folder can't
   take it, the settings stay where they were. When both are there, the one changed last
   wins. The old one is newer when Mill couldn't save beside itself, and couldn't delete what
   it had begun to save there, so it saved in the old file. A tie goes to the old one. */
static void settings_place(void)
{
    FSSpec beside, old;
    short vref, there = -1, was = 0;
    unsigned long old_at = 0, beside_at = 0;
    long dir;
    OSErr err;
    old.name[0] = 0;
    if (sys_folder(kPreferencesFolderType, &vref, &dir) == noErr &&
        ((err = file_spec(vref, dir, "\pMill Settings", &old)) == noErr || err == fnfErr))
        was = file_there(&old, &old_at);
    else old.name[0] = 0;
    if (app_folder(&vref, &dir) == noErr && ((err = file_spec(vref, dir, "\pPreferences", &beside)) == noErr || err == fnfErr)) {
        there = file_there(&beside, &beside_at);
        if (((err = file_spec(vref, dir, "\pCookies", &cookies_at)) != noErr && err != fnfErr) || file_there(&cookies_at, NULL) < 0)
            cookies_at.name[0] = 0;
    }
    if (there < 0 || (there == 0 && vol_locked(beside.vRefNum))) {
        settings_at = old;                  /* Mill on a locked disk, or in a System 7 System Folder, where Preferences is a folder */
        return;
    }
    settings_at = beside;
    settings_old = old;
    if (was != 1) return;
    if (there == 1 && beside_at <= old_at && file_delete(&beside) == noErr) there = 0;
    if (there == 1) {
        if (beside_at > old_at && file_writable(&beside)) { file_delete(&old); return; }
    } else if (move_file(&old, &beside) == noErr) {
        return;
    }
    settings_at = old;
    settings_old.name[0] = 0;
}

void cookies_load(Jar *j)
{
    short ref;
    long len;
    char *text;
    Boolean cut;
    if (!cookies_at.name[0]) return;
    if (file_open(&cookies_at, fsRdPerm, &ref) == noErr) {
        GetEOF(ref, &len);
        cut = len > COOKIE_FILE_MAX;
        if (cut) len = COOKIE_FILE_MAX;
        if ((text = malloc(len + 1)) && FSRead(ref, &len, text) == noErr)
            jar_load(j, text, cut ? jar_whole_lines(text, len) : len, sys_gmt_now());
        free(text);
        FSClose(ref);
    }
    if (vol_locked(cookies_at.vRefNum)) cookies_at.name[0] = 0;    /* it can be read, but not saved */
}

/* ------------------------------------------------------------ settings */

/* One name=value on each line; lines starting with # are notes */
static Boolean settings_found;     /* there was a settings file */

void settings_load(void)
{
    FSSpec spec;
    short ref;
    long len;
    char *text = NULL;
    settings_place();
    if (settings_spec(&spec) != noErr || file_open(&spec, fsRdPerm, &ref) != noErr) return;
    settings_found = true;
    GetEOF(ref, &len);
    if (len <= SETTINGS_FILE_MAX && (text = malloc(len + 1)) && FSRead(ref, &len, text) == noErr) {
        settings_parse(text, len, put_setting);
    } else {
        /* The file is too long, or memory is too short to read all of it. Mill starts with
           its defaults, and it doesn't save over the file. */
        settings_found = false;
        settings_at.name[0] = settings_old.name[0] = 0;
    }
    free(text);
    FSClose(ref);
    /* Mill 1.x's "Enable https over proxy" (proxy_https) becomes HTTPS's Enable, which
       now means the same: set it only if HTTPS's own isn't saved yet */
    if (!setting("https.enable", NULL) && setting("proxy_https", NULL))
        setting_put("https.enable", strcmp(setting("proxy_https", "no"), "yes") ? "no" : "yes");
}

static const char *get_setting(const char *name, const char *dflt) { return setting(name, dflt); }

/* Settings an older Mill saved, brought up to this one's once, then saved with its version
   (core/migrate.c). After the Plug-Ins are read: Web Fonts decides the fonts. A new Mill's
   settings have this version from the start, and are saved when something is changed. */
void settings_migrate(void)
{
    static const SettingsIO io = { get_setting, setting_put };
    const char *v = setting("version", NULL);
    if (!settings_found) { setting_put("version", MILL_VERSION); return; }
    if (v && !strcmp(v, MILL_VERSION)) return;
    settings_upgrade(&io, v, MILL_DEFAULT_AGENT, font_default(0), font_default(1));
    setting_put("version", MILL_VERSION);
    settings_write();
}

/* ------------------------------------------------------------ the system */

#define GESTALT_TRAP 0xA1AD
#define FIND_FOLDER_PRESENT 1
#define OUTLINE_FONTS 1        /* gestaltOutlineFonts */
#define AE_PRESENT 1           /* gestaltAppleEventsPresent */

static Boolean trap_available(unsigned short trap, TrapType type)
{
    return NGetTrapAddress(trap, type) != NGetTrapAddress(_Unimplemented, kToolboxTrapType);
}

/* ReadLocation is glue over _ReadXPRam, which Retro68's interfaces lack: A0 points to the
   record, and D0 has the count of bytes (12) in its high word and the place in parameter RAM
   (0xE4) in its low word. Apple's OSUtils.h has the same five words. */
#define READ_XPRAM 0xA051
#define LOCATION_XPRAM 0x000C00E4UL
#pragma parameter read_xpram(__A0, __D0)
pascal void read_xpram(void *to, unsigned long where) M68K_INLINE(READ_XPRAM);

void sys_init(void)
{
    long r, location[3] = { 0, 0, 0 };   /* latitude, longitude, and gmtFlags */
    sys_wne = trap_available(_WaitNextEvent, kToolboxTrapType);
    if (trap_available(READ_XPRAM, kOSTrapType)) read_xpram(location, LOCATION_XPRAM);
    sys_gmt_flags = location[2];
    if (!trap_available(GESTALT_TRAP, kOSTrapType)) return;  /* before 6.0.4: none of the rest */
    sys_seven = Gestalt(gestaltSystemVersion, &r) == noErr && r >= 0x0700;
    sys_fsspec = Gestalt(gestaltFSAttr, &r) == noErr && (r & gestaltHasFSSpecCalls);
    sys_new_sf = Gestalt(gestaltStandardFileAttr, &r) == noErr && (r & gestaltStandardFile58);
    sys_find_folder = Gestalt(gestaltFindFolderAttr, &r) == noErr && (r & FIND_FOLDER_PRESENT);
    /* TrueType: gestaltFontMgrAttr's outline bit, and _FontDispatch there for its calls
       (Inside Macintosh: Text, "Font Manager", Gestalt and SetOutlinePreferred) */
    sys_outlines = trap_available(_FontDispatch, kToolboxTrapType) &&
        Gestalt(gestaltFontMgrAttr, &r) == noErr && (r & OUTLINE_FONTS);
    if (Gestalt(gestaltAppleEventsAttr, &r) == noErr && (r & AE_PRESENT)) ae_install();
}

/* ------------------------------------------------------------ color */

short font_code = 128;

/* The one place Mill decides whether it draws in color: on a Mac with Color QuickDraw whose
   main screen is deeper than 1 bit, unless the Color setting is Off. Otherwise the Color
   segment is never loaded, and everything is drawn as on a Plus. */
void color_choose(void)
{
    SysEnvRec env;
    short depth;
    if (SysEnvirons(1, &env) != noErr || !env.hasColorQD || !strcmp(setting("color", "Automatic"), "Off")) return;
    depth = (**(**GetMainDevice()).gdPMap).pixelSize;
    if (depth > 1) color_init(depth);
}

/* ------------------------------------------------------------ connecting at launch */

#define CHECK_LOOKUP_TICKS (10 * 60L)   /* the splash waits on the name 10 seconds at most */

static long check_since;

static Boolean check_waited(void) { return TickCount() - check_since > CHECK_LOOKUP_TICKS; }

void net_check(void)
{
    const char *host = setting("check_host", "");
    Boolean (*idle)(void) = net_idle;
    void (*said)(const char *) = net_status;
    ip_addr addr;
    if (!host[0]) host = MILL_DEFAULT_CHECK;
    if (splash_say) splash_say("Connecting");
    /* the browser isn't up: no sails or status line while the name is looked up */
    check_since = TickCount();
    net_idle = check_waited;
    net_status = NULL;
    (void)net_resolve(host, &addr);
    net_idle = idle;
    net_status = said;
    /* found or not, nothing is said: a modem or a DHCP lease can take longer than this,
       and the first page waits for its own name and says what failed */
}
