/* S4: sr_split_entry against the Mod's split.py entry() on every split of a career world (tests/rules/s4split.py
 * writes each division's spec, the game's pair table and split.py's SP_TAB entry; this compiles the same spec and
 * compares the bytes). Controls: the entry with a stage's home rule changed, one fixture swapped -- each must differ.
 *   s4split <oracle file>
 *   s4split --orient <orient file>   (split.py's _orient(m, _round_robin(m)) alone, one line a size:
 *                                     m rounds pairs-a-round home away ...; "m -1 0" = refused, see SR_SPLIT_FIRST) */
#include <stdio.h>
#include <string.h>
#include "swosrules.h"
static sr_split_spec S;
static sr_split_work W;
static uint8_t want[1 << 14], got[1 << 14], tab[SR_SPLIT_N * SR_SPLIT_N];
static FILE *f;
static int bad;
static int num(void) { int v; if (fscanf(f, "%d", &v) != 1) { bad = 1; return 0; } return v; }

static int read_one(int32_t *ntable, int32_t *len)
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

static int orient_check(const char *file)
{
    static uint8_t day[SR_SPLIT_N][SR_SPLIT_N / 2][3];
    int m = 0, nr, per, fails = 0, sizes = 0, refused = 0;
    if (!(f = fopen(file, "r"))) { printf("FAIL: s4split: no orient file\n"); return 1; }
    while (fscanf(f, "%d %d %d", &m, &nr, &per) == 3) {
        int32_t npr = 0;
        const int32_t r = sr_split_orient(m, &W, day, &npr);
        int ok = r == nr && (r < 0 || npr == per);
        for (int q = 0; q < nr; q++)
            for (int x = 0; x < per; x++) {
                const int a = num(), b = num();
                ok &= r >= 0 && day[q][x][0] == a && day[q][x][1] == b;
            }
        if (!ok && fails++ < 5) printf("FAIL: _orient of %d clubs: %d rounds (want %d), or a pair differs\n", m, (int)r, nr);
        sizes++; refused += nr < 0;
    }
    printf("%s: S4 _orient, %d sizes (%d refused), every pair and side split.py's; %d failure(s)\n",
           fails || bad || !sizes ? "FAIL" : "PASS", sizes, refused, fails);
    return fails || bad || !sizes;
}

int main(int argc, char **argv)
{
    if (argc == 3 && !strcmp(argv[1], "--orient")) return orient_check(argv[2]);
    if (argc < 2 || !(f = fopen(argv[1], "r"))) { printf("FAIL: s4split: no oracle file\n"); return 1; }
    int n = num(), fails = 0, groups = 0, fixtures = 0, ctl = 0, nctl = 0;
    for (int e = 0; e < n; e++) {
        int32_t nt, len;
        if (!read_one(&nt, &len)) { printf("FAIL: s4split: oracle entry %d unreadable\n", e); return 1; }
        const int32_t r = sr_split_entry(&S, tab, nt, &W, got, (int32_t)sizeof got);
        int at = -1;
        if (r == len) for (int i = 0; i < len && at < 0; i++) if (got[i] != want[i]) at = i;
        if (r != len || at >= 0) {
            if (fails++ < 10) printf("FAIL: file %u div %u (%u clubs): length %d want %d, first difference at byte %d (%u, want %u)\n",
                                     S.file, S.div, S.n, (int)r, (int)len, at, at >= 0 ? got[at] : 0, at >= 0 ? want[at] : 0);
            continue;
        }
        int hasfx = 0, hasg = 0;
        for (int k = 0; k < S.nstages; k++) { hasfx |= S.st[k].fixtures; hasg |= !S.st[k].fixtures; }
        groups += hasg; fixtures += hasfx;
        for (int k = 0; k < S.nstages; k++) {      /* controls: a changed spec must change the entry */
            sr_split_stage *st = &S.st[k];
            if (st->fixtures && S.fcount[st->fday0] >= 2) {
                uint8_t *pr = &S.fpair[0];
                int pi = 0;
                for (int d = 0; d < st->fday0; d++) pi += S.fcount[d];
                pr = &S.fpair[2 * pi];
                uint8_t t = pr[0]; pr[0] = pr[1]; pr[1] = t;
                nctl++;
                ctl += sr_split_entry(&S, tab, nt, &W, got, (int32_t)sizeof got) == len && !memcmp(got, want, (size_t)len);
                break;
            }
            if (!st->fixtures && st->ngroups >= 1 && st->rounds[0] == 1) {
                st->home = (uint8_t)(st->home != SR_SPLIT_SEEDED ? SR_SPLIT_SEEDED : SR_SPLIT_BALANCE);   /* (not reverse1 <-> balance:
                                                   the same matrix after one meeting) */
                nctl++;
                ctl += sr_split_entry(&S, tab, nt, &W, got, (int32_t)sizeof got) == len && !memcmp(got, want, (size_t)len);
                break;
            }
        }
    }
    if (ctl) { printf("FAIL: s4split: %d control(s) not seen\n", ctl); fails++; }
    printf("%s: S4 splits, %d SP_TAB entries of %s byte for byte split.py's (%d with group stages, %d with fixture "
           "lists); %d controls seen; %d failure(s)\n", fails ? "FAIL" : "PASS", n - fails, argv[1], groups, fixtures, nctl, fails);
    return fails != 0;
}
