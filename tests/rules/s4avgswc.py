"""S4 (b) 5: the Mod's promedio for each pack of a world that has one -- gplay.compile_spec of its kind-7 entry
and mkseason's history (GP_PROM_TAB rows) -- joined with s4emit.py's index: one line a promedio,
   <k>.swc base b0..b5 nrows (glob p2 m2 p1 m1)...
   python3 -I tests/rules/s4avgswc.py <mod checkout> <world dir> <s4emit out dir>     (read-only on the Mod)"""
import json, os, sys
MOD, WORLD, OUT = (os.path.abspath(a) for a in sys.argv[1:4])
os.environ['SEASON_PACKS'] = ','.join(os.path.join(WORLD, d) for d in sorted(os.listdir(WORLD))
                                      if d != 'national' and os.path.isfile(os.path.join(WORLD, d, 'pack.json')))
sys.path.insert(0, os.path.join(MOD, 'tools'))
os.chdir(os.path.join(MOD, 'tools'))
_out, sys.stdout = sys.stdout, sys.stderr
import complist  # noqa: E402
complist.check_titles = lambda *a, **k: []
import mkseason, gplay  # noqa: E402
idx = {}
for line in open(os.path.join(OUT, 'index.txt')):
    if not line.strip():
        continue
    k, w, f, d, n, pid = line.split()
    if d == '0':
        idx[pid] = k
for pk in mkseason.packs():
    lg = pk.league
    if pk.world is None or not lg:
        continue
    pro = [po for po in (lg.get('ko_playoffs') or []) if isinstance(po, dict) and po.get('kind') == 'promedio']
    if not pro:
        continue
    byt = gplay.compile_spec([pro[0]], len(pk.divisions()))[:6]
    rows = pk.promedio() or []
    base = pk.files[lg['clubs']][1]
    _out.write('%s.swc %d %s %d %s\n' % (idx[pk.meta['id']], base, ' '.join(map(str, byt)), len(rows),
                                        ' '.join(str(v) for r in rows for v in r)))
