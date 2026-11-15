/*
 * sr_redraw.c -- groups redrawn by geography at every season end (groups.redraw_geo): the Mod 4.2's
 * Serie C (3 x 20) and Serie D (9 x 18), tools/s7geo.c s7rd_rule / s7rd_centroid / s7rd_travel and
 * s7rd_level's order of steps (the Mod's frozen rule, 42-redraw 31db319; Mod 42-redrawc 5e94552).
 *
 * Integer arithmetic only: coordinates in 0.01 degree, distance isqrt(16 dlat^2 + 9 dlon^2), a club's
 * last group SR_RD_STAY cheaper, the minimum-cost assignment of the clubs to the groups' places by the
 * Hungarian algorithm (the Jonker-Volgenant form, the Mod's loop order: the same optimum and the same
 * choice among equal ones). Second teams are placed first: never two in one group, none in its group
 * of last season; among the allowed arrangements (the groups' permutations, lexicographic) the seed
 * picks one.
 *
 * Copyright (c) 2026 Davide Lorigliola, Ben Baker. MIT licence (LICENSE).
 */
#include "swosrules.h"

/* Test switches (mutants: tests/rules/redraw_mutants.sh builds each and reports the test that kills it). The release
 * values are the defaults; a build that sets one is not the rule. */
#ifndef SR_RD_STAY_TEST
#define SR_RD_STAY_TEST 540             /* the stability bonus (mutant: 0) */
#endif
#ifndef SR_RD_KLAT_TEST
#define SR_RD_KLAT_TEST 16              /* (4 dlat)^2: the latitude's weight (mutant: 9) */
#endif
#ifndef SR_RD_KLON_TEST
#define SR_RD_KLON_TEST 9               /* (3 dlon)^2: the longitude's weight (mutant: 16) */
#endif
#ifndef SR_RD_TIE_TEST
#define SR_RD_TIE_TEST 0                /* 1: the Hungarian's ties taken last (<=) instead of first (<) */
#endif
#ifndef SR_RD_SEED_TEST
#define SR_RD_SEED_TEST 0               /* 1: the arrangement seed % count + 1; 2: sr_rd_seed's ^ as + */
#endif
#ifndef SR_RD_ALT_TEST
#define SR_RD_ALT_TEST 0                /* 1: no alternation (a second team may keep last season's group) */
#endif
#ifndef SR_RD_TRAVEL_TEST
#define SR_RD_TRAVEL_TEST 0             /* 1: no travel (islands at their towns); 2: the boxes' edges exclusive */
#endif
#ifndef SR_RD_CENT_TEST
#define SR_RD_CENT_TEST 0               /* 1: the centroid rounded to nearest instead of truncated */
#endif
#if SR_RD_TRAVEL_TEST == 2
#define RD_GE(a, b) ((a) > (b))
#define RD_LE(a, b) ((a) < (b))
#else
#define RD_GE(a, b) ((a) >= (b))
#define RD_LE(a, b) ((a) <= (b))
#endif
#if SR_RD_TIE_TEST
#define RD_LT(a, b) ((a) <= (b))
#else
#define RD_LT(a, b) ((a) < (b))
#endif

static int32_t rd_isqrt(uint32_t x)     /* floor(sqrt(x)) */
{
    uint32_t r = 0, b = 1u << 30;
    while (b > x) b >>= 2;
    while (b) {
        if (x >= r + b) { x -= r + b; r = (r >> 1) + b; } else r >>= 1;
        b >>= 2;
    }
    return (int32_t)r;
}

void sr_rd_travel(int32_t *lat, int32_t *lon)
{
#if SR_RD_TRAVEL_TEST == 1
    (void)lat; (void)lon;
    return;
#endif
    if (RD_GE(*lat, 3880) && RD_LE(*lat, 4140) && RD_GE(*lon, 800) && RD_LE(*lon, 990)) { *lat = 4209; *lon = 1180; return; }      /* Sardinia */
    if (RD_GE(*lat, 3650) && RD_LE(*lat, 3840) && RD_GE(*lon, 1230) && RD_LE(*lon, 1570)) { *lat = 3819; *lon = 1557; }           /* Sicily */
}

uint32_t sr_rd_seed(uint32_t word, uint32_t season)
{
#if SR_RD_SEED_TEST == 2
    return word * 2654435761u + season * 0x9E3779B9u;
#endif
    return word * 2654435761u ^ season * 0x9E3779B9u;
}

