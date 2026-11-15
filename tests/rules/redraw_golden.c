/* The redraw against the Mod's goldens (tests/rules/specs/redraw_golden.txt: the oracle's groups,
 * 27 cases): every club's group, each group its size, the same twice. Then the controls -- another
 * seed moves real_C's second teams, the travel boxes' corners, the centroid, the refusals (out
 * untouched). Built with -DSR_RD_STAY_TEST=0 (the mutant) and run with 'mutant': some case must
 * differ, or the stability bonus is not tested. Arguments: GOLDEN [mutant]. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "swosrules.h"

enum { NC = 40 };
typedef struct {
    char name[32];
    int ng, size, n;
    uint32_t seed;
    int32_t alat[SR_RD_GROUPS], alon[SR_RD_GROUPS];
    int16_t lat[SR_RD_CLUBS], lon[SR_RD_CLUBS];
    uint8_t last[SR_RD_CLUBS], prev[SR_RD_CLUBS], sec[SR_RD_CLUBS], want[SR_RD_CLUBS];
} gcase;
static gcase gc[NC];
static int ngc;
static sr_rd_work W;

#define CHECK(c, ...) do { if (!(c)) { printf("FAIL: " __VA_ARGS__); printf("\n"); exit(1); } } while (0)

static void load(const char *path)
{
    char ln[256];
    FILE *f = fopen(path, "r");
    CHECK(f, "%s: cannot open", path);
    while (fgets(ln, sizeof ln, f)) {
        if (ln[0] == '#') continue;
        CHECK(!strncmp(ln, "case ", 5) && ngc < NC, "%s: a case expected", path);
        gcase *c = &gc[ngc++];
        CHECK(sscanf(ln + 5, "%31s %d %d %u %d", c->name, &c->ng, &c->size, &c->seed, &c->n) == 5
              && c->ng <= SR_RD_GROUPS && c->n <= SR_RD_CLUBS, "%s: bad case line", path);
        CHECK(fgets(ln, sizeof ln, f) && !strncmp(ln, "anchors", 7), "%s: anchors", path);
        char *p = ln + 7;
        for (int g = 0; g < c->ng; g++) { c->alat[g] = (int32_t)strtol(p, &p, 10); c->alon[g] = (int32_t)strtol(p, &p, 10); }
        for (int i = 0; i < c->n; i++) {
            int a[6];
            CHECK(fgets(ln, sizeof ln, f) && sscanf(ln, "%d %d %d %d %d %d", a, a + 1, a + 2, a + 3, a + 4, a + 5) == 6, "%s: club", path);
            c->lat[i] = (int16_t)a[0]; c->lon[i] = (int16_t)a[1];
            c->last[i] = (uint8_t)a[2]; c->prev[i] = (uint8_t)a[3]; c->sec[i] = (uint8_t)a[4]; c->want[i] = (uint8_t)a[5];
        }
    }
    fclose(f);
}

static int run(int k, uint32_t seed, uint8_t *out)
{
    uint8_t cap[SR_RD_GROUPS];
    for (int g = 0; g < gc[k].ng; g++) cap[g] = (uint8_t)gc[k].size;
    memset(out, 0xEE, SR_RD_CLUBS);
    return sr_rd_rule(gc[k].n, gc[k].lat, gc[k].lon, gc[k].last, gc[k].prev, gc[k].sec, gc[k].ng, cap, gc[k].alat, gc[k].alon,
                      seed, out, &W);
}

int main(int argc, char **argv)
{
    static uint8_t out[SR_RD_CLUBS], out2[SR_RD_CLUBS];
    if (argc < 2) return 2;
    load(argv[1]);
    CHECK(ngc == 31, "%d golden cases, 31 expected (27 + 4 ties)", ngc);
    if (argc > 2 && !strcmp(argv[2], "mutant")) {           /* (SR_RD_STAY_TEST=0: the goldens must notice) */
        int diff = 0;
        for (int k = 0; k < ngc; k++) { run(k, gc[k].seed, out); diff += memcmp(out, gc[k].want, (size_t)gc[k].n) != 0; }
        CHECK(diff, "the no-stability mutant passes every golden");
        printf("PASS: the mutant with no stability bonus differs in %d of %d golden cases\n", diff, ngc);
        return 0;
    }
    int nc = 0, nd = 0, nt = 0, real = -1;
    for (int k = 0; k < ngc; k++) {
        int cnt[SR_RD_GROUPS] = {0};
        CHECK(run(k, gc[k].seed, out) == 0, "%s refused", gc[k].name);
        for (int i = 0; i < gc[k].n; i++) {
            CHECK(out[i] == gc[k].want[i], "%s: club %d in group %d, the Mod's oracle %d", gc[k].name, i, out[i], gc[k].want[i]);
            cnt[out[i]]++;
        }
        for (int g = 0; g < gc[k].ng; g++) CHECK(cnt[g] == gc[k].size, "%s: group %d has %d", gc[k].name, g, cnt[g]);
        run(k, gc[k].seed, out2);
        CHECK(!memcmp(out, out2, (size_t)gc[k].n), "%s: not deterministic", gc[k].name);
        if (!strncmp(gc[k].name, "tie_", 4)) nt++; else if (gc[k].ng == 3) nc++; else nd++;
        if (!strcmp(gc[k].name, "real_C")) real = k;
    }
    /* the draw is live: another seed moves real_C's second teams */
    CHECK(real >= 0, "no real_C case");
    run(real, gc[real].seed, out);
    int moved = 0;
    for (uint32_t sd = 1; sd < 6; sd++) { run(real, sd, out2); moved += memcmp(out, out2, (size_t)gc[real].n) != 0; }
    CHECK(moved, "the seed never changes real_C");
    CHECK(sr_rd_seed(0x3D66, 1) == (0x3D66u * 2654435761u ^ 0x9E3779B9u), "sr_rd_seed");
    /* travel: the island boxes' corners, a point outside */
    static const int32_t tv[][4] = {
        {3880, 800, 4209, 1180}, {4140, 990, 4209, 1180}, {3879, 800, 3879, 800}, {4141, 990, 4141, 990},
        {3650, 1230, 3819, 1557}, {3840, 1570, 3819, 1557}, {3649, 1230, 3649, 1230}, {3840, 1571, 3840, 1571}, {4500, 1000, 4500, 1000}};
    for (unsigned t = 0; t < sizeof tv / sizeof tv[0]; t++) {
        int32_t a = tv[t][0], b = tv[t][1];
        sr_rd_travel(&a, &b);
        CHECK(a == tv[t][2] && b == tv[t][3], "travel %d,%d -> %d,%d", tv[t][0], tv[t][1], a, b);
    }
    /* centroid: truncated means; 0xFF / a group past ng ignored; an empty group 0, 0 */
    {
        int16_t la[5] = {4000, 4001, 4100, 3000, 9999}, lo[5] = {1000, 1003, 1100, 1500, 9999};
        uint8_t gr[5] = {0, 0, 1, 0xFF, 3};
        int32_t al[3], ao[3];
        sr_rd_centroid(5, la, lo, gr, 3, al, ao);
        CHECK(al[0] == 4000 && ao[0] == 1001 && al[1] == 4100 && ao[1] == 1100 && !al[2] && !ao[2], "centroid");
    }
    /* refusals: out untouched */
    {
        int k = real;
        uint8_t cap[3] = {20, 20, 19}, sec[SR_RD_CLUBS], prev[SR_RD_CLUBS];
        memset(out, 0xEE, sizeof out);
        CHECK(sr_rd_rule(gc[k].n, gc[k].lat, gc[k].lon, gc[k].last, gc[k].prev, gc[k].sec, 3, cap, gc[k].alat, gc[k].alon, 0, out, &W) == -1,
              "caps not summing to n accepted");
        memcpy(sec, gc[k].sec, sizeof sec);
        for (int i = 0, c = 0; i < gc[k].n && c < 2; i++) if (!sec[i]) { sec[i] = 1; c++; }   /* 5 second teams, 3 groups */
        cap[2] = 20;
        CHECK(sr_rd_rule(gc[k].n, gc[k].lat, gc[k].lon, gc[k].last, gc[k].prev, sec, 3, cap, gc[k].alat, gc[k].alon, 0, out, &W) == -1,
              "5 second teams accepted");
        memcpy(sec, gc[k].sec, sizeof sec);
        memset(prev, 0, sizeof prev);                       /* 3 second teams, all barred from group 0: no arrangement */
        uint8_t cap2[3] = {20, 20, 20};
        CHECK(sr_rd_rule(gc[k].n, gc[k].lat, gc[k].lon, gc[k].last, prev, sec, 3, cap2, gc[k].alat, gc[k].alon, 0, out, &W) == -1,
              "3 second teams with group 0 barred to all accepted (2 groups left)");
        CHECK(sr_rd_rule(0, gc[k].lat, gc[k].lon, gc[k].last, gc[k].prev, gc[k].sec, 3, cap2, gc[k].alat, gc[k].alon, 0, out, &W) == -1
              && sr_rd_rule(gc[k].n, gc[k].lat, gc[k].lon, gc[k].last, gc[k].prev, gc[k].sec, SR_RD_GROUPS + 1, cap2, gc[k].alat, gc[k].alon, 0, out, &W) == -1,
              "n 0 / too many groups accepted");
        for (int i = 0; i < SR_RD_CLUBS; i++) CHECK(out[i] == 0xEE, "a refusal wrote out[%d]", i);
        /* sr_rd_level: a club with no town -> -2, nothing written */
        int16_t la[SR_RD_CLUBS];
        memcpy(la, gc[k].lat, sizeof la);
        la[7] = 0;
        uint8_t lg[SR_RD_CLUBS];
        for (int i = 0; i < gc[k].n; i++) lg[i] = gc[k].want[i];
        sr_rd_level_in in = { gc[k].n, gc[k].n, 3, 1, la, gc[k].lon, gc[k].last, gc[k].sec, gc[k].lat, gc[k].lon, lg, cap2, 0 };
        CHECK(sr_rd_level(&in, out, NULL, &W) == -2, "a club with no town accepted");
        for (int i = 0; i < SR_RD_CLUBS; i++) CHECK(out[i] == 0xEE, "sr_rd_level's refusal wrote out[%d]", i);
    }
    printf("PASS: the redraw, %d golden cases (C %d, D %d, ties %d) every club the Mod's oracle's; the seed live (%d of 5 seeds move real_C), "
           "travel / centroid / refusals\n", ngc, nc, nd, nt, moved);
    return 0;
}
