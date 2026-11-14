"""S4's oracle: every mid-season split of a career world (the Mod's mkseason.splits() on the world's packs) through
the Mod's own split.py entry() -- the SP_TAB entry the exe gets -- written with its spec as a stream of numbers for
tests/rules/s4split.c, which compiles the same spec with sr_split_entry and compares the bytes.
   python3 tests/rules/s4split.py <mod checkout> <world dir> > out.txt     (read-only: nothing in the Mod is written)
   python3 tests/rules/s4split.py <mod checkout> <world dir> --callbacks    (first line: the Mod's split.CALLBACKS,
                                                                            "count name ...", for tests/rules/s4swc.c)
   python3 tests/rules/s4split.py <mod checkout> --orient 2 3 ... > o.txt  (_orient alone: tests/rules/s4orient.txt)
The pair tables are the game's (dseg_11F356, as the Mod patches them: oddtables), from the Mod's orig/ITALIAN.EXE."""
import os
import sys

MOD = os.path.abspath(sys.argv[1])
if sys.argv[2] == '--orient':                           # _orient alone, for the sizes given (slow past 19 clubs:
    sys.path.insert(0, os.path.join(MOD, 'tools'))      # 20 takes ~10 min; 24, 26-28, 30 never end)
    import split                                        # noqa: E402
    for m in map(int, sys.argv[3:]):
        o = split._orient(m, split._round_robin(m))
        print(m, len(o), len(o[0]), ' '.join(f'{a} {b}' for rd in o for a, b in rd))
    sys.exit(0)
WORLD = os.path.abspath(sys.argv[2])
os.environ['SEASON_PACKS'] = ','.join(os.path.join(WORLD, d) for d in sorted(os.listdir(WORLD))
                                      if d != 'national' and os.path.isfile(os.path.join(WORLD, d, 'pack.json')))
sys.path.insert(0, os.path.join(MOD, 'tools'))
os.chdir(os.path.join(MOD, 'tools'))
_out = sys.stdout
sys.stdout = sys.stderr                                 # (the Mod's tools print progress)
import complist                                         # noqa: E402
complist.check_titles = lambda *a, **k: []             # (club names' charset -- 4.1.2 refuses '&' --: no split input)
import lepatch, oddtables, split, mkseason              # noqa: E402

p = lepatch.LEPatch(os.path.join(MOD, 'orig', 'ITALIAN.EXE'))
oddtables.patch(p)
s = split.sites(p)
entries = mkseason.splits()
HOME = {'seeded': 0, 'balance': 1}
w = []
for world, file, div, n, spec in entries:
    stages = spec.get('stages') or []
    t = split.pair_table(p, s, n) if n <= 24 else []
    body, d1, d2 = split.entry(world, file, div, n, spec, t)
    x = [world, file, div, n, spec['games'], len(stages)]
    wk = spec.get('weeks') or []
    x += [len(wk)] + wk
    x += [len(t)] + [v for pr in t for v in pr]
    for st in stages:
        cb = split.CALLBACKS.index(st['then']) + 1 if st.get('then') else 0
        tb = st['table'] + 1 if st.get('table') is not None else 0
        fx = 'fixtures' in st
        home = st.get('home', 'seeded')
        x += [int(fx), st['after'], int(bool(st.get('reset'))), int(bool(st.get('keep'))),
              HOME.get(home, 1 + int(home[7:]) if home.startswith('reverse') else 0), cb, tb,
              int(bool(st.get('annual'))), int(bool(st.get('wins')))]
        if fx:
            mem = st.get('members')
            x += [0, 0] + ([len(mem)] + mem if mem else [0])
            x += [len(st['fixtures'])] + [v for d in st['fixtures'] for v in [len(d)] + [c for pr in d for c in pr]]
        else:
            g = st['groups']
            x += [len(g)] + g + st['rounds'] + [split.POINTS[q] for q in st.get('points') or ['full'] * len(g)]
            perm = st.get('perm')
            x += [len(perm)] + perm if perm else [0]
            x += [0]
    x += [len(body)] + list(body)
    w.append(' '.join(str(v) for v in x))
head = f'{len(split.CALLBACKS)} ' + ' '.join(split.CALLBACKS) + '\n' if sys.argv[3:] == ['--callbacks'] else ''
_out.write(head + f'{len(w)}\n' + '\n'.join(w) + '\n')
