#!/usr/bin/env python3
"""KODR RBYE (GAP-7, engine_min 6) reader red twins: byte pokes of the compiled nt-rbye specs (re-hashed, so only the reader refuses),
each refused by `swcc dump` with its status (10 SWC_E_RESERVED, 11 SWC_E_RANGE); the specs themselves compile to engine_min 6 and read back."""
import os, struct, subprocess, sys, tempfile
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from club_ci_bad import _rehash, _sect  # noqa: E402
os.chdir(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
REG = 'tests/specs/nt-registry.json'


def rows(b, name):
    off, ln = _sect(b, name)
    return [off + 12 * i for i in range(ln // 12)]


def rbye(b):
    return [o for o in rows(b, 'KODR') if b[o + 2] == 7][0]


def poke(b, at, fmt, v):
    b = bytearray(b)
    struct.pack_into(fmt, b, at, v)
    return _rehash(b)


def twins(fx, pa):
    r, rp = rbye(fx), rbye(pa)
    kb = [o for o in rows(fx, 'KOEN') if fx[o + 8] == 3][0]            # the KOEN RESULT rank_lo 3 row (the byes selector)
    ro, _ = _sect(fx, 'ROUN')
    return [('engine_min_5', poke(fx, 6, '>H', 5), 10),
            ('idx_bit1', poke(fx, r + 3, 'B', 2), 10),
            ('a_high', poke(fx, r + 4, '>H', 0x1FF), 10),
            ('d_set', poke(fx, r + 10, '>H', 1), 10),
            ('a_zero', poke(fx, r + 4, '>H', 0), 11),
            ('b_zero', poke(fx, r + 6, '>H', 0), 11),
            ('b_three', poke(fx, r + 6, '>H', 3), 11),             # 2 x 2 ties + 3 != the stage's 6 teams
            ('c_two', poke(fx, r + 8, '>H', 2), 11),
            ('later_round', poke(fx, r, '>H', 1), 11),             # ROUN 1 = the final stage's round 0: 2 x 2 ties + 2 != its 4 teams
            ('paths_flag_fixed_round', poke(fx, r + 3, 'B', 1), 11),
            ('fixed_flag_paths_round', poke(pa, rp + 3, 'B', 0), 11),
            ('paths_two_legs', poke(pa, ro + 2, 'B', 2), 11),
            ('byes_count', poke(fx, kb + 10, 'B', 3), 11),
            ('byes_no_rbye', poke(fx, r + 2, 'B', 4), 11),          # the RBYE row made THIRD: the byes selector finds no RBYE (KOEN is checked first)
            ('byes_league', poke(fx, kb + 6, '>H', 0), 10)]


def main():
    cc = sys.argv[1]
    d = tempfile.mkdtemp(prefix='rbye-bad.')
    bl = {}
    fail = 0
    for k in ('fixed', 'paths'):
        o = os.path.join(d, k + '.swc')
        subprocess.check_call([cc, 'compile', 'tests/specs/nt-rbye/%s.json' % k, '-o', o, '--nt-registry', REG], stdout=subprocess.DEVNULL)
        bl[k] = open(o, 'rb').read()
        if struct.unpack_from('>H', bl[k], 6)[0] != 6 or subprocess.run([cc, 'dump', o], capture_output=True).returncode:
            print(f'FAIL (rbye): {k} does not compile to engine_min 6 / read back')
            fail = 1
    tw = twins(bl['fixed'], bl['paths'])
    for name, bb, st in tw:
        f = os.path.join(d, name + '.swc')
        open(f, 'wb').write(bb)
        r = subprocess.run([cc, 'dump', f], capture_output=True, text=True)
        if r.returncode == 0 or f'(status {st})' not in r.stdout + r.stderr:
            print(f'FAIL (rbye reader, should be refused with status {st}): {name}: {(r.stdout + r.stderr).strip()[-80:]}')
            fail = 1
    if not fail:
        print(f'rbye_bad: {len(tw)} reader red twins refused; fixed / paths compile to engine_min 6 and read back')
    return fail


if __name__ == '__main__':
    sys.exit(main())
