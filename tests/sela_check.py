#!/usr/bin/env python3
"""nt-sela/arrays.json (MC 269 (a)): compiles; the target stage's KOEN rows are, in order, 2 FIXED with sel 0, 6 POS with sel 1 (count 2 each, a source stage each), 4 RESULT with sel 2
(count 2 each): ONE selector index per list, one row per source, 10 sources in 3 selectors, engine_min unchanged (no new row kind: the reader's bentr appends in row order).
The red twins (mixed kinds, a 9th selector, a count that is not the sum, ...) are nt-bad/nt_sela_*.json (mk_nt_sela.py), run by run_specs.sh."""
import os, struct, subprocess, sys, tempfile
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from club_ci_bad import _sect  # noqa: E402
os.chdir(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
REG = 'tests/specs/nt-registry.json'


def rows(swcc, spec):
    out = os.path.join(tempfile.mkdtemp(prefix='sela'), 'a.swc')
    subprocess.run([swcc, 'compile', spec, '-o', out, '--nt-registry', REG], check=True, capture_output=True)
    b = open(out, 'rb').read()
    off, ln = _sect(b, 'KOEN')
    r = [b[off + 12 * i:off + 12 * i + 12] for i in range(ln // 12)]
    last = struct.unpack_from('>H', r[-1], 0)[0]
    return struct.unpack_from('>H', b, 6)[0], [(x[2], x[11] & 15, x[10]) for x in r if struct.unpack_from('>H', x, 0)[0] == last]


def main(swcc):
    bad = []
    em, got = rows(swcc, 'tests/specs/nt-sela/arrays.json')
    want = [(3, 0, 1)] * 2 + [(0, 1, 2)] * 6 + [(4, 2, 2)] * 4        # (kind, sel, count): FIXED = SWC_KOEN_FIXED 3 / POS 0 / RESULT 4
    if got != want:
        bad.append(f'rows (kind, sel, count) {got} != {want}')
    if len({s for _, s, _ in got}) != 3:
        bad.append('not 3 selector indexes')
    for x in bad:
        print('FAIL (sela):', x)
    if not bad:
        print('sela_check: 12 KOEN rows = 2 FIXED sel 0 + 6 POS sel 1 + 4 RESULT sel 2 (10 sources in 3 selectors), engine_min %d' % em)
    return not bad


if __name__ == '__main__':
    sys.exit(0 if main(sys.argv[1]) else 1)
