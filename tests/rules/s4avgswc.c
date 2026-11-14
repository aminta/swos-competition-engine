/* S4 (b) 5: the promedio through the compiled spec -- the Mod's pack -> swc/1.9 average_table -> swcc -> .SWC ->
 * sr_average_from_swc -- against the Mod: its kind-7 play-off bytes (gplay.compile_spec: 7 0 0 matches loser_div 0;
 * loser_div = the target's place among the country's leagues, spec order) and its history (mkseason promedio ->
 * GP_PROM_TAB: global = the team file's base + the club's ordinal, points y-2, matches y-2, points y-1, matches y-1).
 *   s4avgswc <dir> <oracle lines: "<k>.swc base b0..b5 nrows (glob p2 m2 p1 m1)...">                              */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sr_swc.h"

int main(int argc, char **argv)
{
    static uint8_t bin[1 << 20], mem[1 << 20];
    static sr_swc_average A;
    char name[256], path[1024];
    int lines = 0, fails = 0, rows = 0;
    FILE *f = argc > 2 ? fopen(argv[2], "r") : NULL;
    if (!f) { printf("FAIL: s4avgswc: usage s4avgswc <dir> <oracle>\n"); return 1; }
    while (fscanf(f, "%255s", name) == 1) {
        int base, b[6], nr, ok = 1;
        if (fscanf(f, "%d %d %d %d %d %d %d %d", &base, &b[0], &b[1], &b[2], &b[3], &b[4], &b[5], &nr) != 8) {
            printf("FAIL: s4avgswc: oracle line %d unreadable\n", lines + 1);
            return 1;
        }
        lines++;
        snprintf(path, sizeof path, "%s/%s", argv[1], name);
        FILE *bf = fopen(path, "rb");
        if (!bf) { printf("FAIL: %s missing\n", path); fails++; continue; }
        const uint32_t len = (uint32_t)fread(bin, 1, sizeof bin, bf);
        fclose(bf);
        SwcSpec s;
        SwcArena a;
        swc_init(&a, mem, sizeof mem);
        if (swc_spec_open(&s, bin, len, &a) != SWC_OK || a.used > s.h.arena || sr_average_from_swc(&s, 0, &A)) ok = 0;
        int ld = -1, k = 0;                     /* the target's place among the country's leagues */
        for (uint32_t i = 0; ok && i < s.ncomps; i++)
            if (s.comps[i].kind == SWC_K_LEAGUE && s.comps[i].country == s.comps[0].country) {
                if (i == A.to) ld = k;
                k++;
            }
        const int mine[6] = { 7, 0, 0, A.matches, ld, 0 };
        for (int i = 0; ok && i < 6; i++) if (mine[i] != b[i]) { ok = 0; printf("FAIL: %s: kind-7 byte %d is %d, the Mod's %d\n", path, i, mine[i], b[i]); }
        if (ok && (A.seasons != 3 || A.newcomer != SR_NEWCOMER_CURRENT_ONLY || A.n != nr)) {
            ok = 0; printf("FAIL: %s: seasons %d newcomer %d, %d clubs (the Mod's: 3, current_only, %d)\n", path, A.seasons, A.newcomer, A.n, nr);
        }
        for (int i = 0; i < nr; i++) {
            int g, p2, m2, p1, m1;
            if (fscanf(f, "%d %d %d %d %d", &g, &p2, &m2, &p1, &m1) != 5) return 1;
            if (!ok) continue;
            const sr_avg_club *h = &A.h[i];
            const int mg = base + s.clubs[h->glob].host_ordinal;
            if (mg != g || h->p[2] != p2 || h->m[2] != m2 || h->p[3] != p1 || h->m[3] != m1 || h->p[0] || h->m[0] || h->p[1] || h->m[1]) {
                ok = 0;
                printf("FAIL: %s: history row %d: %d %u %u %u %u, the Mod's %d %d %d %d %d\n", path, i, mg, h->p[2], h->m[2],
                       h->p[3], h->m[3], g, p2, m2, p1, m1);
            }
            rows++;
        }
        fails += !ok;
    }
    if (!lines) { printf("SKIP: S4 promedio through swc/1.9 .SWC: no promedio in this world\n"); return 0; }
    printf("%s: S4 promedio through swc/1.9 .SWC, %d of %d leagues (%d history rows): kind-7 bytes and history the Mod's\n",
           fails ? "FAIL" : "PASS", lines - fails, lines, rows);
    return fails != 0;
}
