#!/usr/bin/env python3
"""CI-C red twins (MC 27/11): the SEATS club cup rules, as mutations of club-ci/coppaitalia-2026-27.json (and of ok/mini.json for a
non-seats cup), each refused by `swcc validate` with its message; then the reader's own checks (format/swc_format.c, v6) as byte
pokes of the compiled cup (re-hashed, so only the reader can refuse), each refused by `swcc dump`.
Usage: club_ci_bad.py SWCC"""
import copy
import json
import os
import struct
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
CUP = os.path.join(HERE, 'specs', 'club-ci', 'coppaitalia-2026-27.json')
MINI = os.path.join(HERE, 'specs', 'ok', 'mini.json')


def _cup():
    x = json.load(open(CUP))
    return x, x['competitions'][0]['stages']


def spec_twins():
    """[(name, spec, expected message)]"""
    out = []

    def add(name, msg, f):
        x, s = _cup()
        f(x, s)
        out.append((name, x, msg))

    def twice(x, s):
        e = s[1]['entrants'][0]['seats']
        e[1] = e[0]
    add('seat_twice', 'seat 9 enters the cup twice', twice)
    add('seat_missing', 'seat 45 never enters the cup', lambda x, s: x['competitions'][0].update(participants={'count': 45, 'seats': 45}))
    add('seat_out_of_range', 'a seat is a number 1..44', lambda x, s: s[1]['entrants'][0]['seats'].__setitem__(0, 45))

    def higher(x, s):
        p = s[0]['rounds'][0]['pairs_by_rank'][0]
        p['home'], p['away'] = p['away'], p['home']
    add('ranked_higher_first', 'a lowest_entry pair is authored with the lower seat at home', higher)
    add('lowest_on_two_legs', 'home "lowest_entry" is a single-match round', lambda x, s: s[2]['rounds'][2].update(home='lowest_entry'))
    add('lowest2_on_one_leg', 'home "lowest_entry_second_leg" is a two-legged round',
        lambda x, s: s[0]['rounds'][0].update(home='lowest_entry_second_leg'))
    add('third_place_lowest', 'no third_place on a "lowest_entry" round', lambda x, s: s[2]['rounds'][1].update(third_place=True))
    add('third_place_neutral', 'no third_place on a "neutral_drawn" round', lambda x, s: s[2]['rounds'][3].update(third_place=True))
    add('neutral_drawn_two_ties', 'home "neutral_drawn": a later round of one single match', lambda x, s: s[2]['rounds'][2].update(home='neutral_drawn'))
    add('neutral_drawn_first_round', 'home "neutral_drawn": a later round of one single match',
        lambda x, s: s[0]['rounds'][0].update(home='neutral_drawn'))
    m = json.load(open(MINI))
    ko = next(st for cp in m['competitions'] for st in cp.get('stages', []) if st.get('rounds'))
    ko['rounds'][0]['home'] = 'lowest_entry'
    out.append(('lowest_not_seats', m, 'home "lowest_entry" belongs to a seats cup'))
    return out


# ---- reader twins: byte pokes of the compiled cup -----------------------------------------------------------------------------
def _fnv(b):
    h = 2166136261
    for x in b:
        h = ((h ^ x) * 16777619) & 0xFFFFFFFF
    return h


def _sect(b, name):
    for k in range(struct.unpack_from('>H', b, 14)[0]):
        t, off, ln = struct.unpack_from('>III', b, 32 + 12 * k)
        if struct.pack('>I', t).decode('latin-1') == name:
            return off, ln
    raise KeyError(name)


def _rehash(b):
    body = 32 + 12 * struct.unpack_from('>H', b, 14)[0]
    return bytes(b[:16]) + struct.pack('>I', _fnv(b[body:])) + bytes(b[20:])


def _roun(b, r, field, val):
    """ROUN row r (8 B: u16 ties, u8 legs, u8 home, u16 deci, u8 pairing, u8 pad) field set to val"""
    off, _ = _sect(b, 'ROUN')
    at = off + 8 * r + {'legs': 2, 'home': 3, 'pairing': 6}[field]
    b = bytearray(b)
    b[at] = val
    return _rehash(b)


def reader_twins(blob):
    """[(name, bytes, SwcStatus)]: each must be refused by the reader with that status (10 SWC_E_RESERVED, 11 SWC_E_RANGE). Rounds: R0..R6 = ROUN 0..6 (homes 6,6,6,6,6,7,3; R6 pairing PATHS 5)"""
    b = bytearray(blob)
    struct.pack_into('>H', b, 6, 5)
    return [('engine_min_5', _rehash(b), 10),                # home 6 / 7 and SEATS on a v5 header
            ('home_8', _roun(blob, 0, 'home', 8), 11),        # past SWC_HOME_LOWEST2
            ('lowest2_one_leg', _roun(blob, 0, 'home', 7), 11),
            ('lowest_two_legs', _roun(blob, 5, 'home', 6), 11),
            ('paths_not_neutral', _roun(blob, 6, 'home', 0), 11),
            ('paths_after_one_tie', _roun(blob, 2, 'pairing', 5), 11),   # R2: 8 ties after R1's 16
            ('paths_two_legs', _roun(blob, 6, 'legs', 2), 11)]


def main():
    cc = sys.argv[1]
    d = tempfile.mkdtemp(prefix='club-ci-bad.')
    fail = n = 0
    for name, spec, msg in spec_twins():
        f = os.path.join(d, name + '.json')
        json.dump(spec, open(f, 'w'), indent=1, ensure_ascii=False)
        r = subprocess.run([cc, 'validate', f], capture_output=True, text=True)
        n += 1
        if r.returncode == 0:
            print(f'FAIL (club-ci, should be refused): {name}')
            fail = 1
        elif msg not in r.stdout + r.stderr:
            print(f'FAIL (club-ci, message): {name}: expected: {msg}\n{(r.stdout + r.stderr).strip()}')
            fail = 1
    o = os.path.join(d, 'cup.swc')
    subprocess.check_call([cc, 'compile', CUP, '-o', o], stdout=subprocess.DEVNULL)
    blob = open(o, 'rb').read()
    if struct.unpack_from('>H', blob, 6)[0] != 6:
        print(f'FAIL (club-ci): the cup compiles to engine_min {struct.unpack_from(">H", blob, 6)[0]}, not 6')
        fail = 1
    if subprocess.run([cc, 'dump', o], capture_output=True).returncode:
        print('FAIL (club-ci): the compiled cup does not read back')
        fail = 1
    for name, bb, st in reader_twins(blob):
        f = os.path.join(d, name + '.swc')
        open(f, 'wb').write(bb)
        n += 1
        r = subprocess.run([cc, 'dump', f], capture_output=True, text=True)
        if r.returncode == 0 or f'(status {st})' not in r.stdout + r.stderr:
            print(f'FAIL (club-ci reader, should be refused with status {st}): {name}: {(r.stdout + r.stderr).strip()[-80:]}')
            fail = 1
    if not fail:
        print(f'club_ci_bad: {n} red twins refused (swcc messages + reader pokes); the cup compiles to engine_min 6 and reads back')
    return fail


if __name__ == '__main__':
    sys.exit(main())
