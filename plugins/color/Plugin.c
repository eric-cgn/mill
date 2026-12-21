/* Color Images: a Plug-In for Mill that holds a color image stage (stage.c), so images and
   icons are drawn in color on a color or gray screen. Mill uses it only when it draws in
   color, which it decides at launch. Its About page is its 'TEXT' 128. */
#include <string.h>
#include <Memory.h>
#include <Quickdraw.h>

#include "color.h"

static OSErr color_stage(MillPlugIn *self, MillStageParams *s) { return stage_call(self, s); }

static void color_close(MillPlugIn *self)
{
    Color *me = (Color *)self;
    if (me->clut8) DisposeCTable(me->clut8);
    if (me->clut4) DisposeCTable(me->clut4);
    self->host->FreeMem(self);
}

MillPlugIn *PlugInNew(const MillHost *host, short resFile, MillInfo *info)
{
    /* Mill opens every Plug-In once at launch for its MillInfo: nothing else is done here */
    Color *me = host->NewMem(sizeof *me);
    (void)resFile;
    if (!me) return 0;
    memset(me, 0, sizeof *me);
    me->methods.close = color_close;
    me->methods.stage = color_stage;
    me->base.methods = &me->methods;
    info->name = "color";
    info->version = "1.0";
    info->copyright = "Copyright 2026 OneInAMillion Software";
    info->by = "OneInAMillion Software";
    info->description = "Images and icons in color.";
    info->flags = millHasStage;
    info->protocolCount = 0;
    info->protocols = 0;
    info->formatCount = 0;
    info->formats = 0;
    return &me->base;
}
