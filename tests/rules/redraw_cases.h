/* The redraw's random season chains, shared by redraw_mod.c (the Mod's tools/s7geo.c: s7rd_travel,
 * s7rd_centroid, s7rd_rule in s7rd_level's order) and redraw_ours.c (the library's sr_rd_level).
 * A universe of RC_TOWNS clubs with towns in Italy's box (about one in eight on Sardinia or Sicily,
 * some on the boxes' edges), a few of them second teams. Each chain: a level's shape -- Serie C
 * 3 x 20 with its second teams, Serie D 9 x 18 without, or a random one (2..9 groups of 2..20) with
 * or without --, a first season drawn at random, then RC_SEASONS season ends: a few members leave
 * and as many come in (no last group), the stayers' last group the previous end's result. Every
 * random draw is the generator's alone (never a result), so both sides see the same inputs while
 * they agree. Each side prints per season end: rc, moved, every club's new group.
 * Arguments: CHAINS. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

enum { RC_TOWNS = 420, RC_SEASONS = 6, RC_MAXN = 168, RC_MAXG = 9 };
static int16_t rc_tlat[RC_TOWNS], rc_tlon[RC_TOWNS];
static uint8_t rc_tsec[RC_TOWNS];
static unsigned rc_seed;

static unsigned rc_rand(unsigned n)
{
    rc_seed = rc_seed * 1103515245u + 12345u;
    return (rc_seed >> 8) % n;
}

static void rc_towns(void)
{
    rc_seed = 2026;
    for (int t = 0; t < RC_TOWNS; t++) {
        unsigned k = rc_rand(16);
        if (k == 0)      { rc_tlat[t] = (int16_t)(3870 + rc_rand(282)); rc_tlon[t] = (int16_t)(790 + rc_rand(212)); }   /* Sardinia +- */
        else if (k == 1) { rc_tlat[t] = (int16_t)(3640 + rc_rand(212)); rc_tlon[t] = (int16_t)(1220 + rc_rand(362)); }  /* Sicily +- */
        else             { rc_tlat[t] = (int16_t)(3700 + rc_rand(1000)); rc_tlon[t] = (int16_t)(660 + rc_rand(1200)); }
        rc_tsec[t] = rc_rand(14) == 0;
    }
}

/* this chain: its shape and its members */
static int rc_ng, rc_n, rc_use_sec;
static uint8_t rc_size[RC_MAXG];
static int rc_mem[RC_MAXN], rc_grp[RC_MAXN];        /* (rc_grp: this season's group, 0xFF none) */
static uint32_t rc_word;

static int rc_in(int t) { for (int i = 0; i < rc_n; i++) if (rc_mem[i] == t) return 1; return 0; }

static void rc_sort(void)                            /* members in town order (the Mod: ident ascending), groups with them */
{
    for (int i = 1; i < rc_n; i++)
        for (int j = i; j > 0 && rc_mem[j - 1] > rc_mem[j]; j--) {
            int t = rc_mem[j]; rc_mem[j] = rc_mem[j - 1]; rc_mem[j - 1] = t;
            t = rc_grp[j]; rc_grp[j] = rc_grp[j - 1]; rc_grp[j - 1] = t;
        }
}

static void rc_chain(unsigned c)
{
    rc_seed = 77777u + c * 7919u;
    unsigned k = rc_rand(4);
    if (k == 0)      { rc_ng = 3; for (int g = 0; g < 3; g++) rc_size[g] = 20; rc_use_sec = 1; }
    else if (k == 1) { rc_ng = 9; for (int g = 0; g < 9; g++) rc_size[g] = 18; rc_use_sec = 0; }
    else {
        rc_ng = 2 + (int)rc_rand(8);
        for (int g = 0; g < rc_ng; g++) rc_size[g] = (uint8_t)(2 + rc_rand(19));
        rc_use_sec = (int)rc_rand(2);
    }
    rc_n = 0;
    for (int g = 0; g < rc_ng; g++) rc_n += rc_size[g];
    while (rc_n > RC_MAXN) { rc_n -= rc_size[rc_ng - 1]; rc_ng--; }
    for (int i = 0; i < rc_n;) { int t = (int)rc_rand(RC_TOWNS); if (!rc_in(t)) rc_mem[i++] = t; }
    for (int i = 0; i < rc_n; i++) rc_grp[i] = 0;
    int i = 0;                                       /* the first season: drawn at random, each group its size */
    for (int g = 0; g < rc_ng; g++) for (int j = 0; j < rc_size[g]; j++) rc_grp[i++] = g;
    for (i = rc_n - 1; i > 0; i--) { int j = (int)rc_rand((unsigned)i + 1), t = rc_grp[i]; rc_grp[i] = rc_grp[j]; rc_grp[j] = t; }
    rc_sort();
    rc_word = rc_rand(0x10000);
}

/* one season end's inputs: last season's members (lat, lon, group: leavers included), then next
 * season's (some replaced: no last group) */
static int16_t rc_la[RC_MAXN], rc_lo[RC_MAXN], rc_lla[RC_MAXN], rc_llo[RC_MAXN];
static uint8_t rc_last[RC_MAXN], rc_sec[RC_MAXN], rc_lg[RC_MAXN];
static int rc_nl;

static void rc_end(void)
{
    rc_nl = rc_n;
    for (int i = 0; i < rc_n; i++) { rc_lla[i] = rc_tlat[rc_mem[i]]; rc_llo[i] = rc_tlon[rc_mem[i]]; rc_lg[i] = (uint8_t)rc_grp[i]; }
    int out = (int)rc_rand(7);
    for (int x = 0; x < out; x++) {
        int i = (int)rc_rand((unsigned)rc_n), t;
        do t = (int)rc_rand(RC_TOWNS); while (rc_in(t));
        rc_mem[i] = t; rc_grp[i] = 0xFF;
    }
    rc_sort();
    for (int i = 0; i < rc_n; i++) {
        rc_la[i] = rc_tlat[rc_mem[i]]; rc_lo[i] = rc_tlon[rc_mem[i]];
        rc_last[i] = (uint8_t)rc_grp[i]; rc_sec[i] = rc_tsec[rc_mem[i]];
    }
}

/* the result: the new groups (a refusal keeps the old ones; the newcomers: group 0xFF -> a free
 * place in order, so the chain goes on the same on both sides) */
static void rc_after(unsigned c, int s, int rc, int moved, const uint8_t *out)
{
    printf("%u.%d %d %d:", c, s, rc, rc ? 0 : moved);
    if (!rc) for (int i = 0; i < rc_n; i++) { rc_grp[i] = out[i]; printf(" %d", out[i]); }
    else {
        int cnt[RC_MAXG] = {0};
        for (int i = 0; i < rc_n; i++) if (rc_grp[i] != 0xFF) cnt[rc_grp[i]]++;
        for (int i = 0; i < rc_n; i++) if (rc_grp[i] == 0xFF) {
            int g = 0;
            while (cnt[g] >= rc_size[g]) g++;
            rc_grp[i] = g; cnt[g]++;
        }
    }
    printf("\n");
}
