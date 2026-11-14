/* S4 (b) 5: a split through the compiled spec -- the Mod's pack -> swc/1.9 JSON -> swcc -> .SWC -> sr_split_from_swc
 * -> sr_split_entry -- against the Mod's split.py entry() (the oracle stream of tests/rules/s4split.py, its first line
 * the Mod's split.CALLBACKS: "count name ..."). Each division's .SWC is DIR/<k>.swc, k its entry's order. The spec
 * built must be the one split.py's input gives (field for field), and its entry the same bytes.
 *   s4swc <oracle file> <dir>                                                                                     */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sr_swc.h"
static sr_split_spec S, O;
static sr_split_work W;
static uint8_t want[1 << 14], got[1 << 14], tab[SR_SPLIT_N * SR_SPLIT_N];
static FILE *f;
static int bad;
static int num(void) { int v; if (fscanf(f, "%d", &v) != 1) { bad = 1; return 0; } return v; }

static int read_one(int32_t *ntable, int32_t *len)     /* (tests/rules/s4split.c's reader) */
{
    memset(&S, 0, sizeof S);
    S.world = (uint8_t)num(); S.file = (uint8_t)num(); S.div = (uint8_t)num(); S.n = (uint8_t)num();
    S.games = (uint8_t)num(); S.nstages = (uint8_t)num(); S.nweeks = (uint8_t)num();
    for (int i = 0; i < S.nweeks; i++) S.weeks[i] = (uint8_t)num();
    *ntable = num();
    for (int i = 0; i < 2 * *ntable; i++) tab[i] = (uint8_t)num();
    int fd = 0, fp = 0;
    for (int k = 0; k < S.nstages; k++) {
        sr_split_stage *st = &S.st[k];
        st->fixtures = (uint8_t)num(); st->after = (uint8_t)num(); st->reset = (uint8_t)num(); st->keep = (uint8_t)num();
        st->home = (uint8_t)num(); st->cb = (uint8_t)num(); st->table = (uint8_t)num(); st->annual = (uint8_t)num();
        st->wins = (uint8_t)num();
        if (st->fixtures) {
            num(); num();
            const int nm = num();
            st->has_mem = nm > 0;
            for (int c = 0; c < nm; c++) st->mem[c] = (uint8_t)num();
            st->nfdays = (uint8_t)num(); st->fday0 = (uint16_t)fd;
            for (int d = 0; d < st->nfdays; d++) {
                const int np = num();
                S.fcount[fd++] = (uint8_t)np;
                for (int x = 0; x < 2 * np; x++) S.fpair[fp++] = (uint8_t)num();
            }
        } else {
            st->ngroups = (uint8_t)num();
            for (int g = 0; g < st->ngroups; g++) st->groups[g] = (uint8_t)num();
            for (int g = 0; g < st->ngroups; g++) st->rounds[g] = (uint8_t)num();
            for (int g = 0; g < st->ngroups; g++) st->points[g] = (uint8_t)num();
            const int np = num();
            st->has_perm = np > 0;
            for (int c = 0; c < np; c++) st->perm[c] = (uint8_t)num();
            num();
        }
    }
    S.nfpairs = (uint16_t)(fp / 2);
    *len = num();
    for (int i = 0; i < *len; i++) want[i] = (uint8_t)num();
    return !bad;
}

static const char *field(void)                  /* the first field of O that differs from S */
{
#define F(x) if (memcmp(&O.x, &S.x, sizeof S.x)) return #x;
    F(world) F(file) F(div) F(n) F(games) F(nstages) F(nweeks) F(weeks) F(nfpairs) F(fcount) F(fpair)
    for (int k = 0; k < SR_SPLIT_STAGES; k++) { F(st[k]) }
    return "?";
#undef F
}

