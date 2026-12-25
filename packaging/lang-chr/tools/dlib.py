import glob,os
H=os.path.expanduser('~')
def rd(p):
    d={};sec=None
    for l in open(p,encoding='utf-8',errors='replace'):
        l=l.rstrip('\n')
        if l.startswith('['): sec=l; continue
        if sec=='[Desktop Entry]' and '=' in l and not l.startswith('#'):
            k,v=l.split('=',1); d.setdefault(k,v)
    return d
def targets():
    """returns list of (kind, path) ; kind in desk, local, sys"""
    out=[];seen=set()
    for f in sorted(glob.glob(H+'/Desktop/*.desktop')):
        if os.path.exists(f): out.append(('desk',f))
    for f in sorted(glob.glob(H+'/.local/share/applications/*.desktop')):
        if os.path.exists(f): out.append(('local',f)); seen.add(os.path.basename(f))
    for f in sorted(glob.glob('/usr/share/applications/*.desktop')):
        if os.path.basename(f) in seen: continue
        d=rd(f)
        if d.get('NoDisplay')=='true' or d.get('Hidden')=='true' or d.get('Type') not in('Application','Link'): continue
        out.append(('sys',f))
    return out
