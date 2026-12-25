#!/usr/bin/env python3
"""Add Name[chr] (Cherokee title) + Comment[chr] (English tooltip) to .desktop / .directory files.
User-level only: edits ~/Desktop in place, writes overrides into ~/.local/share/{applications,desktop-directories}.
World/Earth -> ᎡᎶᎯ (Elohi). Names without a vetted Cherokee term keep their proper-noun/Latin form."""
import glob, os, re, shutil, sys, collections
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from dlib import rd, targets, H

from chr_tables import ELOHI, EXACT, DIRS, SUFFIX
def cher(name, table):
    if name in table: return table[name]
    for en, ch in SUFFIX:
        if name.endswith(en) and len(name) > len(en): return name[:-len(en)] + ch
    n = re.sub(r'\bEarth', ELOHI, name)
    n = re.sub(r'\bWorld\b', ELOHI, n)
    return n
def tip(name, comment):
    c = (comment or '').strip()
    if not c: return name
    return c if name.lower() in c.lower() else name + ' — ' + c

def edit(text, name, comment):
    """text of a .desktop/.directory; returns new text with Name[chr]/Comment[chr] in the main group"""
    lines = text.split('\n'); out = []; sec = None; main = None; ins = None
    for i, l in enumerate(lines):
        if l.startswith('['): sec = l
        if sec in ('[Desktop Entry]', '[Desktop Entry]') and (l.startswith('Name[chr]=') or l.startswith('Comment[chr]=')): continue
        out.append(l)
        if sec == '[Desktop Entry]' and l.startswith('Name=') and ins is None: ins = len(out)
    if ins is None: return None
    hascomment = False; sec = None
    for l in out:
        if l.startswith('['): sec = l
        if sec == '[Desktop Entry]' and l.startswith('Comment='): hascomment = True
    add = ['Name[chr]=' + name, 'Comment[chr]=' + comment]
    if not hascomment: add.append('Comment=' + comment)
    out[ins:ins] = add
    return '\n'.join(out)

stats = collections.Counter(); examples = []; errs = []
def process(kind, src, dst, table):
    raw = open(src, encoding='utf-8', errors='replace').read()
    d = rd(src); en = d.get('Name', '')
    if not en: stats['skipped-noname'] += 1; return
    ch = cher(en, table); cm = tip(en, d.get('Comment', ''))
    new = edit(raw, ch, cm)
    if new is None: errs.append(src); return
    mode = os.stat(src).st_mode & 0o7777
    if os.path.islink(dst): os.unlink(dst)
    os.makedirs(os.path.dirname(dst), exist_ok=True)
    open(dst, 'w', encoding='utf-8').write(new)
    os.chmod(dst, mode if kind == 'desk' else (mode | 0o644))
    stats[kind] += 1
    if len(examples) < 400: examples.append((kind, en, ch, cm))

for kind, f in targets():
    d = rd(f)
    if d.get('NoDisplay') == 'true' and kind != 'desk': continue
    if kind == 'desk':
        process('desk', f, f, EXACT)
    else:
        process(kind, f, H + '/.local/share/applications/' + os.path.basename(f), EXACT)
for f in sorted(glob.glob('/usr/share/desktop-directories/*.directory')):
    dst = H + '/.local/share/desktop-directories/' + os.path.basename(f)
    process('dir-sys', f, dst, DIRS)
for f in sorted(glob.glob(H + '/.local/share/desktop-directories/*.directory')):
    if os.path.exists('/usr/share/desktop-directories/' + os.path.basename(f)): continue
    process('dir-local', f, f, DIRS)
print(dict(stats)); print('errors', errs)
for k, e, c, t in examples:
    if k in ('desk','dir-sys') or e in ('Settings','Files','Calculator','Google Earth','Terminal'): print(k, '|', e, '|', c, '|', t[:70])

