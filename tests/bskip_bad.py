#!/usr/bin/env python3
"""KOEN BEST skip (BSKIP, engine_min 7) reader checks on the compiled nt-bskip spec: it compiles to engine_min 7 with rank_hi 1 on the
second BEST row and 0 on the first; red twins (byte pokes, re-hashed, so only the reader refuses), each refused by `swcc dump`: engine_min 6
with rank_hi 1 -> 10 SWC_E_RESERVED; rank_hi + count > 64 -> 11 SWC_E_RANGE. nt-rk (no skip) still compiles to engine_min 3 (byte-identical)."""
import os, struct, subprocess, sys, tempfile
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from club_ci_bad import _rehash, _sect  # noqa: E402
os.chdir(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
REG = 'tests/specs/nt-registry.json'


def main(swcc):
    d = tempfile.mkdtemp(prefix='bskip')
    out = os.path.join(d, 'skip.swc')
    subprocess.run([swcc, 'compile', 'tests/specs/nt-bskip/skip.json', '-o', out, '--nt-registry', REG], check=True, capture_output=True)
    b = open(out, 'rb').read()
    bad = []
    em = struct.unpack_from('>H', b, 6)[0]
    off, ln = _sect(b, 'KOEN')
    best = [off + 12 * i for i in range(ln // 12) if b[off + 12 * i + 2] == 2]
    if em != 7 or [b[o + 9] for o in best] != [0, 1]:
        bad.append(f'engine_min {em}, BEST rank_hi {[b[o + 9] for o in best]} (want 7, [0, 1])')
    r = subprocess.run([swcc, 'dump', out], capture_output=True, text=True)
    if r.returncode:
        bad.append(f'the good spec: dump {r.returncode} {r.stderr[-200:]}')
    for name, buf, want in (('engine_min_6', _rehash(bytearray(b[:6]) + struct.pack('>H', 6) + b[8:]), 10),
                            ('skip_64', _rehash(bytearray(b[:best[1] + 9]) + bytes([64]) + b[best[1] + 10:]), 11)):
        p = os.path.join(d, name + '.swc')
        open(p, 'wb').write(buf)
        r = subprocess.run([swcc, 'dump', p], capture_output=True, text=True)
        if r.returncode == 0 or str(want) not in (r.stdout + r.stderr):
            bad.append(f'{name}: dump rc {r.returncode} {(r.stdout + r.stderr)[-160:]!r} (want status {want})')
    rk = os.path.join(d, 'rk.swc')
    subprocess.run([swcc, 'compile', 'tests/specs/nt-ok/nt-rk.json', '-o', rk, '--nt-registry', REG], check=True, capture_output=True)
    if struct.unpack_from('>H', open(rk, 'rb').read(), 6)[0] != 3:
        bad.append('nt-rk (no skip): engine_min != 3')
    for x in bad:
        print('FAIL (bskip):', x)
    if not bad:
        print('bskip_bad: skip.json compiles to engine_min 7 (BEST rank_hi 0 / 1) and reads back; 2 reader red twins refused; nt-rk stays engine_min 3')
    return not bad


if __name__ == '__main__':
    sys.exit(0 if main(sys.argv[1]) else 1)
