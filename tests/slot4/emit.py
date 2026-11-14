"""milestone C cross-check: the swc/1.8 'calendar' of each pack of a world, from the Mod's tools/fport.py functions
(read-only on the Mod; until swc_pack emits it). python3 tests/slot4/emit.py <mod checkout with tools/fport.py> <world dir>
then: swcc slot4 cal.json > c.json; python3 tools/fport.py --json <world dir> | cmp - c.json"""
import json, os, sys
TOOLS = os.path.join(os.path.abspath(sys.argv[1]), 'tools')
sys.path.insert(0, TOOLS)
os.chdir(TOOLS)
import fport, split
from fport import _league, _divisions, _split_divs, _divs_of, po_days, league_header_weeks, days_of, SEASON_END

def calendar(pk, sc):
    lg = _league(pk)
    if not lg: return None
    divs = _divisions(pk, lg); nd = len(divs)
    if not nd: return None
    if not all(dv['teams'] >= 2 for dv in divs): return {'unresolved': 'no club count for the league'}
    first, last = league_header_weeks(lg.get('dates_from', 14))
    sd = dict(_split_divs(divs)); cal = {'first': first, 'last': last, 'divisions': []}
    for d, dv in enumerate(divs):
        if d in sd: cal['divisions'].append({'weeks': [split.week_of(x) for x in sd[d]['weeks']]})
        else:
            games = (dv.get('split') or {}).get('games') or lg.get('games', 2)
            cal['divisions'].append({'days': days_of(dv['teams'] + dv['teams'] % 2, games)})
    pos = lg.get('ko_playoffs') or []; pos = pos if isinstance(pos, list) else []
    keys = {po.get('key'): po for po in pos if isinstance(po, dict)}
    se = []
    if lg.get('playoffs') == 'ita':
        par = lg.get('parallel'); par = par[0] if isinstance(par, list) else par
        ds = {par['upper']} | set(range(par['first'], par['first'] + par['count'])) if par else {1}
        se.append({'user': 'dplay', 'divs': sorted(ds)})
    for po in pos:
        if isinstance(po, dict) and po.get('kind') in SEASON_END:
            se.append({'user': po['kind'] + ':' + po.get('key', ''), 'divs': sorted(_divs_of(po))})
    cal['season_end'] = se
    after = {po.get('build_after'): po.get('key') for po in pos if isinstance(po, dict) and po.get('build_after')}
    stg = []
    for si, sp in _split_divs(divs):
        st = sp.get('stages') or []
        for k, s in enumerate(st):
            li = (st[k + 1]['after'] if k + 1 < len(st) else len(sp['weeks'])) - 1
            key, seen, ch = after.get(s.get('then')), set(), []
            while key in keys and key not in seen:
                seen.add(key); po = keys[key]
                ch.append({'user': 'stage:' + key, 'days': po_days(po), 'divs': sorted(_divs_of(po) | {si})})
                key = po.get('then_build')
            if ch: stg.append({'div': si, 'week_index': li, 'chain': ch})
    cal['stages'] = stg
    cc = str(pk.get('id', '')).split('-')[-1]; sup = []
    for name in (cc, 'uefa'):
        d0 = sc.get(name)
        if not d0 or (name == 'uefa' and pk.get('continent') not in ('europe', 0, None)): continue
        sup.append({'user': 'supercup:' + name, 'date': split.week_of(d0['date']),
                    'final': split.week_of(d0['final_date']) if d0.get('final_date') else None, 'early': bool(d0.get('early'))})
    cal['supercups'] = sup
    cdl = []; cd = lg.get('cup_d')
    if cd and pk.get('dir'):
        import cupd
        sdv = [i for i, dv in enumerate(divs) if 'SERIE D' in (dv['names'].get('*') or dv['names'].get('it') or [''])[0]]
        for r in json.load(open(os.path.join(pk['dir'], cd['file'])))['rounds']:
            w1, w2 = cupd._weeks(r.get('date', ''))
            if not w1: continue
            if r.get('legs', 1) == 2 and not w2: w2 = w1 + 2
            cdl.append({'user': 'cupd:' + r.get('round', '?'), 'divs': sdv, 'week1': w1, 'week2': w2 if r.get('legs', 1) == 2 else None})
    cal['cupd'] = cdl
    # unresolved: as fport (stage_titles never reached)
    done = {c['user'][6:] for s in stg for c in s['chain']}
    un = [po['key'] for po in pos if isinstance(po, dict) and po.get('kind') == 'stage_title' and not po.get('build_after')
          and not any(q.get('then_build') == po.get('key') for q in pos if isinstance(q, dict))]
    un += [po['key'] for po in pos if isinstance(po, dict) and po.get('kind') == 'stage_title' and po.get('build_after') and po['key'] not in done]
    if un: cal['unresolved'] = un
    return cal

src = os.path.abspath(sys.argv[2]); out = {}
sc = {k: v for k, v in json.load(open(fport.SC_DATA)).items() if not k.startswith('_')}
for cc in sorted(os.listdir(src)):
    f = os.path.join(src, cc, 'pack.json')
    if os.path.isfile(f):
        pk = json.load(open(f)); pk['dir'] = os.path.join(src, cc)
        c = calendar(pk, sc)
        if c is not None: out[cc] = c
print(json.dumps(out, indent=1, sort_keys=True))
