#!/usr/bin/env python3
"""Stored KOEN RANK EXCL (POF, engine_min 8, MC 236 / 240) reader checks on the compiled nt-pof spec: it compiles to engine_min 8 with ONE
RANK row whose league has bit 15 (0x8000 | the "<spec>/<comp>" string), pos_mask = add -2, sel EXCL bits 1-2, window 1-54, count 2. Red
twins (byte pokes, re-hashed, so only the reader refuses), each refused by `swcc dump`: engine_min 7 -> 10 SWC_E_RESERVED; the FILL bit
-> 10; add +2 / rank_hi 55 / count > the window / `from` a knockout stage / the string with no '/' -> 11 SWC_E_RANGE. nt-po (interim
RANK EXCL) still compiles to engine_min 4 (byte-identical)."""
import os, struct, subprocess, sys, tempfile
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from club_ci_bad import _rehash, _sect  # noqa: E402
os.chdir(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
REG = 'tests/specs/nt-registry.json'


def main(swcc):
    d = tempfile.mkdtemp(prefix='pof')
    out = os.path.join(d, 'pof.swc')
    subprocess.run([swcc, 'compile', 'tests/specs/nt-pof/pof.json', '-o', out, '--nt-registry', REG], check=True, capture_output=True)
    b = open(out, 'rb').read()
    bad = []
    em = struct.unpack_from('>H', b, 6)[0]
    off, ln = _sect(b, 'KOEN')
    rows = [off + 12 * i for i in range(ln // 12)]
    pof = [o for o in rows if b[o + 2] == 1 and struct.unpack_from('>H', b, o + 6)[0] & 0x8000 and b[o + 11] > 7]
    if em != 8 or len(pof) != 1:
        bad.append(f'engine_min {em}, stored RANK EXCL rows {len(pof)} (want 8, 1)')
        pof = pof or [rows[-1]]
    o = pof[0]
    if (b[o + 3], b[o + 8], b[o + 9], b[o + 10], b[o + 11]) != (0xFE, 1, 54, 2, 1 | 3 << 4):
        bad.append(f'row {b[o:o + 12].hex()} (want add -2, 1-54, count 2, sel 1 | EXCL 1-2)')
    r = subprocess.run([swcc, 'dump', out], capture_output=True, text=True)
    if r.returncode:
        bad.append(f'the good spec: dump {r.returncode} {r.stderr[-200:]}')
    poke = lambda at, v: _rehash(bytearray(b[:at]) + bytes(v) + b[at + len(v):])
    lg = struct.unpack_from('>H', b, o + 6)[0] & 0x7FFF
    so, sl = _sect(b, 'STRS')
    slash = so + lg + b[so + lg:so + sl].index(b'/')
    nongroups = 2                                                     # nt.ko:qf (a knockout stage; the dump's stage order)
    for name, buf, want in (('engine_min_7', _rehash(bytearray(b[:6]) + struct.pack('>H', 7) + b[8:]), 10),
                            ('fill_bit', poke(o + 11, [b[o + 11] | 8]), 10),
                            ('add_plus2', poke(o + 3, [2]), 11),
                            ('rank_hi_55', poke(o + 9, [55]), 11),
                            ('count_past_window', poke(o + 8, [54]), 11),
                            ('from_not_groups', poke(o + 4, list(struct.pack('>H', nongroups))), 11),
                            ('no_slash', poke(slash, [ord('_')]), 11)):
        p = os.path.join(d, name + '.swc')
        open(p, 'wb').write(buf)
        r = subprocess.run([swcc, 'dump', p], capture_output=True, text=True)
        if r.returncode == 0 or str(want) not in (r.stdout + r.stderr):
            bad.append(f'{name}: dump rc {r.returncode} {(r.stdout + r.stderr)[-160:]!r} (want status {want})')
    po = os.path.join(d, 'po.swc')
    subprocess.run([swcc, 'compile', 'tests/specs/nt-ok/nt-po.json', '-o', po, '--nt-registry', REG], check=True, capture_output=True)
    if struct.unpack_from('>H', open(po, 'rb').read(), 6)[0] != 4:
        bad.append('nt-po (interim RANK EXCL): engine_min != 4')
    for x in bad:
        print('FAIL (pof):', x)
    if not bad:
        print('pof_bad: pof.json compiles to engine_min 8 (one stored RANK EXCL row) and reads back; 7 reader red twins refused; nt-po stays engine_min 4')
    return not bad


if __name__ == '__main__':
    sys.exit(0 if main(sys.argv[1]) else 1)
