"""tests/rules/redraw_corpus.py -- the Mod's redraw goldens (tools/s7redraw_golden.json: the oracle
tools/s7redraw.py's groups for 27 cases, real Serie C / D 2026-27 and synthetic) as numbers only, no
club names: tests/rules/specs/redraw_golden.txt, read by redraw_golden.c.

    python3 tests/rules/redraw_corpus.py <swos-9697-mod checkout> > tests/rules/specs/redraw_golden.txt

Per case: 'case NAME NG SIZE SEED N', 'anchors LAT LON ...' (groups in letter order), then N clubs in
ident order: 'LAT LON LAST PREV SECOND OUT' (groups by index, 255 = none)."""
import json
import sys

src = sys.argv[1] + '/tools/s7redraw_golden.json'
print(f'# from the Mod tools/s7redraw_golden.json (md5 in check.sh); groups by index, 255 = none')
for c in json.load(open(src)):
    groups = sorted(c['anchors'])
    gi = {g: i for i, g in enumerate(groups)}
    ids = [x[0] for x in c['clubs']]
    assert ids == sorted(ids)
    last, prev, out = dict(c['last']), dict(c['prev_second']), dict(c['out'])
    sec = set(c['second'])
    print(f"case {c['name']} {len(groups)} {c['size']} {c['seed']} {len(ids)}")
    print('anchors ' + ' '.join(f"{c['anchors'][g][0]} {c['anchors'][g][1]}" for g in groups))
    for k, la, lo in c['clubs']:
        g = lambda d: gi[d[k]] if d.get(k) is not None else 255
        print(la, lo, g(last), g(prev), int(k in sec), gi[out[k]])
