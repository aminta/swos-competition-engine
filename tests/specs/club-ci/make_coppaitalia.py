"""Builds coppaitalia-2026-27.json (swc/1, a SEATS club cup) from the tree spec (coppaitalia-tree-2026-27.json:
Lega Serie A C.U. n. 253, art. 3 + Allegato 1). Three knockout stages = the entry points (R0 / R1 + R2 / R3..R6): seats 37..44, 9..36, 1..8."""
import json
import os

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = json.load(open(os.path.join(HERE, 'coppaitalia-tree-2026-27.json')))
REF = {'doc': 'Lega Serie A, Comunicato Ufficiale n. 253 (27/05/2024), Coppa Italia regulations', 'article': 'art. 3.1-3.8 + Allegato 1',
       'url': 'https://www.legaseriea.it/'}
STAGES = (('prelim', ('R0',)), ('r1', ('R1', 'R2')), ('r3', ('R3', 'R4', 'R5', 'R6')))
T = {r['id']: r for r in SRC['rounds']}


def seat(x):
    return int(x[1:]) if x[0] == 's' else None


def side(x, order, prev_sel):
    s = seat(x)
    return {'selector': 0, 'order': order[s]} if s else {'selector': prev_sel, 'order': int(x.split('.')[1])}


def stage(k, sid, rounds):
    r0 = T[rounds[0]]
    seats = sorted({seat(x) for t in r0['ties'] for x in t if seat(x)})
    order = {s: i + 1 for i, s in enumerate(seats)}
    ents = [{'seats': seats, 'ref': REF}]
    if k:
        prev = STAGES[k - 1]
        ents.append({'from': 'ita.coppaitalia:' + prev[0], 'result': 'winners', 'order_by': 'tie', 'count': len(T[prev[1][-1]]['ties']), 'ref': REF})
    out = []
    for i, rid in enumerate(rounds):
        R = T[rid]
        rr = {'ties': len(R['ties']), 'legs': R['legs'], 'home': R['home'], 'decider': R['decider']}
        if i == 0:
            rr['pairing'] = 'ranked'
            rr['pairs_by_rank'] = [{'home': side(h, order, 1), 'away': side(a, order, 1)} for h, a in R['ties']]
            rr['pairs_by_rank_ref'] = REF
        else:
            rr['pairing'] = 'bracket'
        rr['ref'] = REF
        out.append(rr)
    return {'id': sid, 'type': 'knockout' if k == len(STAGES) - 1 else 'playoff', 'entrants': ents, 'rounds': out}   # (a playoff qualifies several)


spec = {'schema': 'swc/1', 'id': 'ita.coppaitalia.2026-27', 'host_world': 1, 'languages': ['it', 'en', 'fr', 'de'],
        'countries': {'ITA': {'names': {'it': 'ITALIA', 'en': 'ITALY', 'fr': 'ITALIE', 'de': 'ITALIEN'}}},
        'clubs': [],
        'competitions': [{'id': 'ita.coppaitalia', 'kind': 'cup', 'country': 'ITA',
                          'names': {l: ['COPPA ITALIA', 'COPPA ITALIA'] for l in ('it', 'en', 'fr', 'de')},
                          'participants': {'count': 44, 'seats': 44},
                          'stages': [stage(k, sid, rs) for k, (sid, rs) in enumerate(STAGES)],
                          'modes': ['career', 'season']}]}
if __name__ == '__main__':
    import sys
    out = os.path.join(HERE, 'coppaitalia-2026-27.json')
    if sys.argv[1:] == ['--check']:                         # run_specs: the committed spec is this generator's output
        same = json.load(open(out)) == spec
        print('coppaitalia-2026-27.json = make_coppaitalia.py output' if same else 'FAIL: coppaitalia-2026-27.json is stale (re-run make_coppaitalia.py)')
        sys.exit(0 if same else 1)
    json.dump(spec, open(out, 'w'), indent=1, ensure_ascii=False)
    print('ok')
