#!/usr/bin/env python3
"""KOEN QFPH (engine_min 9, MC 386 / 388) reader checks on the compiled nt-qfph spec: it compiles to engine_min 9 with the stage's 8
members as KOEN rows in group order (FIXED from = registry slot rank_lo = order; QFPH league = 0x8000 | "nt.unl/nt.unl.ko:qf", rank_lo
= tie 1, rank_hi 1 winner / 2 loser, count 1). Red twins (byte pokes, re-hashed, so only the reader refuses), each refused by `swcc dump`:
engine_min 8 / from 1 / pos_mask 1 / sel 1 -> 10 SWC_E_RESERVED; tie 0 / tie 9 / take 3 / count 2 / the string with no ':' / the same
(tie, take) twice / a member row of another kind -> 11 SWC_E_RANGE. nt-fixed-groups (codes only) keeps its
engine_min and bytes."""
import os, struct, subprocess, sys, tempfile
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from club_ci_bad import _rehash, _sect  # noqa: E402
os.chdir(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
REG = 'tests/specs/nt-registry.json'


def main(swcc):
    d = tempfile.mkdtemp(prefix='qfph')
    out = os.path.join(d, 'qfph.swc')
    subprocess.run([swcc, 'compile', 'tests/specs/nt-qfph/qfph.json', '-o', out, '--nt-registry', REG], check=True, capture_output=True)
    b = open(out, 'rb').read()
    bad = []
    em = struct.unpack_from('>H', b, 6)[0]
    off, ln = _sect(b, 'KOEN')
    rows = [off + 12 * i for i in range(ln // 12)]
    kinds = [b[o + 2] for o in rows]
    if em != 9 or kinds != [3, 3, 3, 8, 3, 3, 3, 8]:
        bad.append(f'engine_min {em}, KOEN kinds {kinds} (want 9, [3, 3, 3, 8, 3, 3, 3, 8])')
    so, sl = _sect(b, 'STRS')
    q = [o for o in rows if b[o + 2] == 8]
    for o, take in zip(q, (1, 2)):
        lg = struct.unpack_from('>H', b, o + 6)[0]
        s = b[so + (lg & 0x7FFF):so + sl].split(b'\0')[0]
        if not lg & 0x8000 or s != b'nt.unl/nt.unl.ko:qf' or (b[o + 8], b[o + 9], b[o + 10], b[o + 3], b[o + 11]) != (1, take, 1, 0, 0):
            bad.append(f'QFPH row {b[o:o + 12].hex()} {s!r} (want tie 1 take {take} count 1, "nt.unl/nt.unl.ko:qf")')
    if [b[o + 8] for o in rows if b[o + 2] == 3] != [1, 2, 3, 5, 6, 7]:
        bad.append('FIXED rows: rank_lo != the member order 1 2 3 5 6 7')
    r = subprocess.run([swcc, 'dump', out], capture_output=True, text=True)
    if r.returncode:
        bad.append(f'the good spec: dump {r.returncode} {r.stderr[-200:]}')
    poke = lambda at, v: _rehash(bytearray(b[:at]) + bytes(v) + b[at + len(v):])
    o, o2, f0 = q[0], q[1], rows[0]
    lg = struct.unpack_from('>H', b, o + 6)[0] & 0x7FFF
    colon = so + lg + b[so + lg:so + sl].index(b':')
    for name, buf, want in (('engine_min_8', _rehash(bytearray(b[:6]) + struct.pack('>H', 8) + b[8:]), 10),
                            ('from_1', poke(o + 4, [0, 1]), 10),
                            ('pos_mask_1', poke(o + 3, [1]), 10),
                            ('sel_1', poke(o + 11, [1]), 10),
                            ('tie_0', poke(o + 8, [0]), 11),
                            ('tie_9', poke(o + 8, [9]), 11),
                            ('take_3', poke(o + 9, [3]), 11),
                            ('count_2', poke(o + 10, [2]), 11),
                            ('no_colon', poke(colon, [ord('_')]), 11),
                            ('dup_tie_take', poke(o2 + 9, [1]), 11),
                            ('member_kind_win', poke(f0 + 2, [5]), 11)):
        p = os.path.join(d, name + '.swc')
        open(p, 'wb').write(buf)
        r = subprocess.run([swcc, 'dump', p], capture_output=True, text=True)
        if r.returncode == 0 or str(want) not in (r.stdout + r.stderr):
            bad.append(f'{name}: dump rc {r.returncode} {(r.stdout + r.stderr)[-160:]!r} (want status {want})')
    fg = os.path.join(d, 'fg.swc')
    subprocess.run([swcc, 'compile', 'tests/specs/nt-ok/nt-fixed-groups.json', '-o', fg, '--nt-registry', REG], check=True, capture_output=True)
    if struct.unpack_from('>H', open(fg, 'rb').read(), 6)[0] >= 9:
        bad.append('nt-fixed-groups (codes only): engine_min >= 9')
    for x in bad:
        print('FAIL (qfph):', x)
    if not bad:
        print('qfph_bad: qfph.json compiles to engine_min 9 (8 member rows, 2 QFPH) and reads back; 11 reader red twins refused; nt-fixed-groups below 9')
    return not bad


if __name__ == '__main__':
    sys.exit(0 if main(sys.argv[1] if len(sys.argv) > 1 else 'build/swcc') else 1)
