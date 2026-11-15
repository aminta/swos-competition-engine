#!/bin/sh
# One check line that can fail (MC 15/11): run CMD, keep its stdout + stderr, and print the LAST line starting with
# PATTERN (with PATTERN replaced by LABEL when LABEL is not empty). FAIL - exit 1 - when CMD exits non-zero OR no
# such line was printed: a missing result line is a failure, never a silent gap (a grep mid-pipeline hid the blob
# runner's "smw stream" line until 15/11).
#   sh tests/market/expect.sh PATTERN LABEL CMD [ARGS...]
#   sh tests/market/expect.sh --selftest      (a missing line, a failing command, a good line: FAIL, FAIL, ok)
if [ "${1:-}" = --selftest ]; then
    me=$0
    sh "$me" 'expect ok:' '' sh -c 'echo "expect ok: yes"' >/dev/null 2>&1 || { echo "expect.sh selftest: a good line failed"; exit 1; }
    sh "$me" 'expect ok:' '' sh -c 'echo "something else"' >/dev/null 2>&1 && { echo "expect.sh selftest: a missing line passed"; exit 1; }
    sh "$me" 'expect ok:' '' sh -c 'echo "expect ok: yes"; exit 3' >/dev/null 2>&1 && { echo "expect.sh selftest: a failing command passed"; exit 1; }
    echo "expect.sh selftest: a missing line and a failing command FAIL, a good line passes"
    exit 0
fi
[ $# -ge 3 ] || { echo "usage: expect.sh PATTERN LABEL CMD [ARGS...]"; exit 2; }
pat=$1
label=$2
shift 2
log=$(mktemp "${TMPDIR:-/tmp}/expect.XXXXXX")
"$@" >"$log" 2>&1
rc=$?
line=$(awk -v p="$pat" 'index($0, p) == 1 { l = $0 } END { print l }' "$log")   # (empty = none: checked below)
if [ $rc -ne 0 ] || [ -z "$line" ]; then
    echo "FAIL ${label:-$pat} (exit $rc$( [ -z "$line" ] && printf ', no line starting with "%s"' "$pat" )); its last lines:"
    tail -n 8 "$log" | sed 's/^/    /'
    rm -f "$log"
    exit 1
fi
rm -f "$log"
if [ -n "$label" ]; then
    printf '%s%s\n' "$label" "${line#"$pat"}"
else
    printf '%s\n' "$line"
fi
