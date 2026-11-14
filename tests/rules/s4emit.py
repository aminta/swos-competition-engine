"""S4 (b) 5: each split / fixtures division of a career world's packs as a self-contained swc/1.9 spec (schema/v1.md
v1.9), from the Mod's own split.entry() input for it; tests/rules/check.sh compiles them with swcc and compares
(s4swc.c, s4avgswc.c). Read-only on the Mod: nothing in it is written.
   python3 -I tests/rules/s4emit.py <mod checkout> <world dir> <out dir>
out/<n>.json: the spec; out/index.txt: n world file div clubs <pack id> (the order of mkseason.splits())."""
import json, os, sys

MOD, WORLD, OUT = (os.path.abspath(a) for a in sys.argv[1:4])
os.environ['SEASON_PACKS'] = ','.join(os.path.join(WORLD, d) for d in sorted(os.listdir(WORLD))
                                      if d != 'national' and os.path.isfile(os.path.join(WORLD, d, 'pack.json')))
sys.path.insert(0, os.path.join(MOD, 'tools'))
os.chdir(os.path.join(MOD, 'tools'))
_out, sys.stdout = sys.stdout, sys.stderr
import complist  # noqa: E402
complist.check_titles = lambda *a, **k: []    # (the club names' charset: no split input; 84 worlds have '&' names)
import mkseason, split  # noqa: E402

RND = {'none': 0, 'single': 1, 'double': 2, 'triple': 3, 'quadruple': 4}
os.makedirs(OUT, exist_ok=True)
idx = []


def cid(pk, k):
    return 'club:x%s.%s' % (pk.meta['id'].split('-')[-1], ''.join(ch if ch.isalnum() else '_' for ch in k.lower()))


