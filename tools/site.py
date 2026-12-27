#!/usr/bin/env python3
'''Mill's download site (mill.1in1e6.com), plain HTML 3.2 for classic Macs, built from
the release files in <site>/download (Install-Mill-VERSION.hqx and .bin, and Mill-VERSION.image and .image.bin,
the Mill Program Disk; older releases have Mill-VERSION.hqx, .bin, and .dsk) and src/changes.html.
The newest release's list ends with the Mill System Disk, which is not offered: its line links to
how to make one (SYSTEM_DISK). The disks carry their part numbers (tools/disk.py's for the
Program Disk; SYSTEM_PARTS for the System Disk's two editions).
Only the newest few releases are listed (SHOWN).
python3 tools/site.py site <site dir>     writes <site dir>/index.html, changes.html, latest.txt, icon.gif,
                                          robots.txt, and sitemap.xml
python3 tools/site.py prerelease <site dir>
                                          writes <site dir>/prerelease/index.html, the pre-release page,
                                          from the pre-release's files in <site dir>/prerelease/download
                                          (not linked from the main page)
python3 tools/site.py notes VERSION       prints a version's change log entries as text'''

import html, os, re, shutil, sys

here = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, here)
from disk import part_number
# (file name pattern, what it is), in the order they're listed
KINDS = [('Install-Mill-%s.hqx', 'Install Mill, BinHex'), ('Install-Mill-%s.bin', 'Install Mill, MacBinary'),
         ('Mill-%s.image', 'Mill Program Disk, disk image'), ('Mill-%s.image.bin', 'Mill Program Disk, MacBinary'), ('Mill-%s.hqx', 'BinHex'), ('Mill-%s.bin', 'MacBinary'), ('Mill-%s.dsk', 'disk image')]
SHOWN = 3   # releases on the page: the newest, and the two before it
SITE = 'http://mill.1in1e6.com/'
# The address search engines should list. The site answers at http and https alike, and classic
# Macs need http, so the page names this one copy as the real one instead of redirecting.
CANONICAL = 'https://mill.1in1e6.com/'
# How to make the Mill System Disk from your own Apple disks: it holds Apple's System, so it is
# never offered for download
SYSTEM_DISK = 'https://github.com/eric-cgn/mill/blob/main/docs/system-disk.md'
SYSTEM_PARTS = ('#1E6-DM01-N', '#1E6-DM01-P')     # its Network and Personal Editions


def changes(version):
    '''A version's change log entries (src/changes.html), as plain text'''
    log = open(os.path.join(here, '..', 'src', 'changes.html'), encoding='latin-1').read()
    m = re.search(r'<H3>%s</H3>\s*<UL>(.*?)</UL>' % re.escape(version), log, re.S)
    if not m:
        return []
    items = re.findall(r'<LI>(.*?)(?=<LI>|$)', m.group(1), re.S)
    return [html.unescape(re.sub(r'<[^>]+>', '', i)).strip() for i in items]


def vkey(v):
    return [int(p) for p in v.split('.')]


def releases(download):
    """[(version, [(file name, size)])], newest first"""
    found = {}
    for f in os.listdir(download):
        m = re.match(r'(?:Install-)?Mill-([0-9.]+)\.(hqx|bin|dsk|image|image\.bin)$', f)
        if m:
            found.setdefault(m.group(1), {})[f] = os.path.getsize(os.path.join(download, f))
    out = []
    for v, files in found.items():
        out.append((v, [(pat % v, files[pat % v]) for pat, _ in KINDS if pat % v in files]))
    return sorted(out, key=lambda kv: vkey(kv[0]), reverse=True)


