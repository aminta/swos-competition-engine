#!/usr/bin/env python3
"""COMP flag SWC_CF_PROVISIONAL 0x20 (spec "provisional", WCQ 2030 row 55, MC 169 / 171): nt-groups.json compiled as it is, with
"provisional": false, and with "provisional": true on its first competition. false = the same bytes as absent; true = the same bytes but
that comp's flags byte | 0x20 (and the header hash); the reader (`swcc dump`) reads all three. A non-boolean is refused by name."""
import json, os, struct, subprocess, sys, tempfile
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from club_ci_bad import _rehash, _sect  # noqa: E402
os.chdir(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
SWCC, REG, SPEC = sys.argv[1], 'tests/specs/nt-registry.json', 'tests/specs/nt-ok/nt-groups.json'
COMP_ROW, FLAGS_AT, PROV = 28, 27, 0x20


def build(spec, d, name):
    j, o = os.path.join(d, name + '.json'), os.path.join(d, name + '.swc')
    json.dump(spec, open(j, 'w'))
    r = subprocess.run([SWCC, 'compile', j, '-o', o, '--nt-registry', REG], capture_output=True, text=True)
    if r.returncode:
        return None, r.stderr
    subprocess.run([SWCC, 'dump', o], check=True, capture_output=True)
    return open(o, 'rb').read(), ''


def main():
    d = tempfile.mkdtemp(prefix='swcprov')
    base = json.load(open(SPEC))
    a, err = build(base, d, 'absent')
    assert a, err
    s = json.loads(json.dumps(base)); s['competitions'][0]['provisional'] = False
    f, err = build(s, d, 'false')
    assert f == a, 'provisional false must compile to the same bytes as absent'
    s['competitions'][0]['provisional'] = True
    t, err = build(s, d, 'true')
    assert t, err
    off, ln = _sect(t, 'COMP')
    assert ln % COMP_ROW == 0, ln
    exp = bytearray(a)
    exp[off + FLAGS_AT] |= PROV
    assert t == _rehash(exp), 'provisional true must differ from absent by comp 0 flags | 0x20 (+ the hash) only'
    assert all(not t[off + COMP_ROW * i + FLAGS_AT] & PROV for i in range(1, ln // COMP_ROW)), 'only the marked comp'
    s['competitions'][0]['provisional'] = 'yes'
    bad, err = build(s, d, 'bad')
    assert bad is None and "'provisional' must be a boolean" in err, err
    print(f'PASS: provisional: absent == false (same bytes); true = comp 0 flags | 0x20 only, read back; a string refused')


main()