void sr_rd_centroid(int32_t n, const int16_t *lat, const int16_t *lon, const uint8_t *grp, int32_t ng, int32_t *alat, int32_t *alon)
{
    int32_t c[SR_RD_GROUPS];
    for (int32_t g = 0; g < ng && g < SR_RD_GROUPS; g++) { alat[g] = alon[g] = 0; c[g] = 0; }
    for (int32_t i = 0; i < n; i++)
        if (grp[i] < ng && grp[i] < SR_RD_GROUPS) { alat[grp[i]] += lat[i]; alon[grp[i]] += lon[i]; c[grp[i]]++; }
#if SR_RD_CENT_TEST
    for (int32_t g = 0; g < ng && g < SR_RD_GROUPS; g++) if (c[g]) { alat[g] = (alat[g] + c[g] / 2) / c[g]; alon[g] = (alon[g] + c[g] / 2) / c[g]; }
#else
    for (int32_t g = 0; g < ng && g < SR_RD_GROUPS; g++) if (c[g]) { alat[g] /= c[g]; alon[g] /= c[g]; }
#endif
}

/* the next permutation (lexicographic over 0..ng-1, length k) after a[]; 0 when a[] was the last */
static int32_t rd_nextperm(uint8_t *a, int32_t k, int32_t ng)
{
    for (int32_t i = k - 1; i >= 0; i--) {
        for (int32_t c = a[i] + 1; c < ng; c++) {
            int32_t taken = 0;
            for (int32_t j = 0; j < i; j++) if (a[j] == c) taken = 1;
            if (taken) continue;
            a[i] = (uint8_t)c;
            for (int32_t j = i + 1; j < k; j++) {           /* the rest: the smallest unused, ascending */
                for (int32_t c2 = 0; c2 < ng; c2++) {
                    int32_t t2 = 0;
                    for (int32_t q = 0; q < j; q++) if (a[q] == c2) t2 = 1;
                    if (!t2) { a[j] = (uint8_t)c2; break; }
                }
            }
            return 1;
        }
    }
    return 0;
}

static int32_t rd_allowed(const uint8_t *a, int32_t k, const uint8_t *sp)
{
#if SR_RD_ALT_TEST
    (void)a; (void)k; (void)sp;
    return 1;
#endif
    for (int32_t i = 0; i < k; i++) if (sp[i] == a[i]) return 0;
    return 1;
}

