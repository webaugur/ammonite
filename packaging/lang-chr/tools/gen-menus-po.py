#!/usr/bin/env python3
"""Generate po/gnome-menus-3.0.po (Applications-menu category names) from chr_tables.DIRS."""
import os, glob, re
from chr_tables import DIRS
out = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'po', 'gnome-menus-3.0.po')
L = ['# Cherokee (chr / ᏣᎳᎩ) translations for gnome-menus-3.0 (Applications menu categories).',
     '# Machine-drafted; needs native-speaker review.',
     'msgid ""','msgstr ""','"Project-Id-Version: ammonite-lang-chr 0.1.1\\n"','"Language: chr\\n"',
     '"MIME-Version: 1.0\\n"','"Content-Type: text/plain; charset=UTF-8\\n"','"Content-Transfer-Encoding: 8bit\\n"',
     '"Plural-Forms: nplurals=2; plural=(n != 1);\\n"','']
seen = set()
for f in sorted(glob.glob('/usr/share/desktop-directories/*.directory')):
    m = re.search(r'^Name=(.*)$', open(f, encoding='utf-8').read(), re.M)
    en = m.group(1) if m else None
    if en and en in DIRS and en not in seen and DIRS[en] != en:
        seen.add(en); L += ['msgid "%s"' % en, 'msgstr "%s"' % DIRS[en], '']
open(out, 'w', encoding='utf-8').write('\n'.join(L))
print(len(seen), 'strings')