int main(int argc, char **argv)
{
    static char names[64][40];
    static const char *rt[64];
    static uint8_t bin[1 << 20], mem[1 << 20];
    char path[1024];
    if (argc < 3 || !(f = fopen(argv[1], "r"))) { printf("FAIL: s4swc: usage s4swc <oracle file> <dir>\n"); return 1; }
    int nr = num();
    if (bad || nr < 0 || nr > 64) {
        printf("FAIL: s4swc: the oracle's first line is not \"count name ...\" (0..64 routines: the world's, in "
               "registration order)\n");
        return 1;
    }
    for (int i = 0; i < nr; i++) { if (fscanf(f, "%39s", names[i]) != 1) bad = 1; rt[i] = names[i]; }
    int n = num(), fails = 0, groups = 0, fixtures = 0, weeks = 0, annual = 0, ctl = 0, nctl = 0;
    for (int e = 0; e < n; e++) {
        int32_t nt, len;
        if (!read_one(&nt, &len)) { printf("FAIL: s4swc: oracle entry %d unreadable\n", e); return 1; }
        snprintf(path, sizeof path, "%s/%d.swc", argv[2], e);
        FILE *b = fopen(path, "rb");
        if (!b) { if (fails++ < 10) printf("FAIL: %s: missing\n", path); continue; }
        const uint32_t blen = (uint32_t)fread(bin, 1, sizeof bin, b);
        fclose(b);
        SwcSpec s;
        SwcArena a;
        swc_init(&a, mem, sizeof mem);
        const SwcStatus st = swc_spec_open(&s, bin, blen, &a);
        if (st != SWC_OK || a.used > s.h.arena) {
            if (fails++ < 10) printf("FAIL: %s: status %d, arena %u of %u\n", path, (int)st, (unsigned)a.used, (unsigned)s.h.arena);
            continue;
        }
        if (sr_split_from_swc(&s, 0, S.div, rt, nr, &O) || memcmp(&O, &S, sizeof S)) {
            if (fails++ < 10) printf("FAIL: %s (file %u div %u): the spec built differs from split.py's input (%s)\n",
                                     path, S.file, S.div, field());
            continue;
        }
        const int32_t r = sr_split_entry(&O, tab, nt, &W, got, (int32_t)sizeof got);
        if (r != len || memcmp(got, want, (size_t)len)) {
            if (fails++ < 10) printf("FAIL: %s: entry length %d want %d, or bytes differ\n", path, (int)r, (int)len);
            continue;
        }
        int hasfx = 0, hasg = 0, hasan = 0;
        for (int k = 0; k < O.nstages; k++) { hasfx |= O.st[k].fixtures; hasg |= !O.st[k].fixtures; hasan |= O.st[k].annual; }
        groups += hasg; fixtures += hasfx; weeks += O.nweeks > 0; annual += hasan;
        if (nr > 1 && O.nstages && O.st[0].cb) {    /* control: another host's routine order changes the spec */
            const int x = O.st[0].cb - 1, y = (x + 1) % nr;
            const char *sw = rt[x]; rt[x] = rt[y]; rt[y] = sw;
            nctl++;
            ctl += !sr_split_from_swc(&s, 0, S.div, rt, nr, &O) && !memcmp(&O, &S, sizeof S);
            sw = rt[x]; rt[x] = rt[y]; rt[y] = sw;
        }
    }
    if (ctl) { printf("FAIL: s4swc: %d routine-order control(s) not seen\n", ctl); fails++; }
    if (!n) { printf("SKIP: S4 splits through swc/1.9 .SWC: no split in %s\n", argv[1]); return 0; }
    printf("%s: S4 splits through swc/1.9 .SWC, %d of %d divisions of %s: spec and SP_TAB entry split.py's (%d with "
           "group stages, %d with fixture lists, %d with weeks, %d with an annual table); %d routine controls seen; "
           "%d failure(s)\n", fails ? "FAIL" : "PASS", n - fails, n, argv[1], groups, fixtures, weeks, annual, nctl, fails);
    return fails != 0;
}