int32_t sr_rd_rule(int32_t n, const int16_t *lat, const int16_t *lon, const uint8_t *last, const uint8_t *prev, const uint8_t *second,
                   int32_t ng, const uint8_t *cap, const int32_t *alat, const int32_t *alon, uint32_t seed, uint8_t *out, sr_rd_work *w)
{
    uint8_t si[SR_RD_SECOND], sp[SR_RD_SECOND], a[SR_RD_SECOND], fixg[SR_RD_SECOND], left[SR_RD_GROUPS];
    int32_t k = 0, tot = 0;
    if (n <= 0 || n > SR_RD_CLUBS || ng <= 0 || ng > SR_RD_GROUPS) return -1;
    for (int32_t g = 0; g < ng; g++) { left[g] = cap[g]; tot += cap[g]; }
    if (tot != n) return -1;
    for (int32_t i = 0; i < n; i++) if (second[i]) {
        if (k == SR_RD_SECOND) return -1;
        si[k] = (uint8_t)i; sp[k] = prev[i]; k++;
    }
    if (k > ng) return -1;
    if (k) {                                                /* the second teams' draw among the allowed arrangements */
        uint32_t cnt = 0, pick;
        for (int32_t i = 0; i < k; i++) a[i] = (uint8_t)i;
        do cnt += (uint32_t)rd_allowed(a, k, sp); while (rd_nextperm(a, k, ng));
        if (!cnt) return -1;
        pick = seed % cnt;
#if SR_RD_SEED_TEST == 1
        pick = (pick + 1) % cnt;
#endif
        for (int32_t i = 0; i < k; i++) a[i] = (uint8_t)i;
        for (;;) {
            if (rd_allowed(a, k, sp)) { if (!pick) break; pick--; }
            rd_nextperm(a, k, ng);
        }
        for (int32_t i = 0; i < k; i++) {
            fixg[i] = a[i];
            if (!left[a[i]]) return -1;
            left[a[i]]--;
        }
    }
    /* the free clubs (input order) and the places (groups in order, each its free places) */
    int32_t m = 0, s = 0;
    for (int32_t i = 0; i < n; i++) if (!second[i]) w->fr[m++] = (int16_t)i;
    for (int32_t g = 0; g < ng; g++) for (int32_t j = 0; j < left[g]; j++) w->slot[s++] = (uint8_t)g;
    if (s != m) return -1;
    for (int32_t r = 0; r < m; r++) {
        int32_t i = w->fr[r];
        for (int32_t g = 0; g < ng; g++) {
            int32_t dla = lat[i] - alat[g], dlo = lon[i] - alon[g];
            w->d[r][g] = (int16_t)rd_isqrt((uint32_t)(SR_RD_KLAT_TEST * dla * dla + SR_RD_KLON_TEST * dlo * dlo));
        }
    }
    /* Hungarian (1-based, column 0 the dummy) */
    const int32_t INF = 0x3FFFFFFF;
    for (int32_t j = 0; j <= m; j++) { w->u[j] = w->v[j] = 0; w->p[j] = w->way[j] = 0; }
    for (int32_t i = 1; i <= m; i++) {
        int32_t j0 = 0;
        w->p[0] = (int16_t)i;
        for (int32_t j = 0; j <= m; j++) { w->minv[j] = INF; w->used[j] = 0; }
        for (;;) {
            w->used[j0] = 1;
            int32_t i0 = w->p[j0], delta = INF, j1 = 0, ci = w->fr[i0 - 1];
            for (int32_t j = 1; j <= m; j++) {
                if (w->used[j]) continue;
                int32_t g = w->slot[j - 1];
                int32_t cur = w->d[i0 - 1][g] - (last[ci] == g ? SR_RD_STAY_TEST : 0) - w->u[i0] - w->v[j];
                if (RD_LT(cur, w->minv[j])) { w->minv[j] = cur; w->way[j] = (int16_t)j0; }
                if (RD_LT(w->minv[j], delta)) { delta = w->minv[j]; j1 = j; }
            }
            for (int32_t j = 0; j <= m; j++) {
                if (w->used[j]) { w->u[w->p[j]] += delta; w->v[j] -= delta; }
                else w->minv[j] -= delta;
            }
            j0 = j1;
            if (!w->p[j0]) break;
        }
        while (j0) { int32_t j1 = w->way[j0]; w->p[j0] = w->p[j1]; j0 = j1; }
    }
    for (int32_t i = 0; i < k; i++) out[si[i]] = fixg[i];
    for (int32_t j = 1; j <= m; j++) out[w->fr[w->p[j] - 1]] = w->slot[j - 1];
    return 0;
}

int32_t sr_rd_level(const sr_rd_level_in *in, uint8_t *out, int32_t *moved, sr_rd_work *w)
{
    int32_t alat[SR_RD_GROUPS], alon[SR_RD_GROUPS];
    int32_t n = in->n, nl = in->nl;
    if (n <= 0 || n > SR_RD_CLUBS || nl < 0 || nl > 2 * SR_RD_CLUBS || in->groups <= 0 || in->groups > SR_RD_GROUPS) return -1;
    for (int32_t k = 0; k < n + nl; k++) {                  /* every club's travel point; one without a town refuses */
        int32_t a = k < n ? in->lat[k] : in->llat[k - n], b = k < n ? in->lon[k] : in->llon[k - n];
        if (!a) return -2;
        sr_rd_travel(&a, &b);
        if (k < n) { w->la[k] = (int16_t)a; w->lo[k] = (int16_t)b; } else { w->pla[k - n] = (int16_t)a; w->plo[k - n] = (int16_t)b; }
    }
    for (int32_t k = 0; k < n; k++) w->sec[k] = (uint8_t)(in->use_second && in->second[k]);
    sr_rd_centroid(nl, w->pla, w->plo, in->lgroup, in->groups, alat, alon);
    int32_t rc = sr_rd_rule(n, w->la, w->lo, in->last, in->last, w->sec, in->groups, in->size, alat, alon, in->seed, out, w);
    if (!rc && moved) {
        int32_t mv = 0;
        for (int32_t k = 0; k < n; k++) mv += in->last[k] != 0xFF && in->last[k] != out[k];
        *moved = mv;
    }
    return rc;
}
