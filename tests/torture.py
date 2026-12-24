#!/usr/bin/env python3
"""torture.py KIND [BYTES]: writes a torture-test page to stdout, the same every time.

  nodes  tens of thousands of small tags and runs of text, in nested lists and tables
  big    a page bigger than 192K whose bulk is SCRIPT and comments, with a few thousand
         nodes, for a 1 MB Mac (BYTES, 230000 if not given)
  attrs  many tags with long and many attributes, one set longer than an attribute chunk,
         names that start with '<', unquoted values, entities in values, and a quoted
         value the page ends inside
  edges  SCRIPT and STYLE holding '<' and '>', comments, ISINDEX many times, a form with
         many named fields, tables nested deep, a long run of text, a long word, and a tag
         and an entity cut off at the page's end

The pages use HTML 3.2 and nothing newer. tests/fixtures holds nodes, attrs, and edges as
torture-KIND.html, made with: python3 tests/torture.py KIND > tests/fixtures/torture-KIND.html
"""
import sys

class Rand:
    """A small generator of its own, so the pages don't depend on Python's"""
    def __init__(self, seed): self.s = seed
    def next(self, n):
        self.s = (self.s * 1103515245 + 12345) & 0x7FFFFFFF
        return (self.s >> 8) % n

WORDS = ('lorem ipsum dolor sit amet consectetur adipiscing elit sed do eiusmod tempor incididunt ut '
         'labore et dolore magna aliqua enim ad minim veniam quis nostrud exercitation ullamco').split()

def words(r, n): return ' '.join(WORDS[r.next(len(WORDS))] for _ in range(n))

def nodes(out, size):
    r = Rand(1)
    out.append('<HTML><HEAD><TITLE>Many nodes</TITLE></HEAD><BODY>\n<H1>Many nodes</H1>\n')
    k = 0
    while sum(map(len, out)) < size:
        k += 1
        kind = k % 4
        if kind == 0:
            out.append('<P>')
            for i in range(40):
                t = r.next(5)
                w = WORDS[r.next(len(WORDS))]
                out.append(('<B>%s</B> ', '<I>%s</I> ', '<A HREF="#a%d">%%s</A> ' % i, '<TT>%s</TT> ', '%s ')[t] % w)
            out.append('\n')
        elif kind == 1:
            out.append('<UL>')
            for d in range(6):
                out.append('<LI>%s<OL>' % words(r, 2))
                for i in range(4): out.append('<LI><B>%s</B> %s' % (WORDS[r.next(len(WORDS))], words(r, 1)))
            out.append('</OL>' * 6 + '</UL>\n')
        elif kind == 2:
            out.append('<TABLE BORDER=1><TR>')
            for i in range(3):
                out.append('<TD><TABLE><TR>')
                for j in range(3): out.append('<TD><I>%s</I><BR>%s</TD>' % (words(r, 1), words(r, 1)))
                out.append('</TR></TABLE></TD>')
            out.append('</TR></TABLE>\n')
        else:
            out.append('<DL>')
            for i in range(10): out.append('<DT><B>%s</B><DD>%s<BR>' % (words(r, 1), words(r, 3)))
            out.append('</DL>\n')
    out.append('</BODY></HTML>\n')

def big(out, size):
    r = Rand(2)
    out.append('<HTML><HEAD><TITLE>A big page</TITLE></HEAD><BODY>\n<H1>A big page</H1>\n')
    k = 0
    while sum(map(len, out)) < size:
        k += 1
        # a script and a comment, which make no nodes and no text, as big pages often had
        out.append('<SCRIPT LANGUAGE="JavaScript">\n<!--\n')
        for i in range(12): out.append('if (a%d < b && c > d) { x = "<B>" + y + "</B>"; }\n' % i)
        out.append('// -->\n</SCRIPT>\n<!-- %s -->\n' % ('-' * 300))
        out.append('<P>')
        for i in range(12):
            t = r.next(4)
            out.append(('<B>%s</B> ', '<I>%s</I> ', '<A HREF="p%d.html">%%s</A> ' % k, '%s ')[t] % words(r, 2))
        out.append('\n')
        if k % 20 == 0:
            out.append('<TABLE BORDER=1>')
            for i in range(3): out.append('<TR><TD>%s<TD>%s' % (words(r, 2), words(r, 2)))
            out.append('</TABLE>\n')
    out.append('<P>The end.</BODY></HTML>\n')

