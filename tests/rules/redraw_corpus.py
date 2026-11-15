"""tests/rules/redraw_corpus.py -- the Mod's redraw goldens (tools/s7redraw_golden.json: the oracle
tools/s7redraw.py's groups for 27 cases, real Serie C / D 2026-27 and synthetic) as numbers only, no
club names: tests/rules/specs/redraw_golden.txt, read by redraw_golden.c.

    python3 tests/rules/redraw_corpus.py <swos-9697-mod checkout> > tests/rules/specs/redraw_golden.txt

Per case: 'case NAME NG SIZE SEED N', 'anchors LAT LON ...' (groups in letter order), then N clubs in
ident order: 'LAT LON LAST PREV SECOND OUT' (groups by index, 255 = none).
Then the tie cases (MC: the Hungarian's tie order caught by the goldens alone): built here, their groups from the Mod's
oracle itself (tools/s7redraw.py rule(), imported from the checkout) - clubs sharing a town or equidistant from two
anchors, where the order in which equal costs are taken decides the groups."""
import json
import os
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

sys.path.insert(0, os.path.join(sys.argv[1], 'tools'))
import s7redraw as O                                    # (the Mod's oracle: the rule the goldens come from)
ties = [
    ('tie_all', {i: (4500, 1000) for i in range(1, 5)}, {'A': (4600, 1000), 'B': (4400, 1000)}, 2, {}),
    ('tie_pair', {1: (4500, 1000), 2: (4500, 1000), 3: (4520, 990), 4: (4480, 1010)}, {'A': (4600, 1000), 'B': (4400, 1000)}, 2, {}),
    ('tie_last', {i: (4500 + 10 * (i % 2), 1000) for i in range(1, 7)}, {'A': (4600, 1000), 'B': (4400, 1000), 'C': (4505, 1300)},
     2, {1: 'A', 2: 'B', 5: 'C'}),
    ('tie_d', {i: (4300 + 40 * (i // 4), 1100 + 30 * (i % 2)) for i in range(1, 28)},
     {g: (4300 + 50 * k, 1100 + 15 * (k % 3)) for k, g in enumerate('ABCDEFGHI')}, 3, {}),
]
for name, clubs, anchors, size, last in ties:
    groups = sorted(anchors)
    gi = {g: i for i, g in enumerate(groups)}
    out = O.rule(clubs, anchors, size, last, None, None, 0)
    ids = sorted(clubs)
    print(f"case {name} {len(groups)} {size} 0 {len(ids)}")
    print('anchors ' + ' '.join(f"{anchors[g][0]} {anchors[g][1]}" for g in groups))
    for k in ids:
        print(clubs[k][0], clubs[k][1], gi[last[k]] if k in last else 255, 255, 0, gi[out[k]])
