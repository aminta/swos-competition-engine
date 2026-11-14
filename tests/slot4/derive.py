"""milestone C: the windows from the swc/1.8 calendar alone (the arithmetic swcc slot4 does), fport canonical form."""
import json, sys
END = 65535
def units(c, d):
    dv = c['divisions'][d]
    if 'weeks' in dv: return dv['weeks']
    n, f, l = dv['days'], c['first'], c['last']
    if n == 1: return [f]
    if l < f: l += 96
    return [f + i * (l - f) // (n - 1) for i in range(n)]
def windows(c):
    if 'divisions' not in c: return {'unresolved': c['unresolved']}
    nd = len(c['divisions']); wk = [units(c, d) for d in range(nd)]; out = {d: [] for d in range(nd)}
    for s in c['season_end']:
        for d in s['divs']:
            if d < nd: out[d].append([wk[d][-1], END, s['user'], None])
    for s in c['stages']:
        b = wk[s['div']][s['week_index']]
        for x in s['chain']:
            e = min(b + x['days'] + 1, 255)
            for d in x['divs']:
                if d < nd: out[d].append([b, e, x['user'], None])
            b = e
    for s in c['supercups']:
        lw = wk[0]; w1 = s['date']
        e = s['final'] if s['final'] is not None else w1
        b = lw[0] if s['early'] else max([u for u in lw if u < w1] or [lw[0]])
        out[0].append([b, e, s['user'], 'entrant'])
    for r in c['cupd']:
        for d in r['divs']:
            b = max([u for u in wk[d] if u < r['week1']] or [wk[d][0]])
            out[d].append([b, r['week2'] if r['week2'] is not None else r['week1'], r['user'], 'alive'])
    res = {str(d): sorted(ws, key=lambda x: (x[0], x[1], x[2])) for d, ws in out.items() if ws}
    if 'unresolved' in c: res['unresolved'] = c['unresolved']
    return res
cal = json.load(open(sys.argv[1]))
print(json.dumps({cc: windows(c) for cc, c in sorted(cal.items())}, indent=1, sort_keys=True))
