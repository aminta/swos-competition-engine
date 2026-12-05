#!/usr/bin/env python3
"""KOEN QFREAL (engine_min 10, MC 439 (A) / 440) reader checks on the compiled nt-qfreal spec: it compiles to engine_min 10 with the stage's
8 member rows (FIXED / QFPH, as nt-qfph) then 2 QFREAL rows (tie 1: home POR rank_hi 1, away ESP rank_hi 2; from = registry slot; league =
the QFPH rows' string). The packed bytes do not depend on qf_real.ref (qfreal_ref2.json: same bytes). Red twins (byte pokes, re-hashed, so
only the reader refuses), each refused by `swcc dump`: engine_min 9 / pos_mask 1 / sel 1 -> 10 SWC_E_RESERVED; tie 0 / tie 2 (past the
slots' ties) / side 3 / count 2 / both rows the same side / the same nation twice / R = a FIXED member / another league string / a QFREAL row
before a member row -> 11 SWC_E_RANGE. qfph.json (no qf_real) keeps engine_min 9 and its bytes."""
import os, struct, subprocess, sys, tempfile
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from club_ci_bad import _rehash, _sect  # noqa: E402
os.chdir(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
REG = 'tests/specs/nt-registry.json'


def comp(swcc, f, d, n):
    o = os.path.join(d, n)
    subprocess.run([swcc, 'compile', f, '-o', o, '--nt-registry', REG], check=True, capture_output=True)
    return open(o, 'rb').read()


def main(swcc):
    d = tempfile.mkdtemp(prefix='qfreal')
    b = comp(swcc, 'tests/specs/nt-qfreal/qfreal.json', d, 'qfreal.swc')
    bad = []
    if comp(swcc, 'tests/specs/nt-qfreal/qfreal_ref2.json', d, 'r2.swc') != b:
        bad.append('qf_real.ref changes the packed bytes')
    em = struct.unpack_from('>H', b, 6)[0]
    off, ln = _sect(b, 'KOEN')
    rows = [off + 12 * i for i in range(ln // 12)]
    kinds = [b[o + 2] for o in rows]
    if em != 10 or kinds != [3, 3, 3, 8, 3, 3, 3, 8, 9, 9]:
        bad.append(f'engine_min {em}, KOEN kinds {kinds} (want 10, [3, 3, 3, 8, 3, 3, 3, 8, 9, 9])')
    q = [o for o in rows if b[o + 2] == 9]
    qp = [o for o in rows if b[o + 2] == 8]
    slots = {'POR': 11, 'ESP': 6}
    for o, (code, side) in zip(q, (('POR', 1), ('ESP', 2))):
        got = (struct.unpack_from('>H', b, o + 4)[0], b[o + 8], b[o + 9], b[o + 10], b[o + 3], b[o + 11], b[o + 6:o + 8])
        if got != (slots[code], 1, side, 1, 0, 0, b[qp[0] + 6:qp[0] + 8]):
            bad.append(f'QFREAL row {b[o:o + 12].hex()} (want from {slots[code]} tie 1 side {side} count 1, league = the QFPH string)')
    r = subprocess.run([swcc, 'dump', os.path.join(d, 'qfreal.swc')], capture_output=True, text=True)
    if r.returncode:
        bad.append(f'the good spec: dump {r.returncode} {r.stderr[-200:]}')
    poke = lambda at, v: _rehash(bytearray(b[:at]) + bytes(v) + b[at + len(v):])
    o, o2, f0 = q[0], q[1], rows[0]
    swap = lambda: _rehash(bytearray(b[:rows[7]]) + b[rows[8]:rows[9]] + b[rows[7]:rows[8]] + b[rows[9]:])   # a QFREAL row before the last member
    for name, buf, want in (('engine_min_9', _rehash(bytearray(b[:6]) + struct.pack('>H', 9) + b[8:]), 10),
                            ('pos_mask_1', poke(o + 3, [1]), 10),
                            ('sel_1', poke(o + 11, [1]), 10),
                            ('tie_0', poke(o + 8, [0]), 11),
                            ('tie_2', poke(o + 8, [2]), 11),
                            ('side_3', poke(o + 9, [3]), 11),
                            ('count_2', poke(o + 10, [2]), 11),
                            ('same_side', poke(o2 + 9, [1]), 11),
                            ('same_nation', poke(o2 + 4, [0, 11]), 11),
                            ('r_is_member', poke(o + 4, [0, 0]), 11),
                            ('league_other', poke(o + 6, [0xFF, 0xFF]), 11),
                            ('before_member', swap(), 11)):
        p = os.path.join(d, name + '.swc')
        open(p, 'wb').write(buf)
        r = subprocess.run([swcc, 'dump', p], capture_output=True, text=True)
        if r.returncode == 0 or str(want) not in (r.stdout + r.stderr):
            bad.append(f'{name}: dump rc {r.returncode} {(r.stdout + r.stderr)[-160:]!r} (want status {want})')
    if struct.unpack_from('>H', comp(swcc, 'tests/specs/nt-qfph/qfph.json', d, 'qfph.swc'), 6)[0] != 9:
        bad.append('qfph.json (no qf_real): engine_min != 9')
    for x in bad:
        print('FAIL (qfreal):', x)
    if not bad:
        print('qfreal_bad: qfreal.json compiles to engine_min 10 (8 member rows, then 2 QFREAL rows) and reads back; ref not packed; 12 reader red twins refused; qfph.json stays 9')
    return not bad


if __name__ == '__main__':
    sys.exit(0 if main(sys.argv[1] if len(sys.argv) > 1 else 'build/swcc') else 1)