for pk in mkseason.packs():
    lg = pk.league
    if pk.world is None or not lg:
        continue
    file = pk.files[lg['clubs']][0]
    cc = pk.meta['id'].split('-')[-1]
    for d, dv in enumerate(pk.divisions()):
        sp = dv.get('split') or (lg.get('split') if d == 0 else None)
        games = dv.get('games') if 'divisions' in lg else None
        if not sp and games is None:
            continue
        rows = [k for k in pk.league_clubs if pk.division[k] == d]
        n = len(rows)
        ids = [cid(pk, k) for k in rows]
        stages, banked, annual = [], [], False
        sts = (sp.get('stages') or [sp]) if sp else []
        if not sts or 'fixtures' not in sts[0]:
            g0 = sts[0]['after'] // split.days_before(n, 1) if sts else games
            stages.append({'id': 'regular', 'type': 'round_robin', 'legs': g0,
                           'tiebreakers': ['points', 'goal_difference', 'goals_for', 'draw_lots']})
        for i, st in enumerate(sts):
            sid = 's%d' % i
            if 'fixtures' in st:
                x = {'id': sid, 'type': 'round_robin', 'schedule': 'fixed', 'after': st['after'],
                     'fixtures': [[[ids[rows.index(a)], ids[rows.index(b)]] for a, b in dd] for dd in st['fixtures']],
                     'tiebreakers': ['points', 'wins', 'goal_difference', 'goals_for'] if st.get('tiebreak') == 'wins'
                     else ['points', 'goal_difference', 'goals_for', 'draw_lots']}
                if st.get('zones'):
                    x['zones'] = [[ids[rows.index(c)] for c in z] for z in st['zones']]
            else:
                x = {'id': sid, 'type': 'split', 'after_stage': stages[-1]['id'], 'after': st['after'],
                     'home': st.get('home', 'seeded'),
                     'sections': [{'positions': '%d-%d' % tuple(g['places']), 'rounds': RND[g.get('rounds', 'single')],
                                   'carry': g.get('points', 'full')} for g in st.get('groups') or []]}
                if st.get('places_snake'):
                    x['places'] = 'snake'
                elif st.get('places') is not None:
                    x['places'] = st['places']
                if st.get('keep'):
                    x['keep'] = st['keep']
            if st.get('reset'):
                x['reset'] = True
            if st.get('table') is not None:
                x['bank'] = st['table']
                banked.append(sid)
            if st.get('then'):
                x['after_routine'] = st['then']
            annual = annual or bool(st.get('annual'))
            stages.append(x)
        for x in stages:
            if x['type'] == 'round_robin' and n > 24:
                x['long_table'] = True
        if annual:
            stages.append({'id': 'annual', 'type': 'aggregate_table', 'of': banked, 'mode': 'sum'})
        comp = {'id': 'x%s.d%d' % (cc, d + 1), 'kind': 'league', 'country': 'TST', 'level': 1,
                'names': {l: ['DIV', 'DIV'] for l in ('it', 'en', 'fr', 'de')},
                'participants': {'count': n, 'clubs': ids}, 'points': {'win': 3, 'draw': 1, 'loss': 0},
                'stages': stages, 'outcomes': [{'stage': stages[0]['id'], 'positions': '1', 'tag': 'champion'}],
                'modes': ['career', 'season', 'preset']}
        if sp and sp.get('weeks'):
            comp['weeks'] = sp['weeks']
        comps, clubs_extra = [comp], []
        pro = [po for po in (lg.get('ko_playoffs') or []) if isinstance(po, dict) and po.get('kind') == 'promedio']
        if pro and d == 0:                      # Argentina: the promedio (average_table), its target league as a stub
            po, divs = pro[0], pk.divisions()
            for dd in range(1, po['loser_div'] + 1):
                rr = [k for k in pk.league_clubs if pk.division[k] == dd]
                clubs_extra += rr
                comps.append({'id': 'x%s.d%d' % (cc, dd + 1), 'kind': 'league', 'country': 'TST', 'level': dd + 1,
                              'names': {l: ['DIV', 'DIV'] for l in ('it', 'en', 'fr', 'de')},
                              'participants': {'count': len(rr), 'clubs': [cid(pk, k) for k in rr]},
                              'stages': [{'id': 'table', 'type': 'round_robin', 'legs': 2,
                                          'tiebreakers': ['points', 'goal_difference', 'goals_for', 'draw_lots']}],
                              'outcomes': [{'stage': 'table', 'positions': '1', 'tag': 'champion'}],
                              'modes': ['career', 'season', 'preset']})
            tgt = 'x%s.d%d' % (cc, po['loser_div'] + 1)
            comps[-1]['outcomes'].append({'stage': 'table', 'positions': '1-2', 'tag': 'promoted', 'to': comp['id'],
                                          'season': 'next'})        # (the two places the promedio frees)
            stages.append({'id': 'promedio', 'type': 'average_table', 'of': [comp['id']], 'seasons': 3,
                           'metric': 'points_per_match', 'newcomer': 'current_only', 'matches': po['matches'],
                           'history': [{'club': cid(pk, e[0]), 'seasons': [[e[1], e[2]], [e[3], e[4]]]}
                                       for e in lg.get('promedio_history') or []]})
            tab = 'annual' if annual else stages[0]['id']
            comp['outcomes'] += [{'stage': 'promedio', 'positions': str(n), 'tag': 'relegated', 'to': tgt, 'season': 'next'},
                                 {'stage': tab, 'positions': str(n), 'tag': 'relegated', 'to': tgt, 'season': 'next'}]
        allc = rows + clubs_extra
        spec = {'schema': 'swc/1.9', 'id': 'x.%s.d%d' % (cc, d + 1), 'host_world': pk.world,
                'languages': ['it', 'en', 'fr', 'de'],
                'countries': {'TST': {'names': {l: 'TEST' for l in ('it', 'en', 'fr', 'de')}}},
                'clubs': [{'id': cid(pk, k), 'name': 'C%d' % i, 'country': 'TST',
                           'host': {'file': file, 'ordinal': pk.where[k][1]}} for i, k in enumerate(allc)],
                'competitions': comps}
        k = len(idx)
        json.dump(spec, open(os.path.join(OUT, '%d.json' % k), 'w'), indent=1)
        idx.append('%d %d %d %d %d %s' % (k, pk.world, file, d, n, pk.meta['id']))
open(os.path.join(OUT, 'index.txt'), 'w').write('\n'.join(idx) + '\n')
print(len(idx), 'divisions', file=_out)