def links(v, files):
    what = dict((pat % v, w) for pat, w in KINDS)
    if vkey(v) >= [2, 1]:       # the disks before 2.1 have no part number
        what['Mill-%s.image' % v] = 'Mill Program Disk %s, disk image' % part_number(v)
        what['Mill-%s.image.bin' % v] = 'Mill Program Disk %s, MacBinary' % part_number(v)
    return ['<A HREF="download/%s">%s</A> (%s, %dK)' % (f, f, what[f], (size + 1023) // 1024) for f, size in files]


def site(out):
    rel = releases(os.path.join(out, 'download'))[:SHOWN]
    p = ['<!DOCTYPE HTML PUBLIC "-//W3C//DTD HTML 3.2 Final//EN">',
         '<HTML><HEAD><TITLE>Mill, a web browser for the Macintosh Plus and later</TITLE>'
         '<LINK REL="canonical" HREF="%s"></HEAD><BODY>' % CANONICAL,
         '<H1><IMG SRC="icon.gif" WIDTH=32 HEIGHT=32 ALT=""> Mill</H1>',
         '<P>A web browser for monochrome and color Macintosh. Freeware from OneInAMillion Software.',
         '<P>Mill is a capable web browser for compact Macs and 100-series PowerBooks, and now for color '
         'Macs, too! It is the most feature-complete, no-nonsense browser available for the Plus and later.',
         '<P><B>System Requirements:</B>',
         '<UL><LI>Mac Plus or later, 1 MB RAM<LI>System 6.0.3, MacTCP 1.1, or later<LI>700K free RAM'
         '<LI>Recommended: System 6.0.8, 2 MB RAM'
         '<LI>About 800K of disk for everything</UL>']
    if rel:
        v, files = rel[0]
        p.append('<H2>Download Mill %s</H2>' % v)
        system = ('Mill System Disk, Network and Personal Editions (%s and %s) &mdash; Non-Distributable, '
                  'Box Set Only (<A HREF="%%s">Instructions</A>)' % SYSTEM_PARTS) % SYSTEM_DISK
        p.append('<UL>' + ''.join('<LI>' + l for l in links(v, files) + [system]) + '</UL>')
        new = changes(v)
        if new:
            p.append('<P><B>New in %s:</B>' % v)
            p.append('<UL>' + ''.join('<LI>' + html.escape(c, quote=False) for c in new) + '</UL>')
        if len(rel) > 1:
            p.append('<H2>Earlier versions</H2>')
            p.append('<UL>' + ''.join('<LI>%s: %s' % (v, ', '.join(links(v, f))) for v, f in rel[1:]) + '</UL>')
    p.append('<P><A HREF="changes.html">Change log</A>')
    p.append('</BODY></HTML>')
    open(os.path.join(out, 'index.html'), 'w', encoding='latin-1', errors='xmlcharrefreplace').write('\n'.join(p) + '\n')
    if rel:
        latest(out, rel[0][0])
    shutil.copy(os.path.join(here, '..', 'art', 'icon.gif'), out)
    # the change log, which Mill's About page links to: src/changes.html as it is
    shutil.copy(os.path.join(here, '..', 'src', 'changes.html'), os.path.join(out, 'changes.html'))
    search(out)


def search(out):
    '''robots.txt and sitemap.xml, which tell search engines what to list. The pre-release page
    is left out of the sitemap.'''
    open(os.path.join(out, 'robots.txt'), 'w', newline='\n').write(
        'User-agent: *\nAllow: /\nSitemap: %ssitemap.xml\n' % CANONICAL)
    urls = ''.join('  <url><loc>%s%s</loc></url>\n' % (CANONICAL, page) for page in ('', 'changes.html'))
    open(os.path.join(out, 'sitemap.xml'), 'w', newline='\n').write(
        '<?xml version="1.0" encoding="UTF-8"?>\n'
        '<urlset xmlns="http://www.sitemaps.org/schemas/sitemap/0.9">\n' + urls + '</urlset>\n')


def prerelease(out, released=None):
    '''The pre-release page: the betas' files, VERSIONbN, newest first. Only betas newer than
    the released version are listed. With none, the page points to the download page.'''
    download = os.path.join(out, 'prerelease', 'download')
    files = sorted(os.listdir(download)) if os.path.isdir(download) else []
    what = {}
    for f in files:
        m = re.match(r'(?:Install-)?Mill-([0-9.]+b[0-9]+)\.(hqx|bin|image|image\.bin)$', f)
        if m:
            what.setdefault(m.group(1), []).append(f)
    p = ['<!DOCTYPE HTML PUBLIC "-//W3C//DTD HTML 3.2 Final//EN">',
         '<HTML><HEAD><TITLE>Mill pre-release builds</TITLE></HEAD><BODY>',
         '<H1>Mill pre-release builds</H1>',
         '<P>These have not been tested. Install with caution.']
    def beta(v):
        base, n = v.split('b')
        return vkey(base) + [int(n)]
    if released:
        what = dict((v, f) for v, f in what.items() if vkey(v.split('b')[0]) > vkey(released))
    if not what:
        p = p[:3] + ['<P>There is no pre-release newer than Mill %s. Get the latest release from the '
                     '<A HREF="%s">Mill download page</A>.' % (released, SITE)]
    for v in sorted(what, key=beta, reverse=True):
        kinds = dict((pat % v, w) for pat, w in KINDS)
        p.append('<H2>Mill %s</H2>' % v)
        p.append('<UL>' + ''.join('<LI><A HREF="download/%s">%s</A> (%s, %dK)' % (
            f, f, kinds.get(f, f), (os.path.getsize(os.path.join(download, f)) + 1023) // 1024)
            for pat, _ in KINDS for f in [pat % v] if f in what[v]) + '</UL>')
    p.append('</BODY></HTML>')
    open(os.path.join(out, 'prerelease', 'index.html'), 'w', encoding='latin-1', errors='xmlcharrefreplace').write('\n'.join(p) + '\n')


def latest(out, v):
    '''latest.txt, which Mill's Check for updates reads (src/core/update.h): the newest
    version, the address of its MacBinary file, and what's new in it, a line each. In
    Windows-1252, which Mill reads as Latin-1 with its curly quotes'''
    lines = [v, SITE + 'download/%s-%s.bin' % ('Install-Mill' if int(v.split('.')[0]) >= 2 else 'Mill', v)]
    lines += [' '.join(c.split()) for c in changes(v)]
    open(os.path.join(out, 'latest.txt'), 'w', encoding='cp1252', errors='replace', newline='\n').write('\n'.join(lines) + '\n')


if __name__ == '__main__':
    if sys.argv[1:2] == ['notes']:
        print('\n'.join('- ' + c for c in changes(sys.argv[2])))
    elif sys.argv[1:2] == ['site']:
        site(sys.argv[2])
    elif sys.argv[1:2] == ['prerelease']:
        prerelease(sys.argv[2], sys.argv[3] if len(sys.argv) > 3 else None)
    else:
        sys.exit(__doc__)