def attrs(out):
    r = Rand(3)
    out.append('<HTML><HEAD><TITLE>Heavy attributes</TITLE></HEAD><BODY BGCOLOR="#FFFFFF" TEXT=black LINK="#0000CC">\n')
    for i in range(400):
        n = 5 + r.next(8)
        a = []
        for j in range(n):
            v = 'v%d-' % j + 'x' * r.next(60 if j else 600)
            style = r.next(4)
            if style == 0: a.append('NAME%d="%s"' % (j, v))
            elif style == 1: a.append("name%d='%s &amp; &lt;b&gt; &#65;&#x42;'" % (j, v))
            elif style == 2: a.append('n%d=%s' % (j, v[:30]))
            else: a.append('flag%d' % j)
        out.append('<A HREF="a%d.html" %s>link %d</A>\n' % (i, ' '.join(a), i))
        if i % 40 == 0: out.append('<P <x=1 <y="2" z>names that start with &lt;</P>\n')
    # longer than an attribute chunk (2K) by far
    out.append('<IMG SRC="big.gif" ALT="%s" WIDTH=10 HEIGHT=10>\n' % ('long alt text ' * 400))
    out.append('<FONT SIZE=+1 COLOR=red FACE="Times, Helvetica">unquoted values</FONT>\n')
    out.append('<P>The page ends inside a quoted value.\n<A HREF="end.html" TITLE="never closed')

def edges(out):
    r = Rand(4)
    out.append('<HTML><HEAD><TITLE>Edges &amp; ends</TITLE>\n')
    out.append('<STYLE>p > b { color: red } a < b { } </STYLE>\n')
    out.append('<SCRIPT>if (a < b && b > c) document.write("<TABLE><TR><TD>not a table</TD></TR></TABLE>");'
               ' var s = "</SCRIPT"; </SCRIPT>\n</HEAD><BODY>\n')
    out.append('<!-- a comment <B>with tags</B> and <A HREF="x"> and -- dashes -->\n<!---->\n<!DOCTYPE junk>\n<?pi junk?>\n')
    for i in range(30): out.append('<ISINDEX PROMPT="Search %d &amp; more: ">\n' % i)
    out.append('<FORM ACTION="f.html" METHOD=POST>\n')
    for i in range(300):
        t = i % 6
        if t == 0: out.append('<INPUT TYPE=text NAME="text%d" VALUE="v%d" SIZE=8>' % (i, i))
        elif t == 1: out.append('<INPUT TYPE=radio NAME="group%d" VALUE=a CHECKED><INPUT TYPE=radio NAME="group%d" VALUE=b>' % (i // 12, i // 12))
        elif t == 2: out.append('<INPUT TYPE=checkbox NAME="check%d" VALUE=1>' % i)
        elif t == 3: out.append('<SELECT NAME="sel%d"><OPTION>one<OPTION SELECTED>two<OPTION>three</SELECT>' % i)
        elif t == 4: out.append('<TEXTAREA NAME="area%d" ROWS=2 COLS=10>a < b > c &amp; d</TEXTAREA>' % i)
        else: out.append('<INPUT TYPE=hidden NAME="hidden%d" VALUE="h">' % i)
        if i % 10 == 9: out.append('<BR>\n')
    out.append('<INPUT TYPE=submit NAME=go VALUE=Go></FORM>\n')
    out.append('<TABLE BORDER=1><TR><TD>' * 12 + 'twelve tables deep' + '</TD></TR></TABLE>' * 12 + '\n')
    out.append('<P>' + words(r, 3500) + '\n')
    out.append('<P>' + 'supercalifragilistic' * 250 + '\n')
    out.append('<PRE>' + ('a < b > c &lt; &gt; ' * 200) + '</PRE>\n')
    out.append('<P>Cut off at the end: &amp')
    out.append('<B')

def main():
    kind = sys.argv[1]
    out = []
    if kind == 'nodes': nodes(out, int(sys.argv[2]) if len(sys.argv) > 2 else 300000)
    elif kind == 'big': big(out, int(sys.argv[2]) if len(sys.argv) > 2 else 230000)
    elif kind == 'attrs': attrs(out)
    elif kind == 'edges': edges(out)
    else: sys.exit(__doc__)
    sys.stdout.write(''.join(out))

main()
