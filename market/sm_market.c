/* swosmarket: oracle v3i (SWOS 96/97 Mod tools/cpumarket/oracle_i.py) in C, move for move. Each function names the
   oracle's method it mirrors; the order of every loop and draw is the oracle's, and every sort has a total key. */
#include "swosmarket.h"

static const uint8_t XI[SM_ROLES] = SM_XI_INIT;
static const uint8_t ROLE_MIN[SM_ROLES] = SM_ROLE_MIN_INIT;
static const uint8_t ROLE_TARGET[SM_ROLES] = SM_ROLE_TARGET_INIT;
static const uint8_t TARGETS[SM_ROLES] = SM_TARGETS_INIT;
static const uint8_t ROLE_RANK[SM_ROLES] = SM_ROLE_RANK_INIT;

const char *const sm_kind_names[SM_K_N] = { "summer", "winter", "summer-free", "winter-free", "free", "youth",
                                            "filler", "retire", "release", "contract-end", "void", "loan",
                                            "loan-end", "loan-buy" };
const char *const sm_reason_names[SM_R_N] = { "need", "upgrade", "role-min", "squad-min", "youth", "age",
                                              "squad-max", "contract", "straight", "oblig-cond", "right", "dev",
                                              "stay-up", "place", "return" };

/* ---- primitives ------------------------------------------------------------------------------------------------ */
/* SM_CF_HUMAN: the human's club (w->human = its index + 1) and its B team (w->human2), skipped as actors. human_i
   inline in the candidate loops (find, loan_try: the 486 bench's hot path, MC 163), is_human a call elsewhere */
__attribute__((always_inline)) static inline int human_i(const SmWorld *w, uint32_t club)
{
    return (w->human && club == w->human - 1u) || (w->human2 && club == w->human2 - 1u);
}

__attribute__((noinline)) static int is_human(const SmWorld *w, uint32_t club) { return human_i(w, club); }

static void stream_s(SwcRng *r, const SmWorld *w, uint32_t season, const char *purpose, uint32_t id)
{
    uint8_t b[16];
    uint32_t n = 0;
    while (purpose[n]) { b[n] = (uint8_t)purpose[n]; n++; }
    b[n] = (uint8_t)id; b[n + 1] = (uint8_t)(id >> 8); b[n + 2] = (uint8_t)(id >> 16); b[n + 3] = (uint8_t)(id >> 24);
    swc_rng_stream(r, w->seed, season, swc_fnv1a(b, n + 4));
}
static void stream(SwcRng *r, const SmWorld *w, const char *purpose, uint32_t id) { stream_s(r, w, w->season, purpose, id); }

static int32_t ih(SwcRng *r, uint32_t k)
{
    int32_t s = (int32_t)swc_rng_below(r, k);
    s += (int32_t)swc_rng_below(r, k);
    s += (int32_t)swc_rng_below(r, k);
    s += (int32_t)swc_rng_below(r, k);
    return s - 2 * ((int32_t)k - 1);
}

static int chance(SwcRng *r, uint32_t p16) { return swc_rng_below(r, 65536u) < p16; }

static int32_t curve_age(int32_t x)
{
    int i;
    for (i = 0; i < SM_AGE_CURVE_N; i++) if (x <= sm_age_curve_lim[i]) return sm_age_curve16[i];
    return sm_age_curve16[SM_AGE_CURVE_N - 1];
}

static uint32_t curve_retire(int32_t x)
{
    int i;
    for (i = 0; i < SM_RETIRE_N; i++) if (x <= sm_retire_lim[i]) return sm_retire16[i];
    return sm_retire16[SM_RETIRE_N - 1];
}

static int32_t clampq(int32_t q) { return q < 0 ? 0 : q > SM_Q_MAX16 ? SM_Q_MAX16 : q; }

#define SM_FLOYD_BITS  9                 /* find's set: 512 slots for SM_CANDIDATES (load <= 1/3) */
#define SM_FLOYD_SLOTS (1u << SM_FLOYD_BITS)
typedef char sm_assert_floyd[SM_FLOYD_SLOTS >= 3 * SM_CANDIDATES ? 1 : -1];

/* a heapsort of n u32 items with a total comparator (cmp < 0: a first) */
typedef int (*SmCmp)(const void *ctx, uint32_t a, uint32_t b);
static void sift(uint32_t *v, uint32_t i, uint32_t n, SmCmp cmp, const void *ctx)
{
    for (;;) {
        uint32_t l = 2 * i + 1, m = i, t;
        if (l < n && cmp(ctx, v[m], v[l]) < 0) m = l;
        if (l + 1 < n && cmp(ctx, v[m], v[l + 1]) < 0) m = l + 1;
        if (m == i) return;
        t = v[i]; v[i] = v[m]; v[m] = t;
        i = m;
    }
}
static void hsort(uint32_t *v, uint32_t n, SmCmp cmp, const void *ctx)
{
    uint32_t i, t;
    if (n < 2) return;
    for (i = n / 2; i-- > 0;) sift(v, i, n, cmp, ctx);
    for (i = n - 1; i > 0; i--) { t = v[0]; v[0] = v[i]; v[i] = t; sift(v, 0, i, cmp, ctx); }
}
static int cmp_i32(const void *ctx, uint32_t a, uint32_t b)
{
    (void)ctx;
    return (int32_t)a < (int32_t)b ? -1 : (int32_t)a > (int32_t)b;
}
static void sort_i32(int32_t *v, uint32_t n) { hsort((uint32_t *)v, n, cmp_i32, 0); }

static int moves_add_s(SmMoves *o, const SmWorld *w, uint32_t season, int kind, int reason, uint32_t x, int32_t from,
                       int32_t to, int32_t price)
{                                                /* (x: the record; the move names its pid) */
    SmMove *m;
    if (o->n >= o->max) return SM_E_MOVES;
    m = &o->m[o->n++];
    m->season = (uint16_t)season; m->kind = (uint8_t)kind; m->reason = (uint8_t)reason; m->pid = w->pl[x].pid;
    m->from = (int16_t)from; m->to = (int16_t)to; m->price = price;
    return SM_OK;
}
static int moves_add(SmMoves *o, const SmWorld *w, int kind, int reason, uint32_t x, int32_t from, int32_t to,
                     int32_t price)
{
    return moves_add_s(o, w, w->season, kind, reason, x, from, to, price);
}

static int lists_build(SmWorld *w, uint32_t *lst, uint32_t nl[SM_ROLES], SwcArena *a);

/* ---- the world -------------------------------------------------------------------------------------------------- */
__attribute__((noinline)) static int32_t age_y(const SmWorld *w, uint32_t season)   /* the ages' year: SI start + season - 1; NO frozen at start (4.3) */
{ return (int32_t)w->start_year + (w->ageing == SM_AGEING_SI ? (int32_t)season - 1 : 0); }
static int32_t age_of(const SmWorld *w, const SmPlayer *p) { return age_y(w, w->season) - p->born; }

static int32_t value(uint32_t q16, int32_t age)
{
    int b = 0;
    while (b < 4 && age > sm_age_bands[b]) b++;
    return (int32_t)((uint32_t)sm_val_base[q16] * sm_age_fac256[b] >> 8);
}
static int32_t val(const SmWorld *w, const SmPlayer *p) { return value(p->q, age_of(w, p)); }

static int32_t squad_value_s(const SmWorld *w, const SmClub *c, uint32_t season)   /* (season's ages) */
{
    int32_t s = 0, y = age_y(w, season);
    uint32_t i;
    for (i = 0; i < c->n; i++) s += value(w->pl[c->players[i]].q, y - w->pl[c->players[i]].born);
    return s;
}
static int32_t squad_value(const SmWorld *w, const SmClub *c) { return squad_value_s(w, c, w->season); }

static int on_loan(const SmPlayer *p) { return p->club >= 0 && p->fa_since == SM_FA_LOAN; }   /* (4.3) */

__attribute__((noinline)) static void add(SmWorld *w, SmClub *c, uint32_t pid)
{
    c->players[c->n++] = pid;
    c->rc[w->pl[pid].role]++;
}

__attribute__((noinline)) static void rem(SmWorld *w, SmClub *c, uint32_t pid)
{
    uint32_t i, j;
    for (i = 0; i < c->n; i++) if (c->players[i] == pid) break;
    for (j = i; j + 1 < c->n; j++) c->players[j] = c->players[j + 1];
    c->n--;
    c->rc[w->pl[pid].role]--;
}

/* World.xi: the best XI's 11 levels (short outfield roles filled by the best others, no goalkeeper: a 0) */
static void sort_desc_u16(uint16_t *v, uint32_t n)
{
    uint32_t i, j;
    for (i = 1; i < n; i++) { uint16_t x = v[i]; for (j = i; j > 0 && v[j - 1] < x; j--) v[j] = v[j - 1]; v[j] = x; }
}
static void xi(const SmWorld *w, const SmClub *c, int32_t out[11])
{
    uint16_t by[SM_ROLES][SM_SQUAD_CAP], rest[SM_SQUAD_CAP];
    uint32_t nb[SM_ROLES] = {0, 0, 0, 0}, nr = 0, i, r, k = 0, holes = 0, ri = 0;
    for (i = 0; i < c->n; i++) { const SmPlayer *p = &w->pl[c->players[i]]; by[p->role][nb[p->role]++] = p->q; }
    for (r = 0; r < SM_ROLES; r++) sort_desc_u16(by[r], nb[r]);
    if (!nb[SM_G]) out[k++] = 0;
    for (r = 0; r < SM_ROLES; r++) {
        for (i = 0; i < nb[r] && i < XI[r]; i++) out[k++] = by[r][i];
        if (r != SM_G) {
            for (i = XI[r]; i < nb[r]; i++) rest[nr++] = by[r][i];
            if (nb[r] < XI[r]) holes += XI[r] - nb[r];
        }
    }
    sort_desc_u16(rest, nr);
    for (i = 0; i < holes; i++) out[k++] = ri < nr ? rest[ri++] : 0;
}

static int32_t xi_median(const SmWorld *w, const SmClub *c)
{
    int32_t x[11];
    xi(w, c, x);
    sort_i32(x, 11);
    return x[5];
}

/* World.xi_ids: per role the best XI[r] by (q, pid) descending */
static uint32_t xi_ids(const SmWorld *w, const SmClub *c, uint32_t out[11])
{
    uint32_t r, i, j, n = 0;
    for (r = 0; r < SM_ROLES; r++) {
        uint32_t ids[SM_SQUAD_CAP], m = 0;
        for (i = 0; i < c->n; i++) if (w->pl[c->players[i]].role == r) {
            uint32_t x = c->players[i];
            for (j = m; j > 0; j--) {
                const SmPlayer *a = &w->pl[ids[j - 1]], *b = &w->pl[x];
                if (a->q > b->q || (a->q == b->q && ids[j - 1] > x)) break;
                ids[j] = ids[j - 1];
            }
            ids[j] = x;
            m++;
        }
        for (i = 0; i < m && i < XI[r]; i++) out[n++] = ids[i];
    }
    return n;
}

/* ---- money ------------------------------------------------------------------------------------------------------ */
static int16_t brand0(int32_t sv, int32_t m)
{
    uint64_t s = (uint64_t)(sv > 1 ? sv : 1) * 65536u, mm = (uint64_t)(m > 1 ? m : 1);
    int32_t lo = -SM_BRAND_MAX, hi = SM_BRAND_MAX;
    if (mm * sm_eb65536[0] > s) return (int16_t)lo;
    while (lo < hi) {
        int32_t mid = (lo + hi + 1) / 2;          /* (lo + hi + 1 >= -767: C's / truncates; Python // floors: */
        if (lo + hi + 1 < 0 && (lo + hi + 1) % 2) mid -= 1;       /*  the floor for an odd negative sum) */
        if (mm * sm_eb65536[mid + SM_BRAND_MAX] <= s) lo = mid; else hi = mid - 1;
    }
    return (int16_t)lo;
}

static int32_t income(const SmWorld *w, const SmClub *c)
{
    int32_t base = w->level_base[c->level] >= 0 ? w->level_base[c->level] : w->base_min, f = 256, b;
    if (c->nplace > 1) {
        int32_t d = c->nplace - 1;
        f = (SM_PLACE_HI256 * d - (SM_PLACE_HI256 - SM_PLACE_LO256) * (int32_t)(c->place & SM_PLACE_MASK)) / d;
    }
    b = c->brand < -SM_EXPB_MAX ? -SM_EXPB_MAX : c->brand > SM_EXPB_MAX ? SM_EXPB_MAX : c->brand;
    return (int32_t)((uint64_t)base * (uint64_t)f * sm_expb4096[b + SM_EXPB_MAX] >> 20);
}

/* per-level medians: the values v[i] of the items with key[i] == level; out[level] = sorted[len / 2] or -1 */
static int level_medians(const SmWorld *w, const uint16_t *key, const int32_t *v, uint32_t n, int32_t *out,
                         SwcArena *a, int32_t *lo25, int32_t *hi95)
{
    uint32_t mark = a->used, *cnt = swc_alloc(a, 4u * (w->nkeys + 1u)), i, k;
    int32_t *buf = swc_alloc(a, 4u * (n ? n : 1u));
    uint32_t *at;
    if (!cnt || !buf) { swc_reset(a, mark); return SM_E_NOMEM; }
    for (i = 0; i < n; i++) cnt[key[i] + 1]++;
    for (k = 0; k < w->nkeys; k++) cnt[k + 1] += cnt[k];
    at = swc_alloc(a, 4u * (w->nkeys ? w->nkeys : 1u));
    if (!at) { swc_reset(a, mark); return SM_E_NOMEM; }
    for (k = 0; k < w->nkeys; k++) at[k] = cnt[k];
    for (i = 0; i < n; i++) buf[at[key[i]]++] = v[i];
    for (k = 0; k < w->nkeys; k++) {
        uint32_t m = cnt[k + 1] - cnt[k];
        int32_t *s = buf + cnt[k];
        if (!m) { if (out) out[k] = -1; continue; }
        sort_i32(s, m);
        if (out) out[k] = s[m / 2];
        if (lo25) lo25[k] = s[m / 4];
        if (hi95) hi95[k] = s[(SM_LEVEL_CAP_PCT100 * m / 100 < m - 1) ? SM_LEVEL_CAP_PCT100 * m / 100 : m - 1];
    }
    swc_reset(a, mark);
    return SM_OK;
}

int sm_init(SmWorld *w, uint64_t seed, uint8_t profile, uint32_t season, SwcArena *a)
{
    uint32_t i, j, mark, n = 0, sum = 0;           /* (q16 sums: <= 784 per player, no 64-bit division) */
    uint16_t *key;
    int32_t *v, *med;
    if (!w || !a || profile > 1 || !w->nkeys || !season || season > SM_SEASON_MAX || (w->c6 && w->nco > SM_MKT_NCO)
        || (w->ageing != SM_AGEING_NO && w->ageing != SM_AGEING_SI))
        return SM_E_ARG;
    if (w->np > SM_NP_INIT_MAX || w->nc > SM_NC_MAX || w->nkeys > SM_NKEYS_MAX) return SM_E_NOMEM;   /* past the market alloc's budget */
    if (!w->next_pid) w->next_pid = w->np;
    w->open = 0;
    w->nwin = 0;
    w->nnew = 0;
    w->nln = 0, w->ln_full = 0;                  /* (4.3: no loans; the host's table and switch kept) */
    w->ngame = 0;                                /* (ABI 8: a fresh market has no game-origin players) */
    w->lg_open = 0;
    for (i = 0; i < w->np; i++)                  /* ascending ids, below next_pid */
        if ((i && w->pl[i].pid <= w->pl[i - 1].pid) || w->pl[i].pid >= w->next_pid) return SM_E_ARG;
    w->seed = seed; w->profile = profile; w->season = season;   /* (before the values: they read the ages) */
    w->level_base = swc_alloc(a, 4u * w->nkeys);
    w->level_youth = swc_alloc(a, 4u * w->nkeys);
    if (!w->level_base || !w->level_youth) return SM_E_NOMEM;
    mark = a->used;
    key = swc_alloc(a, 2u * 11u * w->nc);
    v = swc_alloc(a, 4u * 11u * w->nc);
    med = swc_alloc(a, 4u * w->nkeys);
    if (!key || !v || !med) return SM_E_NOMEM;
    for (i = 0; i < w->nc; i++) { key[i] = w->cl[i].level; v[i] = squad_value(w, &w->cl[i]); }
    if (level_medians(w, key, v, w->nc, med, a, 0, 0)) return SM_E_NOMEM;
    w->base_min = -1;
    for (i = 0; i < w->nkeys; i++) {
        w->level_base[i] = med[i] >= 0 ? med[i] * SM_INCOME_SHARE256 >> 8 : -1;
        if (w->level_base[i] >= 0 && (w->base_min < 0 || w->level_base[i] < w->base_min)) w->base_min = w->level_base[i];
    }
    for (i = 0; i < w->nc; i++) {                        /* the XI levels by level key; the youngsters' nationality */
        SmClub *c = &w->cl[i];
        int32_t x[11];
        uint32_t bestn = 0, bestc = 0;
        xi(w, c, x);
        for (j = 0; j < 11; j++) { key[n] = c->level; v[n++] = x[j]; }
        c->nat = 0;
        for (j = 0; j < c->n; j++) {
            uint32_t k, cnt = 0, nat = w->pl[c->players[j]].nat;
            for (k = 0; k < c->n; k++) cnt += w->pl[c->players[k]].nat == nat;
            if (cnt > bestc || (cnt == bestc && nat < bestn)) { bestc = cnt; bestn = nat; }
        }
        c->nat = (uint16_t)bestn;
    }
    if (level_medians(w, key, v, n, w->level_youth, a, 0, 0)) return SM_E_NOMEM;
    for (i = 0; i < w->nc; i++) { key[i] = w->cl[i].level; v[i] = squad_value(w, &w->cl[i]); }
    if (level_medians(w, key, v, w->nc, med, a, 0, 0)) return SM_E_NOMEM;
    for (i = 0; i < w->nc; i++) {
        SmClub *c = &w->cl[i];
        c->brand = c->brand != SM_BRAND_NONE ? c->brand : brand0(v[i], med[c->level]);   /* (SMW's BRD0: from revenue) */
        c->place = c->nplace = 0;
        c->streak = 0;
        c->income = income(w, c);
        c->cash = c->income * SM_TRANSFER_SHARE256 >> 8;
        c->arrivals = c->sold_starters = 0;
    }
    swc_reset(a, mark);
    n = 0;
    for (i = 0; i < w->nc; i++) for (j = 0; j < w->cl[i].n; j++) { sum += w->pl[w->cl[i].players[j]].q; n++; }
    w->q0 = n ? (int32_t)(sum / n) : 0;
    w->drift = 0;
    for (i = 0; i < w->np; i++) {                /* C6: season's first end ages everyone */
        w->pl[i].flags = (uint8_t)((w->pl[i].flags & ~SM_F_AGED) | ((season - 1u) & 1u ? SM_F_AGED : 0u));
        if (w->loans) w->pl[i].fa_since = (uint16_t)season;   /* (4.3 FIFA loans, MC 26/11 option A: at a club
                                     fa_since = since; the world's players count from the career start - loans on only:
                                     the host sets SmWorld.loans before sm_init) */
    }
    if (w->c6) for (i = 0; i < w->nco; i++) w->c6[i] = (uint8_t)(season - 1u);
    if (w->lst) { if (lists_build(w, w->lst, w->nl, a)) return SM_E_NOMEM; w->lst_np = w->np; }
    return SM_OK;
}

/* ---- players made by the market --------------------------------------------------------------------------------- */
/* a filler (a window's): its own stream (season, "mkpl", its pid); a youngster (C6): the next draws of its season
   end's group stream yr, season = cs + 1 (his first) */
static int make_player(SmWorld *w, SmClub *c, int youth, int role, int why, SmMoves *o, SwcRng *yr, uint32_t season)
{
    SwcRng r, *rp = yr ? yr : &r;
    SmPlayer *p;
    uint32_t slot = w->np;
    int32_t med, q, age;
    if (role < 0) {
        int k, bt = -1000, br = -1;
        for (k = 0; k < SM_ROLES; k++) {
            int t = (int)ROLE_TARGET[k] - c->rc[k];
            if (br < 0 || t > bt || (t == bt && ROLE_RANK[k] > ROLE_RANK[br])) { bt = t; br = k; }
        }
        role = br;
    }
    if (slot >= w->cap) return SM_E_FULL;
    if (!yr) stream_s(&r, w, season, "mkpl", w->next_pid);
    med = xi_median(w, c);
    if (youth) {
        int32_t ly = w->level_youth[c->level] >= 0 ? w->level_youth[c->level] : med;
        int32_t ym = sm_asr((256 - SM_YOUTH_MIX256) * med + SM_YOUTH_MIX256 * ly, 8) - SM_YOUTH_BELOW16
                     - SM_YOUTH_FEEDBACK * w->drift;
        q = ym + ih(rp, SM_YOUTH_K);
        age = SM_YOUTH_AGE0 + (int32_t)swc_rng_below(rp, SM_YOUTH_AGEN);
    } else {
        q = med - SM_FILLER_BELOW16 + ih(rp, SM_FILLER_K);
        age = SM_FILLER_AGE0 + (int32_t)swc_rng_below(rp, SM_FILLER_AGEN);
    }
    p = &w->pl[slot];
    p->pid = w->next_pid++;
    p->nat = c->nat;
    p->role = (uint8_t)role;
    p->born = (uint16_t)(age_y(w, season) - age);
    p->q = (uint16_t)clampq(q);
    p->club = (int16_t)(c - w->cl);
    p->fa_since = w->loans ? (uint16_t)season : 0u;   /* (4.3 FIFA loans: since, loans on) */
    p->flags = (uint8_t)(SM_F_GEN | (youth ? 0 : SM_F_FILLER) | ((season - 1u) & 1u ? SM_F_AGED : 0u));
    w->np++;
    if (c->n >= SM_SQUAD_CAP) return SM_E_STATE;
    add(w, c, slot);
    return moves_add_s(o, w, season, youth ? SM_K_YOUTH : SM_K_FILLER, why, slot, SM_GEN, p->club,
                     (int32_t)p->q * 10000 + p->born);
}

/* ---- the market ------------------------------------------------------------------------------------------------- */
static int release(SmWorld *w, SmClub *c, SmMoves *o)
{
    uint32_t ids[SM_SQUAD_CAP], n = c->n, i, j;
    for (i = 0; i < n; i++) {                    /* by (q, -age, id) ascending */
        uint32_t x = c->players[i];
        const SmPlayer *b = &w->pl[x];
        for (j = i; j > 0; j--) {
            const SmPlayer *a = &w->pl[ids[j - 1]];
            int32_t aa = age_of(w, a), ab = age_of(w, b);
            if (a->q < b->q || (a->q == b->q && (aa > ab || (aa == ab && ids[j - 1] < x)))) break;
            ids[j] = ids[j - 1];
        }
        ids[j] = x;
    }
    for (i = 0; i < n; i++) {
        SmPlayer *p = &w->pl[ids[i]];
        if (c->rc[p->role] > ROLE_MIN[p->role] && !on_loan(p)) {   /* (4.3: the borrower never releases him) */
            rem(w, c, ids[i]);
            p->club = SM_FA;
            p->fa_since = (uint16_t)w->season;
            return moves_add(o, w, SM_K_RELEASE, SM_R_SQUAD_MAX, ids[i], (int32_t)(c - w->cl), SM_FA, 0);
        }
    }
    return SM_E_STATE;                           /* (nobody above a role minimum: the oracle would loop) */
}

/* the closing fills' free agents: the step's role lists (every player but the retired and SM_F_NEW, by (-q, id)), so
   the first free agent of lst[role] is the scan's pick - the best q, then the lowest index; while a SM_F_NEW free
   agent exists (the host's records: not in the lists) the whole scan. newfa: -1 not known yet, 0 none, 1 some. */
#ifdef SM_CHECKS
void sm_check_failed(const char *what, uint32_t got, uint32_t want);   /* (host builds only: the runner's, aborts) */
#endif

typedef struct { const uint32_t *lst[SM_ROLES]; uint32_t nl[SM_ROLES]; int newfa; } FaPick;

static int sign_fa_or_fill(SmWorld *w, SmClub *c, int role, int why, SmMoves *o, FaPick *fp)
{
    uint32_t i, best = 0xFFFFFFFFu;
    if (fp->newfa < 0)
        for (fp->newfa = 0, i = 0; i < w->np; i++)
            if ((w->pl[i].flags & SM_F_NEW) && w->pl[i].club == SM_FA) { fp->newfa = 1; break; }
    if (!fp->newfa) {
        const uint32_t *l = fp->lst[role];
        for (i = 0; i < fp->nl[role]; i++) if (w->pl[l[i]].club == SM_FA) { best = l[i]; break; }
    } else
        for (i = 0; i < w->np; i++) {
            const SmPlayer *p = &w->pl[i];
            if (p->club == SM_FA && p->role == role && (best == 0xFFFFFFFFu || p->q > w->pl[best].q)) best = i;
        }
    if (best != 0xFFFFFFFFu) {
        if (c->n >= SM_SQUAD_CAP) return SM_E_STATE;
        w->pl[best].club = (int16_t)(c - w->cl);
        if (w->loans) w->pl[best].fa_since = (uint16_t)w->season;   /* (4.3 FIFA loans: a new registration) */
        add(w, c, best);
        return moves_add(o, w, SM_K_FREE, why, best, SM_FA, (int32_t)(c - w->cl), 0);
    }
    return make_player(w, c, 0, role, why, o, 0, w->season);
}

static int in_grp(const SmWin *s, const SmClub *c);
static int fix_squads(SmWorld *w, SmMoves *o, uint32_t *fills, FaPick *fp, const SmWin *s)
{
    uint32_t i;
    int r, e;
    for (i = 0; i < w->nc; i++) {
        SmClub *c = &w->cl[i];
        if (is_human(w, i) || (s && !in_grp(s, c))) continue;   /* (row 13: the closing group's clubs only) */
        while (c->n > SM_SQUAD_MAX) {            /* (a released SM_F_NEW player: the check again; with
                                                    nnew 0 there is none) */
            if ((e = release(w, c, o))) return e;
            if (w->nnew) fp->newfa = -1;
        }
        for (r = 0; r < SM_ROLES; r++)
            while (c->rc[r] < ROLE_MIN[r]) { if ((e = sign_fa_or_fill(w, c, r, SM_R_ROLE_MIN, o, fp))) return e; (*fills)++; }
        while (c->n < SM_SQUAD_MIN) {
            int k, bt = 1000, br = 0;
            for (k = 0; k < SM_ROLES; k++) {
                int t = c->rc[k] - (int)ROLE_TARGET[k];
                if (t < bt) { bt = t; br = k; }
            }
            if ((e = sign_fa_or_fill(w, c, br, SM_R_SQUAD_MIN, o, fp))) return e;
            (*fills)++;
        }
        while (c->n - c->rc[SM_G] < SM_SQUAD_MIN - ROLE_MIN[SM_G]) {   /* MC 15/11 (h3, c3): 14 outfielders (16 shown,
                                                    2 goalkeeper slots): the outfield role furthest below its target */
            int k, bt = 1000, br = SM_D;
            for (k = 0; k < SM_ROLES; k++)
                if (k != SM_G && c->rc[k] - (int)ROLE_TARGET[k] < bt) { bt = c->rc[k] - (int)ROLE_TARGET[k]; br = k; }
            if ((e = sign_fa_or_fill(w, c, br, SM_R_SQUAD_MIN, o, fp))) return e;
            (*fills)++;
        }
    }
    return SM_OK;
}

typedef struct { const SmWorld *w; const int32_t *age; } SortCtx;

static int cmp_listing(const void *ctx, uint32_t a, uint32_t b)   /* (age < SURPLUS_AGE, q, id) */
{
    const SortCtx *s = ctx;
    const SmPlayer *pa = &s->w->pl[a], *pb = &s->w->pl[b];
    int ya = age_of(s->w, pa) < SM_SURPLUS_AGE, yb = age_of(s->w, pb) < SM_SURPLUS_AGE;
    if (ya != yb) return ya - yb;
    if (pa->q != pb->q) return pa->q < pb->q ? -1 : 1;
    return a < b ? -1 : a > b;
}

static int cmp_byrole(const void *ctx, uint32_t a, uint32_t b)    /* (-q, id) */
{
    const SortCtx *s = ctx;
    const SmPlayer *pa = &s->w->pl[a], *pb = &s->w->pl[b];
    if (pa->q != pb->q) return pa->q > pb->q ? -1 : 1;
    return a < b ? -1 : a > b;
}

/* ---- the role lists: every player but the retired (and SM_F_NEW), per role by (-q, id) (v3i's byrole) -------- */
static int lists_build(SmWorld *w, uint32_t *lst, uint32_t nl[SM_ROLES], SwcArena *a)
{   /* a counting sort by q, descending; records taken in index order, so ties stay by id: (-q, id) exactly */
    uint32_t i, r, q, off, mark = a->used, *at = swc_alloc(a, 4u * SM_ROLES * (SM_Q_MAX16 + 1));
    if (!at) return SM_E_NOMEM;
    for (r = 0; r < SM_ROLES; r++) nl[r] = 0;
    for (i = 0; i < w->np; i++) if (w->pl[i].club != SM_RETIRED && !(w->pl[i].flags & SM_F_NEW)) { nl[w->pl[i].role]++; at[w->pl[i].role * (SM_Q_MAX16 + 1) + w->pl[i].q]++; }
    for (r = 0, off = 0; r < SM_ROLES; r++)
        for (q = SM_Q_MAX16 + 1; q-- > 0;) {
            uint32_t *x = &at[r * (SM_Q_MAX16 + 1) + q], c = *x;
            *x = off;
            off += c;
        }
    for (i = 0; i < w->np; i++) if (w->pl[i].club != SM_RETIRED && !(w->pl[i].flags & SM_F_NEW)) lst[at[w->pl[i].role * (SM_Q_MAX16 + 1) + w->pl[i].q]++] = i;
    swc_reset(a, mark);
    return SM_OK;
}

/* the records from..np-1 (made by a window: none retired, their levels final till the season end) into the lists */
static int lists_add(SmWorld *w, uint32_t from, SwcArena *a)
{
    uint32_t k = w->np - from, mark = a->used, *nw, kr[SM_ROLES] = {0, 0, 0, 0}, no[SM_ROLES], oo[SM_ROLES], i, r, d, n;
    SortCtx sc;
    if (!k) { w->lst_np = w->np; return SM_OK; }
    nw = swc_alloc(a, 4u * k);
    if (!nw) { w->lst_np = 0; return SM_E_NOMEM; }
    sc.w = w; sc.age = 0;
    for (i = from; i < w->np; i++) kr[w->pl[i].role]++;
    for (r = 0, i = 0, n = 0; r < SM_ROLES; r++) { no[r] = i; i += kr[r]; oo[r] = n; n += w->nl[r]; kr[r] = 0; }
    for (i = from; i < w->np; i++) { r = w->pl[i].role; nw[no[r] + kr[r]++] = i; }
    d = n + k;                                   /* merge from the back, in place: the destination never passes the source */
    for (r = SM_ROLES; r-- > 0;) {
        uint32_t *nb = nw + no[r];
        int32_t x = (int32_t)(oo[r] + w->nl[r]) - 1, y = (int32_t)kr[r] - 1;
        hsort(nb, kr[r], cmp_byrole, &sc);
        while (y >= 0) {
            if (x >= (int32_t)oo[r] && cmp_byrole(&sc, w->lst[x], nb[y]) > 0) w->lst[--d] = w->lst[x--];
            else w->lst[--d] = nb[y--];
        }
        while (x >= (int32_t)oo[r]) w->lst[--d] = w->lst[x--];
        w->nl[r] += kr[r];
    }
    w->lst_np = w->np;
    swc_reset(a, mark);
    return SM_OK;
}

__attribute__((noinline)) static uint32_t find_pid(const SmWorld *w, uint32_t pid)    /* pl is in ascending pid order */
{
    uint32_t lo = 0, hi = w->np;
    while (lo < hi) { uint32_t m = (lo + hi) / 2; if (w->pl[m].pid < pid) lo = m + 1; else hi = m; }
    return lo;
}

/* ---- the league driver (oracle_i.SeasonI): the divisions the host does not play ------------------------------- */
static int32_t lg_gdiv(const SmWorld *w, const SmClub *c)       /* the club's global division, -1: none */
{
    if (c->lcountry == SM_NONE16 || c->div < 0 || c->lcountry >= w->nco) return -1;
    return (int32_t)w->co[c->lcountry].d0 + c->div;
}

/* every division's clubs in index order: first[g] .. first[g + 1] - 1 in ids (a counting sort; arena) */
static int lg_index(const SmWorld *w, SwcArena *a, uint16_t **first, uint16_t **ids)
{
    uint32_t i, g;
    uint16_t *f = swc_alloc(a, 2u * (w->ndv + 1u)), *x = swc_alloc(a, 2u * (w->nc ? w->nc : 1u)), *fill;
    if (!f || !x || !(fill = swc_alloc(a, 2u * (w->ndv + 1u)))) return SM_E_NOMEM;
    for (i = 0; i < w->nc; i++) { int32_t d = lg_gdiv(w, &w->cl[i]); if (d >= 0 && d < w->ndv) f[d + 1]++; }
    for (g = 0; g < w->ndv; g++) f[g + 1] = (uint16_t)(f[g + 1] + f[g]);
    for (g = 0; g <= w->ndv; g++) fill[g] = f[g];
    for (i = 0; i < w->nc; i++) { int32_t d = lg_gdiv(w, &w->cl[i]); if (d >= 0 && d < w->ndv) x[fill[d]++] = (uint16_t)i; }
    *first = f; *ids = x;
    return SM_OK;
}

static uint32_t lg_bucket(int32_t d)                              /* the strength gap in quarter points, + BMAX */
{
    int32_t x = d + SM_LG_STEP / 2, b = x >= 0 ? x / SM_LG_STEP : -((-x + SM_LG_STEP - 1) / SM_LG_STEP);
    if (b > SM_LG_BMAX) b = SM_LG_BMAX;
    if (b < -SM_LG_BMAX) b = -SM_LG_BMAX;
    return (uint32_t)(b + SM_LG_BMAX);
}

static uint32_t lg_goals(SwcRng *r, uint32_t lam16, uint32_t p0)  /* SeasonI.goals: Poisson by inverse CDF */
{
    uint32_t u = swc_rng_next(r), k = 0, p = p0, cdf = p0;
    while (u >= cdf && k < SM_LG_KMAX) { k++; p = (uint32_t)(((uint64_t)(p / k) * lam16) >> 16); cdf += p; }
    return k;
}

static int bit_(const uint8_t *b, uint32_t i) { return (b[i >> 3] >> (i & 7u)) & 1; }

/* the countries of a leg / of the tables: cset (NULL: every country), checked against nco; SM_E_ARG if empty */
static int lg_cset(const SmWorld *w, const uint8_t *cset, uint8_t *bits)
{
    uint32_t i, n = 0;
    if (w->nco > SM_MKT_NCO) return SM_E_ARG;
    for (i = 0; i < SM_MKT_NCO / 8; i++) bits[i] = 0;
    for (i = 0; i < SM_MKT_NCO; i++) {
        int in = cset ? bit_(cset, i) : i < w->nco;
        if (!in) continue;
        if (i >= w->nco) return SM_E_ARG;
        bits[i >> 3] |= (uint8_t)(1u << (i & 7u));
        n++;
    }
    return n ? SM_OK : SM_E_ARG;
}

int sm_league_begin(SmWorld *w, SmLeague *L, int leg, const uint8_t *cset)
{
    uint8_t bits[SM_MKT_NCO / 8];
    uint32_t i;
    if (!w || !L || !L->played || !L->row || !L->str || (leg != 0 && leg != 1)) return SM_E_ARG;
    if (w->open >= 2) return SM_E_OPEN;          /* (row 13: window instances between two buyers may stay open) */
    if (L->phase || w->lg_open) return SM_E_STATE;
    if (lg_cset(w, cset, bits)) return SM_E_ARG;
    for (i = 0; i < w->nco; i++)                 /* (a country's leg 1 once, after its leg 0) */
        if (bit_(bits, i) && leg == 1 && (!bit_(L->done[0], i) || bit_(L->done[1], i))) return SM_E_STATE;
    for (i = 0; i < SM_MKT_NCO / 8; i++) {
        if (leg == 0) { L->done[0][i] &= (uint8_t)~bits[i]; L->done[1][i] &= (uint8_t)~bits[i]; }
        L->cset[i] = bits[i];
    }
    for (i = 0; i < w->nc; i++) {                /* its countries' clubs: the rows (leg 0), the strengths now */
        int32_t g = lg_gdiv(w, &w->cl[i]), x[11], k, s = 0;
        if (w->cl[i].lcountry >= w->nco || !bit_(bits, w->cl[i].lcountry)) continue;
        if (leg == 0) for (k = 0; k < 4; k++) L->row[4u * i + (uint32_t)k] = 0;
        L->str[i] = 0;
        if (g < 0 || g >= w->ndv || L->played[g]) continue;
        xi(w, &w->cl[i], x);
        for (k = 0; k < 11; k++) s += x[k];
        L->str[i] = (uint16_t)s;
    }
    L->phase = 1; L->leg = (uint8_t)leg; L->pad0 = 0; L->pad = 0; L->next = 0; L->pad2 = 0;
    w->lg_open = 1;
    return SM_OK;
}

int sm_league_step(SmWorld *w, SmLeague *L, uint32_t budget, SwcArena *a)
{
    uint32_t mark, ran = 0, g, i;
    uint16_t *first, *ids;
    int e;
    if (!w || !L || !a || !L->played || !L->row || !L->str) return SM_E_ARG;
    if (L->phase != 1 || !w->lg_open) return SM_E_STATE;
    mark = a->used;
    if ((e = lg_index(w, a, &first, &ids))) goto out;
    for (g = L->next; g < w->ndv; g++) {
        const uint16_t *c = ids + first[g];
        uint32_t n = (uint32_t)first[g + 1] - first[g], cost = n * (n - 1) / 2, i, j;
        SwcRng r;
        if (L->played[g] || n < 2 || !bit_(L->cset, w->dv[g].country)) continue;
        if (budget && ran && ran + cost > budget) break;
        stream(&r, w, "lg", (uint32_t)L->leg << 16 | c[0]);
        for (i = 0; i < n; i++) for (j = i + 1; j < n; j++) {
            uint32_t h = L->leg ? c[j] : c[i], v = L->leg ? c[i] : c[j], b, gh, ga, t;
            int16_t *rh = L->row + 4u * h, *rv = L->row + 4u * v;
            b = lg_bucket((int32_t)L->str[h] - (int32_t)L->str[v]);
            gh = lg_goals(&r, sm_lg_lamh16[b], sm_lg_p0h[b]);
            ga = lg_goals(&r, sm_lg_lama16[b], sm_lg_p0a[b]);
            t = gh > ga ? 3u : gh == ga ? 1u : 0u;
            rh[0]++; rh[1] = (int16_t)(rh[1] + t); rh[2] = (int16_t)(rh[2] + (int32_t)gh - (int32_t)ga); rh[3] = (int16_t)(rh[3] + gh);
            t = ga > gh ? 3u : gh == ga ? 1u : 0u;
            rv[0]++; rv[1] = (int16_t)(rv[1] + t); rv[2] = (int16_t)(rv[2] + (int32_t)ga - (int32_t)gh); rv[3] = (int16_t)(rv[3] + ga);
        }
        ran += cost;
    }
    L->next = (uint16_t)g;
    if (g >= w->ndv) {
        for (i = 0; i < SM_MKT_NCO / 8; i++) L->done[L->leg][i] |= L->cset[i];
        L->phase = 0; w->lg_open = 0; e = SM_OK;
    }
    else e = SM_MORE;
out:
    swc_reset(a, mark);
    return e;
}

int sm_league_tables(const SmWorld *w, const SmLeague *L, const uint8_t *cset, SmTable *t, uint16_t *rows,
                     uint32_t *nt, SwcArena *a)
{
    uint8_t bits[SM_MKT_NCO / 8];
    uint32_t mark, g, k = 0, nr = 0;
    uint16_t *first, *ids;
    uint32_t *tie;
    int e;
    if (!w || !L || !t || !rows || !nt || !a || !L->played || !L->row || lg_cset(w, cset, bits)) return SM_E_ARG;
    if (L->phase) return SM_E_STATE;
    for (g = 0; g < w->nco; g++)                 /* (both legs of every country) */
        if (bit_(bits, g) && (!bit_(L->done[0], g) || !bit_(L->done[1], g))) return SM_E_STATE;
    mark = a->used;
    if ((e = lg_index(w, a, &first, &ids))) goto out;
    if (!(tie = swc_alloc(a, 4u * (w->nc ? w->nc : 1u)))) { e = SM_E_NOMEM; goto out; }
    for (g = 0; g < w->ndv; g++) {
        uint16_t *c = ids + first[g];
        uint32_t n = (uint32_t)first[g + 1] - first[g], i, j;
        SwcRng r;
        if (L->played[g] || n < 2 || !bit_(bits, w->dv[g].country)) continue;
        stream(&r, w, "lgt", c[0]);
        for (i = 0; i < n; i++) tie[c[i]] = swc_rng_next(&r);
        for (i = 1; i < n; i++) {                /* points, goal difference, goals for, the draw: descending; index */
            uint16_t x = c[i];
            const int16_t *rx = L->row + 4u * x;
            for (j = i; j > 0; j--) {
                const int16_t *ry = L->row + 4u * c[j - 1];
                int before = rx[1] != ry[1] ? rx[1] > ry[1] : rx[2] != ry[2] ? rx[2] > ry[2] : rx[3] != ry[3] ?
                             rx[3] > ry[3] : tie[x] != tie[c[j - 1]] ? tie[x] > tie[c[j - 1]] : x < c[j - 1];
                if (!before) break;
                c[j] = c[j - 1];
            }
            c[j] = x;
        }
        t[k].country = w->dv[g].country; t[k].local = w->dv[g].local; t[k].n = (uint16_t)n; t[k].rows = rows + nr;
        for (i = 0; i < n; i++) {
            rows[nr++] = c[i];
            rows[nr++] = (uint16_t)L->row[4u * c[i] + 1];
            rows[nr++] = (uint16_t)L->row[4u * c[i]];
        }
        k++;
    }
    *nt = k;
out:
    swc_reset(a, mark);
    return e;
}

int sm_compact(SmWorld *w, uint32_t *dropped)
{
    uint32_t i, j, n = 0, nlst = 0, r, gone;
    int lists;
    if (!w) return SM_E_ARG;
    if (w->open >= 2) return SM_E_OPEN;          /* (row 13, MC 22/11 Q2: with instances open only between two buyers -
                                                    order / cap / need hold no player index) */
    lists = w->lst && w->lst_np == w->np;
    for (r = 0; r < SM_ROLES; r++) nlst += w->nl[r];
    for (i = 0; i < w->nc; i++) for (j = 0; j < w->cl[i].n; j++) w->cl[i].players[j] = w->pl[w->cl[i].players[j]].pid;
    if (lists) for (i = 0; i < nlst; i++) w->lst[i] = w->pl[w->lst[i]].pid;
    for (i = 0; i < w->np; i++) if (w->pl[i].club != SM_RETIRED) w->pl[n++] = w->pl[i];
    gone = w->np - n;
    w->np = n;
    for (i = 0; i < w->nc; i++) for (j = 0; j < w->cl[i].n; j++) w->cl[i].players[j] = find_pid(w, w->cl[i].players[j]);
    if (lists) { for (i = 0; i < nlst; i++) w->lst[i] = find_pid(w, w->lst[i]); w->lst_np = w->np; }
    else w->lst_np = 0;
    if (dropped) *dropped = gone;
    return SM_OK;
}

/* the season end's last pass (MC 15/11 c): a club's next youth player's role, or -1 (none needed): a role below
   ROLE_MIN (G D M A order, SM_R_ROLE_MIN); then, short of SM_SQUAD_MIN players or of SM_SQUAD_MIN - ROLE_MIN G
   outfielders (h3: 16 shown, 2 goalkeeper slots), the outfield role with the lowest rc - ROLE_TARGET, ties by role
   order (SM_R_SQUAD_MIN) */
#ifndef SM_SE_FILL_LIMIT
#define SM_SE_FILL_LIMIT SM_SE_FILL_MAX         /* (a test build pokes it: -DSM_SE_FILL_LIMIT=0, the stop path) */
#endif
static int fill_need(const SmClub *c, int *why)
{
    int k, bt = 1000, br = -1;
    for (k = 0; k < SM_ROLES; k++)
        if (c->rc[k] < ROLE_MIN[k]) { *why = SM_R_ROLE_MIN; return k; }
    if (c->n >= SM_SQUAD_MIN && c->n - c->rc[SM_G] >= SM_SQUAD_MIN - ROLE_MIN[SM_G]) return -1;
    for (k = 0; k < SM_ROLES; k++)
        if (k != SM_G && c->rc[k] - (int)ROLE_TARGET[k] < bt) { bt = c->rc[k] - (int)ROLE_TARGET[k]; br = k; }
    *why = SM_R_SQUAD_MIN;
    return br;
}

uint32_t sm_room(const SmWorld *w, int what)
{
    uint32_t i, r, n = 0;
    if (what == 2) return (uint32_t)(SM_YOUTH_MIN + SM_YOUTH_N - 1) * w->nc + SM_SE_FILL_LIMIT;   /* (+ the fills' reserve) */
    if (what == SM_ROOM_NOTE_NEW) return SM_NOTE_NEW_MAX;
    for (i = 0; i < w->nc; i++) {                /* fix_squads' fills: the role minima, the squad minimum, the outfielders */
        const SmClub *c = &w->cl[i];
        uint32_t f = 0;
        if (is_human(w, i)) continue;
        uint32_t fo = 0;
        for (r = 0; r < SM_ROLES; r++) if (c->rc[r] < ROLE_MIN[r]) { f += ROLE_MIN[r] - c->rc[r]; if (r != SM_G) fo += ROLE_MIN[r] - c->rc[r]; }
        if (c->n + f < SM_SQUAD_MIN) f = SM_SQUAD_MIN - c->n;
        if (c->n - c->rc[SM_G] + fo < SM_SQUAD_MIN - ROLE_MIN[SM_G])      /* (+ the outfielders, c3: at most) */
            f += SM_SQUAD_MIN - ROLE_MIN[SM_G] - (c->n - c->rc[SM_G] + fo);
        n += f;
    }
    return n;
}

typedef struct { uint32_t khi, klo, idx; } Buyer;   /* (the u64 key as two u32: the arena aligns to 4 only) */

/* SmNeed.lo (i16): lo25 - NEED_BELOW16 >= -NEED_BELOW16, q16 + upgrade + satiation <= the max below */
typedef char sm_assert_need_lo[SM_Q_MAX16 + SM_UPGRADE16_MAX + SM_SATIATION16 * SM_SATIATION_MAX <= 32767
                               && SM_NEED_BELOW16 <= 32768 ? 1 : -1];

static uint32_t needs(const SmWorld *w, const SmClub *c, int32_t lo25, SmNeed *out)
{
    const SmProfile *pf = &sm_profiles[w->profile];
    uint32_t n = 0, r, i, j, nu = 0;
    int32_t um;
    struct { int32_t q; uint8_t rank, role; } ups[11], t;
    for (r = 0; r < SM_ROLES; r++) {
        int k = (int)TARGETS[r] - c->rc[r];
        while (k-- > 0) { out[n].role = (uint8_t)r; out[n].lo = (int16_t)(lo25 - SM_NEED_BELOW16); out[n].why = SM_R_NEED; n++; }
    }
    for (r = 0; r < SM_ROLES; r++) {
        uint16_t q[SM_SQUAD_CAP];
        uint32_t m = 0;
        for (i = 0; i < c->n; i++) if (w->pl[c->players[i]].role == r) q[m++] = w->pl[c->players[i]].q;
        sort_desc_u16(q, m);
        for (i = 0; i < m && i < XI[r]; i++) { ups[nu].q = q[i]; ups[nu].rank = ROLE_RANK[r]; ups[nu].role = (uint8_t)r; nu++; }
    }
    for (i = 1; i < nu; i++) {                   /* (q, rank) ascending */
        t = ups[i];
        for (j = i; j > 0 && (ups[j - 1].q > t.q || (ups[j - 1].q == t.q && ups[j - 1].rank > t.rank)); j--) ups[j] = ups[j - 1];
        ups[j] = t;
    }
    um = pf->upgrade16 + SM_SATIATION16 * (c->streak < SM_SATIATION_MAX ? c->streak : SM_SATIATION_MAX);
    for (i = 0; i < nu; i++) { out[n].role = ups[i].role; out[n].lo = (int16_t)(ups[i].q + um); out[n].why = SM_R_UPGRADE; n++; }
    return n;
}

static uint32_t bisect(const uint32_t *lst, uint32_t n, const SmWorld *w, int32_t x, int right)
{   /* over the ascending -q of lst */
    uint32_t lo = 0, hi = n;
    while (lo < hi) {
        uint32_t mid = (lo + hi) / 2;
        int32_t nq = -(int32_t)w->pl[lst[mid]].q;
        if (nq < x || (right && nq == x)) lo = mid + 1; else hi = mid;
    }
    return lo;
}

/* Floyd's set, kept by the window: a slot is in use when its generation is the call's (no clearing per call) */
typedef struct { uint32_t val[SM_FLOYD_SLOTS], gen[SM_FLOYD_SLOTS], g; } Floyd;

/* the candidates of a role list's band [i0, i0 + n): all of it, or Floyd's CANDIDATES distinct of n (v3i: then
   ascending - here in draw order: the callers sort only their ties) */
static uint32_t sample(SwcRng *rng, Floyd *fl, uint32_t i0, uint32_t n, uint32_t *idx)
{
    uint32_t i, j, ni = 0;
    if (n <= SM_CANDIDATES) {
        for (i = 0; i < n; i++) idx[ni++] = i0 + i;
        return ni;
    }
    if (++fl->g == 0) { for (i = 0; i < SM_FLOYD_SLOTS; i++) fl->gen[i] = 0; fl->g = 1; }
    for (j = n - SM_CANDIDATES; j < n; j++) {
        uint32_t t = swc_rng_below(rng, j + 1), h = (t * 2654435761u) >> (32 - SM_FLOYD_BITS), x;
        while (fl->gen[h] == fl->g && fl->val[h] != t) h = (h + 1) & (SM_FLOYD_SLOTS - 1);
        x = fl->gen[h] == fl->g ? j : t;         /* (t taken: j, which is new - every value so far is < j) */
        if (x == j) {
            h = (j * 2654435761u) >> (32 - SM_FLOYD_BITS);
            while (fl->gen[h] == fl->g) h = (h + 1) & (SM_FLOYD_SLOTS - 1);
        }
        fl->gen[h] = fl->g; fl->val[h] = x;
        idx[ni++] = i0 + x;
    }
    return ni;
}

/* v3i's find: CANDIDATES of the role list's [lo, hi] band (all of it, or Floyd's sample), then the best level among
   those a club can buy (the home market first, with HOME_BIAS), ties by a draw in list order. One scan keeps both
   bests (the home set is a part of the whole), the same sets and draws as v3i's two passes. */
static int find(SmWorld *w, SwcRng *rng, SmClub *c, int role, int32_t lo, int32_t hi, const uint32_t *lst,
                uint32_t nl, Floyd *fl, uint32_t *pick, int32_t *price_out)
{
    enum { A = 0, H = 1 };                       /* the best of all, the best of the home market */
    const SmProfile *pf = &sm_profiles[w->profile];
    uint32_t i0 = bisect(lst, nl, w, -hi, 0), i1 = bisect(lst, nl, w, -lo, 1), n, idx[SM_CANDIDATES], ni, i;
    uint32_t bi[2][SM_CANDIDATES], bp[2][SM_CANDIDATES], nb[2] = {0, 0}, k, m;
    int32_t bpr[2][SM_CANDIDATES], bq[2] = {-1, -1};
    int16_t me = (int16_t)(c - w->cl);
    int home_first, g;
    if (i1 <= i0) return 0;
    n = i1 - i0;
    ni = sample(rng, fl, i0, n, idx);
    home_first = chance(rng, SM_HOME_BIAS16);
    for (i = 0; i < ni; i++) {
        uint32_t pid = lst[idx[i]];
        const SmPlayer *p = &w->pl[pid];
        int32_t q = p->q, price;
        int home;
        if (q < bq[home_first ? H : A]) continue;   /* (below every best that counts: enters none) */
        if (p->club == SM_RETIRED || p->club == me || (p->flags & SM_F_MOVED) || (p->club >= 0 && human_i(w, (uint32_t)p->club))
            || on_loan(p)) continue;             /* (4.3: a loaned player is never sold - no loan of a loan) */
        if (p->club == SM_FA) {
            price = val(w, p) * SM_PRICE_FREE256 >> 8;
            home = 1;                            /* (a free agent is in the home pass too) */
        } else {
            const SmClub *s = &w->cl[p->club];
            if (s->n <= SM_SQUAD_MIN || s->rc[role] <= ROLE_MIN[role] ||
                (role != SM_G && s->n - s->rc[SM_G] <= SM_SQUAD_MIN - ROLE_MIN[SM_G])) continue;   /* (c3: nor of the
                                                    14 outfielders - a sale never opens a shortfall) */
            if (p->flags & SM_F_LISTED) price = val(w, p) * SM_PRICE_LISTED256 >> 8;
            else if (s->sold_starters < pf->sell_starters && (s->income < c->income || s->streak >= SM_EXODUS_STREAK))
                price = val(w, p) * SM_PRICE_UNLISTED256 >> 8;
            else continue;
            home = s->home == c->home;
            if (!home) price = price * SM_PRICE_FOREIGN256 >> 8;
        }
        if (price > c->cash) continue;
        for (g = A; g <= H; g++) {
            if (g == H && (!home_first || !home)) continue;
            if (q > bq[g]) { nb[g] = 0; bq[g] = q; }
            if (q == bq[g]) { bi[g][nb[g]] = idx[i]; bp[g][nb[g]] = pid; bpr[g][nb[g]] = price; nb[g]++; }
        }
    }
    g = home_first && nb[H] ? H : A;
    if (!nb[g]) return 0;
    for (k = 1; k < nb[g]; k++) {                /* the ties in list order, as v3i's ascending scan */
        uint32_t xi_ = bi[g][k], xp = bp[g][k];
        int32_t xr = bpr[g][k];
        for (m = k; m > 0 && bi[g][m - 1] > xi_; m--) {
            bi[g][m] = bi[g][m - 1]; bp[g][m] = bp[g][m - 1]; bpr[g][m] = bpr[g][m - 1];
        }
        bi[g][m] = xi_; bp[g][m] = xp; bpr[g][m] = xr;
    }
    k = swc_rng_below(rng, nb[g]);
    *pick = bp[g][k];
    *price_out = bpr[g][k];
    return 1;
}

static int transfer(SmWorld *w, uint32_t pid, SmClub *c, int32_t price, int kind, int why, SmMoves *o)
{
    SmPlayer *p = &w->pl[pid];
    int e;
    if (c->n >= SM_SQUAD_CAP) return SM_E_STATE;
    if (w->loans) p->fa_since = (uint16_t)w->season;   /* (4.3 FIFA loans: a new registration, either branch) */
    if (p->club == SM_FA) {
        add(w, c, pid);
        c->cash -= price;
        c->arrivals++;
        p->club = (int16_t)(c - w->cl); p->flags |= SM_F_MOVED;
        e = moves_add(o, w, kind == 0 ? SM_K_SUMMER_FREE : SM_K_WINTER_FREE, why, pid, SM_FA, p->club, price);
    } else {
        SmClub *s = &w->cl[p->club];
        int32_t from = p->club;
        if (!(p->flags & SM_F_LISTED)) s->sold_starters++;
        rem(w, s, pid);
        add(w, c, pid);
        s->cash += price;
        c->cash -= price;
        c->arrivals++;
        p->club = (int16_t)(c - w->cl);
        e = moves_add(o, w, kind == 0 ? SM_K_SUMMER : SM_K_WINTER, why | (p->flags & SM_F_LISTED ? (int)SM_MV_LISTED : 0),
                      pid, from, p->club, price);
        p->flags = (uint8_t)((p->flags & ~SM_F_LISTED) | SM_F_MOVED);
    }
    if (e) return e;
    if (c->n > SM_SQUAD_MAX) return release(w, c, o);
    return SM_OK;
}

/* ---- 4.3 loans (engine step 2: oracle_i loan_try / loan_ok / loan_keep / loan_dev / loan_new / loan_settle) ------ */
static int in_list(const uint32_t *v, uint32_t n, uint32_t x);

/* the per-step counts the loans read, from the records (MC 22/11 Q-L5): the over-21 live loans out of / into each
   club, and each lender's records of this instance (unarmed, the borrower in its group, SM_LK_VOID ones too: the
   oracle's win.lent). Built at the step's first loan question, then kept up to date by loan_new. */
typedef struct { uint8_t *out, *in, *lent; } LnCtx;

static int ln_ctx(const SmWorld *w, const SmWin *s, LnCtx *x, SwcArena *a)
{
    uint32_t i;
    if (x->out) return SM_OK;
    if (!(x->out = swc_alloc(a, 3u * w->nc))) return SM_E_NOMEM;
    x->in = x->out + w->nc, x->lent = x->in + w->nc;
    for (i = 0; i < 3u * w->nc; i++) x->out[i] = 0;
    for (i = 0; i < w->nln; i++) {
        const SmLoan *l = &w->ln[i];
        if (!(l->kind & (SM_LK_VOID | SM_LK_YOUNG))) x->out[l->parent]++, x->in[l->borrower]++;   /* (<= the caps: u8) */
        if (!(l->kind & SM_LK_ARMED) && in_grp(s, &w->cl[l->borrower])) x->lent[l->parent]++;   /* (<= LEND_WIN + the
                                                    VOID ones of the instance: u8) */
    }
    return SM_OK;
}

#ifdef SM_CHECKS
/* host tests only (loans 2b, MC 24/11 (b)): SM_LOAN_LEND_WIN's answer for lender club in instance s - 1 it may lend
   again, 0 its instance's records (SM_LK_VOID tombstones included) reached the limit; < 0 an error */
int sm_loan_lend_open(const SmWorld *w, const SmWin *s, uint32_t club, SwcArena *a)
{
    LnCtx x = { 0, 0, 0 };
    uint32_t mark = a->used;
    int r;
    if (club >= w->nc) return SM_E_ARG;
    if ((r = ln_ctx(w, s, &x, a))) return r;
    r = x.lent[club] < SM_LOAN_LEND_WIN;
    swc_reset(a, mark);
    return r;
}
#endif

__attribute__((noinline)) static int32_t xi_sum(const SmWorld *w, const SmClub *c)
{
    int32_t x[11], t = 0;
    uint32_t i;
    xi(w, c, x);
    for (i = 0; i < 11; i++) t += x[i];
    return t;
}

static int lv_depth(const SmWorld *w, const SmClub *c)   /* the level key's depth in its league country, -1: none */
{
    const SmCountry *co;
    uint32_t L;
    if (c->lcountry >= w->nco) return -1;
    co = &w->co[c->lcountry];
    for (L = 0; L < co->nl; L++) if (w->lv[co->l0 + L].key == c->level) return (int)L;
    return -1;
}

/* RSTP art. 10 para 7 (FIFA-exact, MC 26/11; oracle_i loan_free): outside the 6 / 6 of both clubs iff 21 or younger
   by the end of parent s's season - his age in the career season that end belongs to (s's league country: c6 + 1; no
   league or no C6: this season; the ages' year frozen with AGEING NO) - AND club-trained with s (an approximation,
   option A: >= SM_LOAN_TRAINED seasons since his registration there began = fa_since at a club; a loan's return restarts
   it, so seasons before a loan are not counted). The caller has p at s, not on loan. */
static int loan_free(const SmWorld *w, const SmClub *s, const SmPlayer *p)
{
    uint32_t cs_e = w->season;
    if (w->c6 && s->lcountry < w->nco) cs_e = w->season + 1u - (uint8_t)(w->season - w->c6[s->lcountry]);
    return age_y(w, cs_e) - p->born <= SM_LOAN_AGE_FREE && (int32_t)w->season - (int32_t)p->fa_since >= SM_LOAN_TRAINED;
}

/* RSTP art. 10 para 8 (MC 26/11): the live loans (not SM_LK_VOID, any age, any kind, no season) of each pair with
   club k: by_parent 0 -> v[parent] of the loans into k, 1 -> v[borrower] of the loans out of k. nc bytes from a, the
   caller resets them (u8: a pair never holds 256 live loans - a borrower's squad is under SM_SQUAD_CAP) */
static uint8_t *ln_pairs(const SmWorld *w, uint32_t k, int by_parent, SwcArena *a)
{
    uint8_t *v = swc_alloc(a, w->nc);
    const SmLoan *l = w->ln, *e = l + w->nln;
    uint32_t i;
    if (!v) return 0;
    for (i = 0; i < w->nc; i++) v[i] = 0;
    for (; l < e; l++) {
        uint32_t me = by_parent ? l->parent : l->borrower;
        if (me == k && !(l->kind & SM_LK_VOID)) v[l->parent ^ l->borrower ^ me]++;
    }
    return v;
}

/* the caps of one loan (oracle_i loan_caps_ok): the pair's live loans (any age) under SM_LOAN_PAIR_MAX, then the 6 / 6
   of both clubs unless free */
static int loan_caps(uint32_t pair, uint32_t out, uint32_t in, int isfree)
{ return pair < SM_LOAN_PAIR_MAX && (isfree || (out < SM_LOAN_OUT_MAX && in < SM_LOAN_IN_MAX)); }

#ifdef SM_CHECKS
/* host tests only (FIFA-exact loans, MC 26/11): a loan of player index pi from club s to club c - bit 0 the caps hold,
   bit 1 loan_free; < 0 an error. The counts from the records, as ln_ctx / ln_pairs give them to loan_try. */
int sm_loan_caps(const SmWorld *w, uint32_t pi, uint32_t s, uint32_t c, SwcArena *a)
{
    uint32_t mark, i, out = 0, in = 0;
    uint8_t *pair;
    int fr, r;
    if (!w || !a || pi >= w->np || s >= w->nc || c >= w->nc || s == c) return SM_E_ARG;
    mark = a->used;
    if (!(pair = ln_pairs(w, c, 0, a))) return SM_E_NOMEM;
    for (i = 0; i < w->nln; i++)
        if (!(w->ln[i].kind & (SM_LK_VOID | SM_LK_YOUNG))) out += w->ln[i].parent == s, in += w->ln[i].borrower == c;
    fr = loan_free(w, &w->cl[s], &w->pl[pi]);
    r = loan_caps(pair[s], out, in, fr);
    swc_reset(a, mark);
    return r | fr << 1;
}
#endif

/* L5 (MC 23/11): club c never lends player x - its XI, or its best SM_LOAN_KEEP_BEST by (q, id) */
static int loan_keep(const SmWorld *w, const SmClub *c, uint32_t x)
{
    uint32_t ids[11], n = xi_ids(w, c, ids), i, k = 0;
    if (in_list(ids, n, x)) return 1;
    for (i = 0; i < c->n; i++) {
        uint32_t y = c->players[i];
        if (w->pl[y].q > w->pl[x].q || (w->pl[y].q == w->pl[x].q && y > x)) k++;
    }
    return k < SM_LOAN_KEEP_BEST;
}

/* L1' + L4: lender s may lend to borrower c (xc: c's XI sum) - s has lent fewer than SM_LOAN_LEND_WIN (lent) in this
   instance; c's XI weaker than s's; not both in one top flight with c in its top half last season (that level's) */
static int loan_ok(const SmWorld *w, uint32_t lent, const SmClub *s, const SmClub *c, int32_t xc)
{
    uint32_t pl = c->place & SM_PLACE_MASK;
    if (lent >= SM_LOAN_LEND_WIN || xc >= xi_sum(w, s)) return 0;
    return !(s->level == c->level && lv_depth(w, c) == 0 && !(c->place & (SM_PLACE_UP | SM_PLACE_DOWN)) && c->nplace
             && 2u * pl < c->nplace);
}

/* the lender s at its minima for a loan of a role-`role` player: its squad, that role (>= SM_LOAN_ROLE_KEEP), its
   outfielders (c3) */
static int lend_min(const SmClub *s, int role)
{
    return s->n <= SM_SQUAD_MIN || s->rc[role] <= (ROLE_MIN[role] > SM_LOAN_ROLE_KEEP ? ROLE_MIN[role] : SM_LOAN_ROLE_KEEP)
           || (role != SM_G && s->n - s->rc[SM_G] <= SM_SQUAD_MIN - ROLE_MIN[SM_G]);
}

static int ln_room(SmWorld *w)
{
#ifndef SM_RED_LNROOM                            /* (the host's red twin, loans 2b: no cap check - the table overflows) */
    if (w->ln && w->nln < w->ln_cap) return 1;
#else
    if (w->ln) return 1;
#endif
    if (w->ln_full < 0xFFFFu) w->ln_full++;
    return 0;
}

/* a loan of player x from parent s to borrower c: the record, the move, the squads */
static int loan_new(SmWorld *w, const SmWin *win, LnCtx *x, uint32_t pi, SmClub *s, SmClub *c, uint32_t kind,
                    uint32_t cond, uint32_t arg, int32_t price, int isfree, int32_t fee, int why, SmMoves *o)
{
    SmPlayer *p = &w->pl[pi];
    SmLoan rec;
    uint32_t si = (uint32_t)(s - w->cl), ci = (uint32_t)(c - w->cl);
    int e;
    if (c->n >= SM_SQUAD_CAP) return SM_E_STATE;
    if ((e = sm_loan_pack(&rec, p->pid, si, ci, kind | ((win->wno >> 1) & 3u) << 2 | (isfree ? SM_LK_YOUNG : 0u), cond,
                          arg, 0, price)))
        return e;                            /* (a value past its 12-B field: nothing changed, MC 24/11 (c)) */
    rem(w, s, pi);
    add(w, c, pi);
    s->cash += fee;
    c->cash -= fee;
    c->arrivals++;
    p->club = (int16_t)ci;
    p->flags = (uint8_t)((p->flags & ~SM_F_LISTED) | SM_F_MOVED);
    p->fa_since = SM_FA_LOAN;
    w->ln[w->nln++] = rec;
    x->lent[si]++;
    if (!isfree) x->out[si]++, x->in[ci]++;
    if ((e = moves_add(o, w, SM_K_LOAN, why, pi, (int32_t)si, (int32_t)ci, fee))) return e;
    return c->n > SM_SQUAD_MAX ? release(w, c, o) : SM_OK;
}

static int32_t loan_price4(int64_t v) { v = (v + 2) >> 2; return (int32_t)(v < 65535 ? v : 65535) << 2; }

/* buyer c's role need no buy filled (or a cash-poor one, lever b) asks for a loan: players of the role in [lo, hi]
   at other CPU clubs (CANDIDATES of the band, as find), not moved in this window, not on loan, the lender keeping
   its minima, >= SM_LOAN_ROLE_KEEP of the role and its XI + best 16, loan_ok, the caps (FIFA-exact, MC 26/11: the
   pair's SM_LOAN_PAIR_MAX live loans at any age, the 6 / 6 unless loan_free); the young (<= SM_LOAN_AGE_FREE now: no
   fee, STRAIGHT) first, then the best q, ties by the window's stream; kind and condition by the same stream. 1: a
   loan made */
static int loan_try(SmWorld *w, SmWin *win, LnCtx *x, SmClub *c, int role, int32_t lo, int32_t hi, const uint32_t *lst,
                    uint32_t nl, Floyd *fl, SmMoves *o, SwcArena *a)
{
    uint32_t i0, i1, idx[SM_CANDIDATES], ni, i, k, m, bi[SM_CANDIDATES], nb = 0, mark;
    uint32_t kind = SM_LOAN_STRAIGHT, cond = SM_LC_NONE, arg = 0;
    int32_t bfee[SM_CANDIDATES], bq = -1, xc, fee;
    uint8_t *pair = 0;
    int by = -1, young, isfree, e;
    int16_t me = (int16_t)(c - w->cl);
    if (!ln_room(w)) return 0;
    i0 = bisect(lst, nl, w, -hi, 0), i1 = bisect(lst, nl, w, -lo, 1);
    if (i1 <= i0) return 0;
    ni = sample(&win->rng, fl, i0, i1 - i0, idx);
    if ((e = ln_ctx(w, win, x, a))) return e;
    mark = a->used;                              /* (after ln_ctx: its arrays stay for the step) */
    xc = xi_sum(w, c);
    for (i = 0; i < ni; i++) {
        uint32_t pi = lst[idx[i]];
        const SmPlayer *p = &w->pl[pi];
        const SmClub *s;
        if (p->club < 0 || p->club == me || (p->flags & SM_F_MOVED) || human_i(w, (uint32_t)p->club) || on_loan(p))
            continue;
        s = &w->cl[p->club];
        if (lend_min(s, role) || loan_keep(w, s, pi) || !loan_ok(w, x->lent[p->club], s, c, xc))
            continue;
        if (!pair && !(pair = ln_pairs(w, (uint32_t)me, 0, a))) return SM_E_NOMEM;   /* (into c, by parent) */
        isfree = loan_free(w, s, p);
        if (!loan_caps(pair[p->club], x->out[p->club], x->in[me], isfree)) continue;
        young = age_of(w, p) <= SM_LOAN_AGE_FREE;   /* (L2: no fee, STRAIGHT, first choice - the age now, as before) */
        fee = young ? 0 : (int32_t)((int64_t)val(w, p) * SM_LOAN_FEE256 >> 8);
        if (fee > c->cash) continue;
        if (young > by || (young == by && (int32_t)p->q > bq)) { nb = 0; by = young; bq = p->q; }
        if (young == by && (int32_t)p->q == bq) { bi[nb] = idx[i]; bfee[nb] = fee; nb++; }
    }
    swc_reset(a, mark);
    if (!nb) return 0;
    for (k = 1; k < nb; k++) {                   /* (the ties in list order) */
        uint32_t t = bi[k];
        int32_t tf = bfee[k];
        for (m = k; m > 0 && bi[m - 1] > t; m--) { bi[m] = bi[m - 1]; bfee[m] = bfee[m - 1]; }
        bi[m] = t; bfee[m] = tf;
    }
    k = nb > 1 ? swc_rng_below(&win->rng, nb) : 0;
    {
        uint32_t pi = lst[bi[k]], r = by ? 65535u : swc_rng_below(&win->rng, 65536u);   /* (L2: a young one STRAIGHT) */
        int32_t price = 0;
        if (r < SM_LOAN_OC16) {
            kind = SM_LOAN_OBLIG_COND;
            cond = swc_rng_below(&win->rng, 2u) && c->nplace ? SM_LC_PLACE : SM_LC_STAY_UP;
            if (cond == SM_LC_PLACE) arg = c->nplace / 2u > 1u ? c->nplace / 2u : 1u;
        } else if (r < SM_LOAN_OC16 + SM_LOAN_RIGHT16) kind = SM_LOAN_RIGHT;
        if (kind) price = loan_price4((int64_t)val(w, &w->pl[pi]) * SM_LOAN_BUY256 >> 8);
        e = loan_new(w, win, x, pi, &w->cl[w->pl[pi].club], c, kind, cond, arg, price,
                     loan_free(w, &w->cl[w->pl[pi].club], &w->pl[pi]), bfee[k],
                     SM_R_STRAIGHT + (int)kind, o);
    }
    return e ? e : 1;
}

/* MC 22/11 development loan: buyer c with more than SM_LOAN_DEV_YOUNG players <= SM_LOAN_AGE_FREE outside its XI
   and best 16 (not on loan, not moved) lends its best one (q, then the lowest id) to a CPU club of a lower level of
   its own league country in the instance's group, with a squad slot and that role under its target, loan_ok; the
   borrower drawn from the instance's stream among them in index order, the caps holding (FIFA-exact, MC 26/11: the
   pair's SM_LOAN_PAIR_MAX always, the 6 / 6 unless loan_free). STRAIGHT, no fee. */
static int loan_dev(SmWorld *w, SmWin *win, LnCtx *x, SmClub *c, SmMoves *o, SwcArena *a)
{
    uint32_t i, ny = 0, best = 0xFFFFFFFFu, nb = 0, k = 0, role, mark, ci = (uint32_t)(c - w->cl), to = 0xFFFFFFFFu;
    uint8_t *pair;
    int d, e, isfree;
    int32_t xc;
    if (is_human(w, (uint32_t)(c - w->cl)) || c->lcountry >= w->nco || !ln_room(w)) return 0;
    for (i = 0; i < c->n; i++) {
        uint32_t y = c->players[i];
        const SmPlayer *p = &w->pl[y];
        if (on_loan(p) || (p->flags & SM_F_MOVED) || age_of(w, p) > SM_LOAN_AGE_FREE || loan_keep(w, c, y)) continue;
        ny++;
        if (best == 0xFFFFFFFFu || p->q > w->pl[best].q || (p->q == w->pl[best].q && y < best)) best = y;
    }
    if (ny <= SM_LOAN_DEV_YOUNG) return 0;
    if ((e = ln_ctx(w, win, x, a))) return e;
    role = w->pl[best].role;
    if (c->n <= SM_SQUAD_MIN || c->rc[role] <= (ROLE_MIN[role] > SM_LOAN_ROLE_KEEP ? ROLE_MIN[role] : SM_LOAN_ROLE_KEEP)
        || x->lent[c - w->cl] >= SM_LOAN_LEND_WIN)
        return 0;
    d = lv_depth(w, c);
    xc = xi_sum(w, c);
    isfree = loan_free(w, c, &w->pl[best]);
    mark = a->used;
    if (!(pair = ln_pairs(w, ci, 1, a))) return SM_E_NOMEM;   /* (out of c, by borrower) */
    for (k = 0; k < 2 && to == 0xFFFFFFFFu; k++) {   /* (count them, then the drawn one) */
        uint32_t want = 0, n = 0;
        if (k) { if (!nb) break; want = nb > 1 ? swc_rng_below(&win->rng, nb) : 0; }
        for (i = 0; i < w->nc; i++) {
            SmClub *b = &w->cl[i];
            if (b->home != c->home || is_human(w, i) || !in_grp(win, b) || b->lcountry != c->lcountry || lv_depth(w, b) <= d
                || b->n >= SM_SQUAD_MAX || b->rc[role] >= TARGETS[role] || xi_sum(w, b) >= xc)
                continue;                        /* (loan_ok(c, b): the lent limit checked above; b never c's level) */
            if (!loan_caps(pair[i], x->out[ci], x->in[i], isfree)) continue;   /* (oracle_i loan_caps_ok(p, c, b)) */
            if (!k) nb++;
            else if (n++ == want) { to = i; break; }
        }
    }
    swc_reset(a, mark);
    if (to == 0xFFFFFFFFu) return 0;
    return (e = loan_new(w, win, x, best, c, &w->cl[to], SM_LOAN_STRAIGHT, SM_LC_NONE, 0, 0, isfree, 0, SM_R_DEV, o))
           ? e : 1;
}

/* a buyer's turn ends (4.3): his NEEDs no buy filled ask for loans (while under the arrivals cap), then his own
   development loan out */
static int loan_turn(SmWorld *w, SmWin *win, LnCtx *x, SmClub *c, int32_t hi, uint32_t *const *lst, const uint32_t *nl,
                     Floyd *fl, SmMoves *o, SwcArena *a)
{
    uint32_t k;
    int e;
    for (k = 0; k < win->nn; k++) {
        const SmNeed *nd = &win->need[k];
        if (!(nd->why & SM_NEED_FAILED)) continue;
        if (c->arrivals >= sm_profiles[w->profile].arrivals[win->kind]) break;
        if ((e = loan_try(w, win, x, c, nd->role, nd->lo, hi, lst[nd->role], nl[nd->role], fl, o, a)) < 0) return e;
    }
    return (e = loan_dev(w, win, x, c, o, a)) < 0 ? e : SM_OK;
}

/* a loan ends outside its settle (the player retired, gone, or a human move): its record goes - kept as SM_LK_VOID
   while its instance is open (unarmed: the lender's instance limit still counts it) */
__attribute__((noinline)) static SmLoan *ln_find(const SmWorld *w, uint32_t pid)   /* player pid's live loan record, 0: none */
{
    SmLoan *l = w->ln, *e = l + w->nln;
    for (; l < e; l++) if (SM_LN_PID(l) == pid && !(l->kind & SM_LK_VOID)) return l;
    return 0;
}

static void loan_end(SmWorld *w, SmPlayer *p)
{
    SmLoan *l = ln_find(w, p->pid), *e = w->ln + w->nln;
    p->fa_since = 0;
    if (!l) return;
    if (!(l->kind & SM_LK_ARMED)) { l->kind |= SM_LK_VOID; return; }
    for (; l + 1 < e; l++) l[0] = l[1];
    w->nln--;
}

static int cmp_buyer(const void *ctx, uint32_t a, uint32_t b)     /* (-key, idx) */
{
    const Buyer *v = ctx;
    if (v[a].khi != v[b].khi) return v[a].khi > v[b].khi ? -1 : 1;
    if (v[a].klo != v[b].klo) return v[a].klo > v[b].klo ? -1 : 1;
    return v[a].idx < v[b].idx ? -1 : v[a].idx > v[b].idx;
}

/* ---- the window, in slices: begin (the caps, the transfer lists, the buyers and their order), then the buyers in
   slices of `budget` (0: all), then the fills. Everything a later slice needs is in SmWin and the world's records
   (flags, arrivals, sold_starters), so one call or any number of slices give the same moves and hashes. */
/* row 13 (MC 22/11 Q9): club c is in instance s's group - its home (the clubs.csv country the SMW interns: clubs
   register with their FA) is in the set; grp 0: every club */
__attribute__((noinline)) static int in_grp(const SmWin *s, const SmClub *c)
{
    return !s->grp || (c->home < SM_MKT_NCO && (s->cset[c->home >> 3] >> (c->home & 7u)) & 1u);
}

__attribute__((noinline)) static void clear_new(SmWorld *w)   /* sm_note_new's players into the lists: rebuilt whole */
{
    uint32_t i;
    for (i = 0; i < w->np; i++) w->pl[i].flags &= (uint8_t)~SM_F_NEW;
    w->lst_np = 0;
}

int sm_window_begin(SmWorld *w, SmWin *s, int kind, uint32_t wno, const uint8_t *cset, uint32_t g, SwcArena *a)
{
    const SmProfile *pf;
    uint32_t mark, i, j, r, n = 0, nbuy = 0, *order;
    uint16_t *key;
    int32_t *v, *hi95, *lo25;
    Buyer *buy;
    SortCtx sc;
    int e = SM_OK;
    if (!w || !s || !a || kind < 0 || kind > 1 || !s->order || !s->cap || !s->need || g > (cset ? 0xFFFFu : 0u))
        return SM_E_ARG;                         /* (no set: g 0, the every-club window's stream key wno) */
    if (w->open >= 2) return SM_E_OPEN;          /* (row 13: other instances between two buyers may be open) */
    if (w->nwin >= SM_WIN_OPEN_MAX) return SM_E_STATE;
    pf = &sm_profiles[w->profile];
    if (w->cap - w->np < sm_room(w, kind)) return SM_E_FULL;    /* (before any change: the state is kept) */
    mark = a->used;
    s->grp = cset != 0;
    for (i = 0; i < SM_MKT_NCO / 8; i++) s->cset[i] = cset ? cset[i] : 0u;
    key = swc_alloc(a, 2u * 11u * w->nc);
    v = swc_alloc(a, 4u * 11u * w->nc);
    hi95 = swc_alloc(a, 4u * w->nkeys);
    lo25 = swc_alloc(a, 4u * w->nkeys);
    buy = swc_alloc(a, (uint32_t)sizeof(Buyer) * w->nc);
    order = swc_alloc(a, 4u * w->nc);
    if (!key || !v || !hi95 || !lo25 || !buy || !order) { e = SM_E_NOMEM; goto out; }
    for (i = 0; i < w->nc; i++) {                /* the level caps: the starters' 95th percentile, lower quartile */
        int32_t x[11];
        xi(w, &w->cl[i], x);
        for (j = 0; j < 11; j++) { key[n] = w->cl[i].level; v[n++] = x[j]; }
    }
    if ((e = level_medians(w, key, v, n, 0, a, lo25, hi95))) goto out;
    if (w->nnew) {                               /* (row 13: note_new's players join the lists at the next begin -
                                                    the rebuild's scratch checked first, so it cannot fail after) */
        if (a->size - a->used < 4u * SM_ROLES * (SM_Q_MAX16 + 1) + 4u) { e = SM_E_NOMEM; goto out; }
        clear_new(w);
    }
    if (w->lst && w->lst_np != w->np) {          /* (stale kept lists: rebuilt now; plain, each slice builds its own) */
        if ((e = lists_build(w, w->lst, w->nl, a))) goto out;
        w->lst_np = w->np;
    }
    /* from here on nothing fails: the world changes */
    stream(&s->rng, w, cset ? "winG" : "win", wno + (g << 16));
    s->g = (uint16_t)g;
    for (i = 0; i < w->np; i++) {                /* (MC 22/11: SM_F_MOVED for the group's players - current club at
                                                    a group home - and the free agents: one CPU move a window of his
                                                    club's country; grp 0 = every player, as before) */
        SmPlayer *p = &w->pl[i];
        p->flags &= (uint8_t)~SM_F_LISTED;
        if (p->club < 0 || in_grp(s, &w->cl[p->club])) p->flags &= (uint8_t)~SM_F_MOVED;
    }
    sc.w = w; sc.age = 0;
    for (i = 0; i < w->nc; i++) {                /* the transfer lists: over the role target, ageing first */
        SmClub *c = &w->cl[i];
        if (in_grp(s, c)) {                      /* (row 13: the group's clubs and level keys - one cap table shared;
                                                    the lists: every club) */
            c->arrivals = c->sold_starters = 0;
            r = c->level, s->cap[2 * r] = (int16_t)lo25[r], s->cap[2 * r + 1] = (int16_t)hi95[r];
        }
        if (is_human(w, i)) continue;
        for (r = 0; r < SM_ROLES; r++) {
            uint32_t ids[SM_SQUAD_CAP], m = 0, k;
            for (j = 0; j < c->n; j++) if (w->pl[c->players[j]].role == r) ids[m++] = c->players[j];
            hsort(ids, m, cmp_listing, &sc);
            for (k = 0; k + TARGETS[r] < m; k++)
                if (!on_loan(&w->pl[ids[k]])) w->pl[ids[k]].flags |= SM_F_LISTED;   /* (4.3: never a loaned one) */
        }
    }
    for (i = 0; i < w->nc; i++)
        if (in_grp(s, &w->cl[i]) && !is_human(w, i) && chance(&s->rng, pf->active16[kind])) { buy[nbuy].idx = i; nbuy++; }
    for (i = 0; i < nbuy; i++) {
        uint64_t k = (uint64_t)(w->cl[buy[i].idx].income > 0 ? w->cl[buy[i].idx].income : 0)
                     * (SM_BUYER_F0 + swc_rng_below(&s->rng, SM_BUYER_FN));
        buy[i].khi = (uint32_t)(k >> 32);
        buy[i].klo = (uint32_t)k;
        order[i] = i;
    }
    hsort(order, nbuy, cmp_buyer, buy);
    for (i = 0; i < nbuy; i++) {
        s->order[i] = (uint16_t)buy[order[i]].idx;
        if (s->key) s->key[i] = buy[order[i]].khi ? 0xFFFFFFFFu : buy[order[i]].klo;   /* (item 68: u32 saturated) */
    }
    s->phase = 1; s->kind = (uint8_t)kind; s->nbuy = (uint16_t)nbuy; s->next = 0; s->kn = s->nn = 0; s->wno = wno;
    for (i = 0; i < SM_NEED_MAX; i++) { s->need[i].role = s->need[i].why = 0; s->need[i].lo = 0; }   /* (open 3 refused) */
    w->nnew = 0;
    w->nwin++;
    if (!w->open) w->open = 1;
out:
    swc_reset(a, mark);
    return e;
}

/* item 3b (MC 15/11): the unit is one need. A buyer's needs are taken when his turn begins (as before: from his
   squad then) and kept in s->need; open 3 while he is half done (the host's moves wait: SM_E_OPEN), so a slice may
   stop between any two needs and the moves are the buyer-unit ones. A need costs 1, the needs the arrivals cap
   skips too (a buyer costs exactly nn, 1 with none). So budget nn - kn finishes the buyer half done and stops (the
   host's key press: then its move), and a slice may reach the fills only if fewer buyers than budget are left. */
int sm_window_step(SmWorld *w, SmWin *s, uint32_t budget, SmMoves *o, SwcArena *a)
{
    const SmProfile *pf;
    uint32_t mark, r, *lst[SM_ROLES], nl[SM_ROLES] = {0, 0, 0, 0}, fills = 0, np0, done = 0;
    Floyd *fl;
    LnCtx lx = { 0, 0, 0 };
    int e = SM_OK, kind;
    if (!w || !s || !o || !a || !s->order || !s->cap || !s->need) return SM_E_ARG;
    if (w->open == 2 || (w->open == 3 && !s->nn)) return SM_E_OPEN;   /* (row 13: another instance's buyer half done) */
    if (s->phase != 1 || s->kind > 1 || s->next > s->nbuy || (w->open != 1 && w->open != 3) || !w->nwin || s->kn > s->nn
        || s->nn > SM_NEED_MAX || (s->nn && w->open != 3) || (w->open == 3 && s->next >= s->nbuy))
        return SM_E_STATE;
    pf = &sm_profiles[w->profile];
    kind = s->kind;
    if ((!budget || (uint32_t)(s->nbuy - s->next) < budget) && w->cap - w->np < sm_room(w, kind))
        return SM_E_FULL;                        /* (this slice may end the window - every buyer costs >= 1: its fills,
                                                    before any change) */
    mark = a->used;
    fl = swc_alloc(a, (uint32_t)sizeof(Floyd));
    if (!fl) { e = SM_E_NOMEM; goto out; }
    if (w->lst && w->lst_np == w->np) {          /* the kept lists, or one arena array: the roles one after another */
        lst[0] = w->lst;
        for (r = 0; r < SM_ROLES; r++) nl[r] = w->nl[r];
    } else {                                     /* (the same lists: nothing in a window changes a level or a role) */
        lst[0] = w->lst ? w->lst : swc_alloc(a, 4u * (w->np ? w->np : 1u));
        if (!lst[0] || (e = lists_build(w, lst[0], nl, a))) { e = e ? e : SM_E_NOMEM; goto out; }
        if (w->lst) { for (r = 0; r < SM_ROLES; r++) w->nl[r] = nl[r]; w->lst_np = w->np; }
    }
    for (r = 1; r < SM_ROLES; r++) lst[r] = lst[r - 1] + nl[r - 1];
    while (s->next < s->nbuy) {
        SmClub *c = &w->cl[s->order[s->next]];
        int32_t hi = s->cap[2 * c->level + 1] + SM_LEVEL_CAP_MARGIN16;
        if (budget && done >= budget) { e = SM_MORE; goto out; }   /* (between two needs, or two buyers) */
        if (w->open == 1) {                      /* his turn begins: his needs, from his squad now */
            uint32_t nn = needs(w, c, s->cap[2 * c->level], s->need);
            if (nn) { s->nn = (uint16_t)nn; s->kn = 0; w->open = 3; }
            else done++;                         /* (no needs: 1 all the same) */
        }
        while (w->open == 3) {
            SmNeed *nd = &s->need[s->kn];
            uint32_t pid;
            int32_t price;
            if (budget && done >= budget) { e = SM_MORE; goto out; }
            if (c->arrivals >= pf->arrivals[kind]) { done += (uint32_t)(s->nn - s->kn); break; }   /* (the rest:
                                                    skipped, counted - a buyer costs nn exactly) */
            done++;
            if (find(w, &s->rng, c, nd->role, nd->lo, hi, lst[nd->role], nl[nd->role], fl, &pid, &price)) {
                if (w->loans && nd->why == SM_R_NEED && SM_LOAN_CASH_K16 != 0
                    && (int64_t)c->cash * 16 < (int64_t)price * SM_LOAN_CASH_K16) {   /* (4.3 lever b, MC 23/11: cash-poor
                                                    - a loan first, the buy only if none came; draws after find's) */
                    if ((e = loan_try(w, s, &lx, c, nd->role, nd->lo, hi, lst[nd->role], nl[nd->role], fl, o, a)) < 0)
                        goto out;
                    if (e) { e = SM_OK; goto next_need; }
                }
                if ((e = transfer(w, pid, c, price, kind, nd->why, o))) goto out;
            } else if (nd->why == SM_R_NEED) nd->why |= SM_NEED_FAILED;   /* (4.3: a loan after his buys) */
        next_need:
            if (++s->kn == s->nn) break;
        }
        if (w->loans && (e = loan_turn(w, s, &lx, c, hi, lst, nl, fl, o, a))) goto out;   /* (4.3: his turn's end) */
        s->kn = s->nn = 0;                       /* (the buyer is done) */
        w->open = 1;
        s->next++;
    }
    if (budget && done >= budget) { e = SM_MORE; goto out; }       /* (the fills: one unit) */
    if (w->cap - w->np < sm_room(w, kind)) {     /* (no room for the fills: refused before any change - a slice that
                                                    moved players first stops here, the next one refuses) */
        e = done ? SM_MORE : SM_E_FULL;
        goto out;
    }
    if (w->nln) {                                /* 4.3 loans: the instance's loans armed (they settle at the borrower's next
                                                    season end, MC 22/11 Q-L1), its VOID ones gone */
        uint32_t i, k = 0;
        for (i = 0; i < w->nln; i++) {
            SmLoan l = w->ln[i];
            if (!(l.kind & SM_LK_ARMED) && in_grp(s, &w->cl[l.borrower])) {
                if (l.kind & SM_LK_VOID) continue;
                l.kind |= SM_LK_ARMED;
            }
            w->ln[k++] = l;
        }
        w->nln = k;
    }
    np0 = w->np;
    {
        FaPick fp;
        for (r = 0; r < SM_ROLES; r++) { fp.lst[r] = lst[r]; fp.nl[r] = nl[r]; }
        fp.newfa = w->nnew ? -1 : 0;             /* (only sm_note_new makes SM_F_NEW players) */
        e = fix_squads(w, o, &fills, &fp, s);
    }
    if (!e && w->lst) e = lists_add(w, np0, a);  /* (the window's fillers: the next window's lists) */
    if (!e) {
#ifdef SM_CHECKS
        {   /* (host builds: nnew is exactly the SM_F_NEW players - the fillers carry SM_F_FILLER, not it; MC 15/11) */
            uint32_t k = 0, i;
            for (i = 0; i < w->np; i++) k += (w->pl[i].flags & SM_F_NEW) != 0;
            if (k != w->nnew) sm_check_failed("nnew", k, w->nnew);
        }
#endif
        s->phase = 0;
        if (--w->nwin) w->open = 1;              /* (row 13: other instances open - the SM_F_NEW players wait for the
                                                    next begin, as the oracle's lists) */
        else {
            if (w->nnew) clear_new(w);           /* (sm_note_new's players: the next window's lists, rebuilt whole) */
            w->nnew = 0;
            w->open = 0;
        }
    }
out:
    swc_reset(a, mark);
    return e;
}

int sm_window(SmWorld *w, int kind, uint32_t wno, SmMoves *o, SwcArena *a)
{
    SmWin s;
    uint32_t mark;
    int e;
    if (!w || !o || !a || kind < 0 || kind > 1) return SM_E_ARG;
    if (w->open) return SM_E_OPEN;
    if (w->cap - w->np < sm_room(w, kind)) return SM_E_FULL;
    mark = a->used;
    s.order = swc_alloc(a, 2u * (w->nc ? w->nc : 1u));
    s.cap = swc_alloc(a, 4u * (w->nkeys ? w->nkeys : 1u));
    s.need = swc_alloc(a, 4u * SM_NEED_MAX);
    s.key = 0;                                   /* (no joint order: the keys not kept) */
    if (!s.order || !s.cap || !s.need) { swc_reset(a, mark); return SM_E_NOMEM; }
    e = sm_window_begin(w, &s, kind, wno, 0, 0, a);
    if (!e) e = sm_window_step(w, &s, 0, o, a);
    swc_reset(a, mark);
    return e;
}

/* a move the host made itself (the human's) while a window is open, or between windows: the player changes club
   and counts as moved in this window (no CPU club takes him again in it); the buyers still to come see the squads
   as they are when their turn comes */
static int cpu_kind(int k)
{
    return k == SM_K_SUMMER || k == SM_K_WINTER || k == SM_K_SUMMER_FREE || k == SM_K_WINTER_FREE || k == SM_K_RELEASE
           || k == SM_K_LOAN;
}

int sm_note_move(SmWorld *w, uint32_t pid, int32_t to, int32_t price, int32_t from_seen, SmMoves *block)
{
    uint32_t x, i;
    SmPlayer *p;
    int32_t cur;
    if (!w) return SM_E_ARG;
    if (w->open == 2 || w->open == 3) return SM_E_OPEN;   /* (3: a buyer half done - after the step that ends him) */
    x = find_pid(w, pid);
    if (x >= w->np || w->pl[x].pid != pid) return SM_E_ARG;
    p = &w->pl[x];
#ifndef SM_RED_HLGUARD                          /* (the host's red twin, S5a: no guard) */
    if (on_loan(p)) {                            /* (5.0 S5a: a human loan never moves - not the borrower's to sell) */
        const SmLoan *l = ln_find(w, pid);
        if (l && (l->kind & SM_LK_HUMAN)) return SM_E_STATE;
    }
#endif
    if (p->club == SM_RETIRED || from_seen == to || to < SM_FA || to >= (int32_t)w->nc || from_seen < SM_FA ||
        from_seen >= (int32_t)w->nc) return SM_E_ARG;
    if (p->club != from_seen) {                  /* CPU moves took him: check the chain back to from_seen first */
        if (!block) return SM_E_STATE;
        cur = p->club;
        for (i = block->n; i-- > 0 && cur != from_seen;) {
            const SmMove *m = &block->m[i];
            if (m->pid != pid || !cpu_kind(m->kind)) continue;
            if (m->to != cur) return SM_E_STATE;
            cur = m->from;
        }
        if (cur != from_seen) return SM_E_STATE;
        for (i = block->n; i-- > 0 && p->club != from_seen;) {   /* undo, newest first */
            SmMove *m = &block->m[i];
            if (m->pid != pid || !cpu_kind(m->kind)) continue;
            if (m->kind == SM_K_RELEASE) {       /* (Y released him: back to Y) */
                SmClub *y = &w->cl[m->from];
                if (y->n >= SM_SQUAD_CAP) return SM_E_STATE;
                add(w, y, x);
                p->club = m->from;
            } else if (m->kind == SM_K_LOAN) {   /* (4.3: a CPU loan undone as a buy - the record gone, the fee back; no
                                                    sold_starters: a loan never counted one) */
                SmClub *y = &w->cl[m->to], *s = &w->cl[m->from];
                if (s->n >= SM_SQUAD_CAP) return SM_E_STATE;
                loan_end(w, p);
                rem(w, y, x);
                y->cash += m->price;
                y->arrivals--;
                add(w, s, x);
                s->cash -= m->price;
                p->club = m->from;
            } else {                             /* a purchase or a free signing: back to the seller / the free agents */
                SmClub *y = &w->cl[m->to];
                rem(w, y, x);
                y->cash += m->price;
                y->arrivals--;
                if (m->from >= 0) {
                    SmClub *s = &w->cl[m->from];
                    if (s->n >= SM_SQUAD_CAP) return SM_E_STATE;
                    add(w, s, x);
                    s->cash -= m->price;
                    if (m->reason & SM_MV_LISTED) p->flags |= SM_F_LISTED;
                    else s->sold_starters--;
                }
                p->club = m->from;
            }
            m->kind = SM_K_VOID;
        }
    }
    if (to >= 0 && w->cl[to].n >= SM_SQUAD_CAP) return SM_E_STATE;
    if (on_loan(p)) loan_end(w, p);              /* (4.3: the human took a player on loan - the loan ends) */
    if (p->club >= 0) {
        SmClub *s = &w->cl[p->club];
        if (to >= 0 && !(p->flags & SM_F_LISTED)) s->sold_starters++;
        rem(w, s, x);
        s->cash += price;
    }
    if (to >= 0) {
        SmClub *c = &w->cl[to];
        add(w, c, x);
        c->cash -= price;
        c->arrivals++;
    }
    if (to < 0 || w->loans) p->fa_since = (uint16_t)w->season;   /* (a free agent's since, or the new registration's:
                                                    4.3 FIFA loans on) */
    p->club = (int16_t)to;
    p->flags = (uint8_t)((p->flags & ~SM_F_LISTED) | SM_F_MOVED);
    return SM_OK;
}

/* ---- 5.0 S5a, the human borrows (mercato-human-loans-s5.md, MC 151 / 152) ------------------------------------- */
int sm_bonus_worth(const SmWorld *w, uint32_t pid, uint32_t to, uint32_t bonus, int32_t amount, int32_t *worth)
{                                                /* (ABI 17, MC 191: bonuses B1) */
    static const uint8_t eg[SM_ROLES] = SM_BONUS_GOALS;
    uint32_t x, c = bonus & 3u, n = bonus >> 2, p = 0;
    int32_t g;
    if (!w || !worth || to >= w->nc || amount < 0 || bonus > 255u || (c <= SM_BC_STAY_UP ? n != 0 : n - 1u >= SM_LN_ARG_MAX))
        return SM_E_ARG;
    x = find_pid(w, pid);
    if (x >= w->np || w->pl[x].pid != pid) return SM_E_ARG;
    g = lg_gdiv(w, &w->cl[to]);
    if (c == SM_BC_GOALS) p = 256u * eg[w->pl[x].role] / (eg[w->pl[x].role] + n);
    else if (c && g < 0) p = c == SM_BC_STAY_UP ? 256u : 0u;
    else if (c) {
        const SmDiv *d = &w->dv[g];
        uint32_t k = d->count ? d->count : 1u;
        p = c == SM_BC_STAY_UP ? 256u - 256u * (d->relegated < k ? d->relegated : k) / k : 256u * (n < k ? n : k) / k;
    }
#ifdef SM_RED_BWORTH                            /* (the host's red twin: the bonus worth nothing) */
    p = 0;
#endif
    *worth = (int32_t)((int64_t)amount * p >> 8);
    return SM_OK;
}

int sm_loan(SmWorld *w, uint32_t pid, uint32_t to, int32_t from_seen, uint32_t kind, uint32_t cond, uint32_t arg,
            int32_t fee, int32_t price, int32_t *min, uint32_t bonus, int32_t bamount)
{
    int32_t q[2], v, bw = 0;
    uint32_t x, n0 = 0, n1 = 0, n2 = 0;
    SmPlayer *p;
    SmClub *s;
    const SmLoan *l;
    SmLoan rec;
    uint8_t f;
    int e, fr;
    if (!w || to >= w->nc || !is_human(w, to) || fee < 0 || kind > SM_LOAN_RIGHT
        || (kind == SM_LOAN_OBLIG_COND ? cond - 1u > 1u || (cond == SM_LC_PLACE) != (arg != 0)
            : (cond | arg | (kind ? 0u : (uint32_t)price)) != 0))
        return SM_E_ARG;                         /* (S5a: STRAIGHT, OBLIG_COND on STAY_UP / PLACE arg, RIGHT - ABI 16) */
    if ((bonus || bamount) && (sm_bonus_worth(w, pid, to, bonus, bamount, &bw))) return SM_E_ARG;   /* (ABI 17) */
    x = find_pid(w, pid);
    if (x >= w->np || w->pl[x].pid != pid) return SM_E_ARG;
    p = &w->pl[x];
    if (!min) min = q;
    v = val(w, p);
    min[0] = age_of(w, p) <= SM_LOAN_AGE_FREE ? 0 : (int32_t)((int64_t)v * SM_LOAN_FEE256 >> 8);   /* (loan_try's) */
    min[1] = loan_price4((int64_t)v * SM_LOAN_BUY256 >> 8);
    if (p->club != from_seen || from_seen < 0 || is_human(w, (uint32_t)from_seen) || on_loan(p) || !w->ln
        || w->nln >= w->ln_cap)
        return 3;
    s = &w->cl[from_seen];
    if (lend_min(s, p->role) || loan_keep(w, s, x) || !loan_ok(w, 0, s, &w->cl[to], xi_sum(w, &w->cl[to]))) return 1;
    for (l = w->ln; l < w->ln + w->nln; l++)     /* (the caps: none of his own - he is not on loan) */
        if (!(l->kind & SM_LK_VOID)) {
            if (l->parent == from_seen) n0 += l->borrower == to, n1 += !(l->kind & SM_LK_YOUNG);
            if (l->borrower == to) n2 += !(l->kind & SM_LK_YOUNG);
        }
    fr = loan_free(w, s, p);
    if (!loan_caps(n0, n1, n2, fr)) return 2;
    if (min != q) return SM_OK;                  /* (the quote) */
    if ((int64_t)fee + bw < q[0] || (kind && price < q[1])) return 4;
    if ((e = sm_loan_pack(&rec, pid, (uint32_t)from_seen, to, kind | (w->season & 3u) << 2 | SM_LK_HUMAN | SM_LK_ARMED
                          | (fr ? SM_LK_YOUNG : 0u), cond, arg, 0, price)))
        return e;
    f = p->flags;
    p->flags |= SM_F_LISTED;                     /* (a loan is no sale: no sold_starters) */
    if ((e = sm_note_move(w, pid, (int32_t)to, fee, from_seen, 0))) { p->flags = f; return e; }
    p->fa_since = SM_FA_LOAN;
    w->ln[w->nln++] = rec;
    return SM_OK;
}

int sm_loan_right(SmWorld *w, uint32_t pid, uint32_t yes)   /* (ABI 16, MC 187: the human's RIGHT, cond bit 0) */
{
    SmLoan *l;
    if (!w || yes > 1u || !(l = ln_find(w, pid)) || (l->kind & (SM_LK_KIND | SM_LK_HUMAN)) != (SM_LOAN_RIGHT | SM_LK_HUMAN)
        || !is_human(w, l->borrower))
        return SM_E_ARG;
#ifndef SM_RED_HRIGHT                           /* (the host's red twin: the choice never stored) */
    l->ca = (uint8_t)((l->ca & ~3u) | yes);
#endif
    return SM_OK;
}

int sm_note_new(SmWorld *w, uint32_t club, uint16_t nat, uint16_t born, uint8_t role, uint16_t q, uint32_t *pid)
{
    SmPlayer *p;
    if (!w || club >= w->nc || !is_human(w, club) || role >= SM_ROLES || q > SM_Q_MAX16) return SM_E_ARG;
    if (w->open == 2 || w->open == 3) return SM_E_OPEN;
    if (w->np >= w->cap || (w->open == 1 && w->nnew >= 0xFFFFu)) return SM_E_FULL;
    if (w->cl[club].n >= SM_SQUAD_CAP) return SM_E_STATE;
    p = &w->pl[w->np];
    p->pid = w->next_pid++;
    p->nat = nat;
    p->born = born;
    p->q = q;
    p->club = (int16_t)club;
    p->fa_since = w->loans ? (uint16_t)w->season : 0u;   /* (4.3 FIFA loans: since, loans on) */
    p->role = role;
    p->flags = (uint8_t)(SM_F_GEN | (w->open == 1 ? SM_F_NEW : 0u) | ((w->season - 1u) & 1u ? SM_F_AGED : 0u));
    add(w, &w->cl[club], w->np);
    w->np++;
    if (w->open == 1) w->nnew++;
    if (pid) *pid = p->pid;
    return SM_OK;
}

/* ---- game-origin players (ABI 8, MC 20/11): the game decides, the market records ------------------------------- */
static uint32_t game_pid(const uint8_t *e)
{
    return e[0] | (uint32_t)e[1] << 8 | (uint32_t)e[2] << 16 | (uint32_t)e[3] << 24;
}

static uint32_t game_find(const SmWorld *w, uint32_t pid)    /* pid's store entry, or ngame */
{
    uint32_t i;
    for (i = 0; w->game && i < w->ngame && game_pid(w->game + SM_GAME_REC * i) != pid; i++) ;
    return w->game ? i : w->ngame;
}

#ifndef SM_RED_NOEVICT
static int in_world(const SmWorld *w, uint32_t pid)          /* a player still in the world (not retired / dropped) */
{
    uint32_t x = find_pid(w, pid);
    return x < w->np && w->pl[x].pid == pid && w->pl[x].club != SM_RETIRED;
}
#endif

/* a full store's dead entry (MC 20/11 Q2): one whose player has left the world - retired, gone, compacted - first (the
   first in store order); else one whose player was released (a free agent: in no club, no list) - the LONGEST released
   (the lowest fa_since), ties by the lowest pid (MC 21/11: deterministic) - and he retires with it (out of the world for
   good: never back at a club without his game identity, never renamed; *ret = 1). 0: every entry's player is at a club */
#ifndef SM_RED_NOEVICT
static uint8_t *game_evict(SmWorld *w, int *ret)
{
    uint32_t i, x, b = 0xFFFFFFFFu, bx = 0, pid;
    for (i = 0; i < w->ngame; i++)
        if (!in_world(w, game_pid(w->game + SM_GAME_REC * i))) return w->game + SM_GAME_REC * i;
    for (i = 0; i < w->ngame; i++) {
        pid = game_pid(w->game + SM_GAME_REC * i);
        x = find_pid(w, pid);
        if (w->pl[x].club == SM_FA && (b == 0xFFFFFFFFu || w->pl[x].fa_since < w->pl[bx].fa_since
                                       || (w->pl[x].fa_since == w->pl[bx].fa_since && pid < w->pl[bx].pid)))
            b = i, bx = x;
    }
    if (b == 0xFFFFFFFFu) return 0;
    w->pl[bx].club = SM_RETIRED;
    w->pl[bx].flags &= (uint8_t)~SM_F_LISTED;
    w->lst_np = 0;                               /* (a record left the lists' world: the next step rebuilds them) */
    *ret = 1;
    return w->game + SM_GAME_REC * b;
}
#endif

const uint8_t *sm_game_rec(const SmWorld *w, uint32_t pid)
{
    uint32_t i;
    if (!w) return 0;
    i = game_find(w, pid);
    return i < w->ngame ? w->game + SM_GAME_REC * i + 4 : 0;
}

int sm_note_game(SmWorld *w, uint32_t club, const uint8_t *rec, uint16_t born, uint8_t role, uint16_t q, uint32_t *pid)
{
    SmPlayer *p;
    uint8_t *e = 0;
    uint32_t i;
    int ret = 0;
    if (!w || club >= w->nc || is_human(w, club) || !rec || !rec[3] || role >= SM_ROLES || q > SM_Q_MAX16) return SM_E_ARG;
    if (w->open == 2 || w->open == 3) return SM_E_OPEN;
    if (w->np >= w->cap || (w->open == 1 && w->nnew >= 0xFFFFu)) return SM_E_FULL;
    if (w->cl[club].n >= SM_SQUAD_CAP) return SM_E_STATE;
    if (w->game) {                               /* (the store: a free entry, else a DEAD one evicted - MC 20/11 Q2) */
        if (w->ngame < w->game_cap) e = w->game + SM_GAME_REC * w->ngame;
#ifndef SM_RED_NOEVICT                           /* (the Mod's host red twin: no eviction, the full store refuses) */
        else e = game_evict(w, &ret);
#endif
    }
    if (!e) return SM_E_FULL;                    /* (MC 20/11: the store full - refused, nothing made; never a plain
                                                    generated player, whose NAMES.W5 name would rename him) */
    if (e == w->game + SM_GAME_REC * w->ngame) w->ngame++;
    p = &w->pl[w->np];
    p->pid = w->next_pid++;
    p->nat = rec[0];
    p->born = born;
    p->q = q;
    p->club = (int16_t)club;
    p->fa_since = w->loans ? (uint16_t)w->season : 0u;   /* (4.3 FIFA loans: since, loans on) */
    p->role = role;
    p->flags = (uint8_t)(SM_F_GEN | SM_F_GAME | (w->open == 1 ? SM_F_NEW : 0u)
                         | ((w->season - 1u) & 1u ? SM_F_AGED : 0u));
    add(w, &w->cl[club], w->np);
    w->np++;
    if (w->open == 1) w->nnew++;
    e[0] = (uint8_t)p->pid, e[1] = (uint8_t)(p->pid >> 8), e[2] = (uint8_t)(p->pid >> 16), e[3] = (uint8_t)(p->pid >> 24);
    for (i = 0; i < 38; i++) e[4 + i] = rec[i];
    if (pid) *pid = p->pid;
    return ret ? SM_MORE : SM_OK;              /* (SM_MORE: noted, a released player retired for the room) */
}

int sm_note_gone(SmWorld *w, uint32_t pid, int32_t from_seen)
{
    uint32_t x, i;
    SmPlayer *p;
    if (!w) return SM_E_ARG;
    if (w->open == 2 || w->open == 3) return SM_E_OPEN;
    x = find_pid(w, pid);
    if (x >= w->np || w->pl[x].pid != pid || from_seen < 0 || from_seen >= (int32_t)w->nc
        || is_human(w, (uint32_t)from_seen) || w->pl[x].club == SM_RETIRED) return SM_E_ARG;
    p = &w->pl[x];
    if (p->club != from_seen) return SM_E_STATE;
    if (on_loan(p)) loan_end(w, p);              /* (4.3: gone on loan - the loan ends, no money) */
    rem(w, &w->cl[from_seen], x);
    p->club = SM_RETIRED;
    p->flags &= (uint8_t)~SM_F_LISTED;
    w->lst_np = 0;                               /* (a record left the lists' world: the next step rebuilds them) */
    if ((i = game_find(w, pid)) < w->ngame) {    /* (his store entry: the last one moves into its place) */
        uint8_t *d = w->game + SM_GAME_REC * i, *s = w->game + SM_GAME_REC * (w->ngame - 1u);
        for (x = 0; x < SM_GAME_REC; x++) d[x] = s[x];
        w->ngame--;
    }
    return SM_OK;
}

/* ---- the season end --------------------------------------------------------------------------------------------- */
typedef struct { const SmWorld *w; const uint16_t *pts, *gms; int desc; } PpgCtx;

static int cmp_ppg(const void *ctx, uint32_t a, uint32_t b)       /* points a game (exact), then the club */
{
    const PpgCtx *s = ctx;
    uint32_t ga = s->gms[a] ? s->gms[a] : 1, gb = s->gms[b] ? s->gms[b] : 1;
    uint32_t x = (uint32_t)s->pts[a] * gb, y = (uint32_t)s->pts[b] * ga;
    if (x != y) return s->desc ? (x > y ? -1 : 1) : (x < y ? -1 : 1);
    return a < b ? -1 : a > b;
}

static int in_list(const uint32_t *v, uint32_t n, uint32_t x)
{
    uint32_t i;
    for (i = 0; i < n; i++) if (v[i] == x) return 1;
    return 0;
}

static void relevel(SmWorld *w, SmClub *c)
{
    const SmCountry *co = &w->co[c->lcountry];
    uint32_t L;
    for (L = 0; L < co->nl; L++) {
        const SmLevel *lv = &w->lv[co->l0 + L];
        if (c->div >= (int16_t)lv->d0 && c->div < (int16_t)(lv->d0 + lv->nd)) { c->level = lv->key; return; }
    }
}

/* tabi[g]: 1 + the index in t of global division g's table, 0: none (u32 indices: the arena aligns to 4 only) */
#define TAB(g) (tabi[g] ? &t[tabi[g] - 1] : (const SmTable *)0)
static int promote(SmWorld *w, const SmTable *t, const uint32_t *tabi, const uint16_t *pts, const uint16_t *gms,
                   SwcArena *a)
{
    uint32_t mark = a->used, ci;
    uint32_t *down = swc_alloc(a, 4u * w->nc), *upc = swc_alloc(a, 4u * w->nc), *rest = swc_alloc(a, 4u * w->nc);
    uint32_t *moved = swc_alloc(a, 4u * w->nc);
    struct Plan { uint16_t up, lo; uint32_t d0, nd, u0, nu; } *plan = swc_alloc(a, (uint32_t)sizeof(struct Plan) * (w->nlv + 1u));
    uint32_t *pd = swc_alloc(a, 4u * w->nc), *pu = swc_alloc(a, 4u * w->nc);
    PpgCtx pc;
    if (!down || !upc || !rest || !moved || !plan || !pd || !pu) { swc_reset(a, mark); return SM_E_NOMEM; }
    pc.w = w; pc.pts = pts; pc.gms = gms;
    for (ci = 0; ci < w->nco; ci++) {
        const SmCountry *co = &w->co[ci];
        uint32_t nmoved = 0, nplan = 0, npd = 0, npu = 0, L, p;
        for (L = 0; L + 1 < co->nl; L++) {
            const SmLevel *up = &w->lv[co->l0 + L], *lo = &w->lv[co->l0 + L + 1];
            uint32_t rel = 0, pro = 0, k, d, nd = 0, nu = 0, nr, i, ok = 1;
            for (d = up->d0; d < (uint32_t)up->d0 + up->nd; d++) rel += w->dv[co->d0 + d].relegated;
            for (d = lo->d0; d < (uint32_t)lo->d0 + lo->nd; d++) pro += w->dv[co->d0 + d].promoted;
            k = rel > pro ? rel : pro;
            for (d = up->d0; d < (uint32_t)lo->d0 + lo->nd; d++) if (!tabi[co->d0 + d]) ok = 0;
            if (!k || !ok) continue;
            for (d = up->d0; d < (uint32_t)up->d0 + up->nd; d++) {
                const SmTable *tt = TAB(co->d0 + d);
                uint32_t n = w->dv[co->d0 + d].relegated;
                if (n) for (i = tt->n > n ? tt->n - n : 0; i < tt->n; i++)
                    if (!in_list(moved, nmoved, tt->rows[3 * i])) down[nd++] = tt->rows[3 * i];
            }
            nr = 0;
            for (d = up->d0; d < (uint32_t)up->d0 + up->nd; d++) {
                const SmTable *tt = TAB(co->d0 + d);
                for (i = 0; i < tt->n; i++) {
                    uint32_t x = tt->rows[3 * i];
                    if (!in_list(down, nd, x) && !in_list(moved, nmoved, x)) rest[nr++] = x;
                }
            }
            pc.desc = 0;
            hsort(rest, nr, cmp_ppg, &pc);
            for (i = 0; nd < k && i < nr; i++) down[nd++] = rest[i];
            for (d = lo->d0; d < (uint32_t)lo->d0 + lo->nd; d++) {
                const SmTable *tt = TAB(co->d0 + d);
                uint32_t n = w->dv[co->d0 + d].promoted;
                for (i = 0; i < n && i < tt->n; i++) upc[nu++] = tt->rows[3 * i];
            }
            nr = 0;
            for (d = lo->d0; d < (uint32_t)lo->d0 + lo->nd; d++) {
                const SmTable *tt = TAB(co->d0 + d);
                for (i = 0; i < tt->n; i++) if (!in_list(upc, nu, tt->rows[3 * i])) rest[nr++] = tt->rows[3 * i];
            }
            pc.desc = 1;
            hsort(rest, nr, cmp_ppg, &pc);
            for (i = 0; nu < k && i < nr; i++) upc[nu++] = rest[i];
            if (nd > k) nd = k;
            if (nu > k) nu = k;
            for (i = 0; i < nd; i++) moved[nmoved++] = down[i];
            for (i = 0; i < nu; i++) moved[nmoved++] = upc[i];
            plan[nplan].up = (uint16_t)L; plan[nplan].lo = (uint16_t)(L + 1);
            plan[nplan].d0 = npd; plan[nplan].nd = nd; plan[nplan].u0 = npu; plan[nplan].nu = nu;
            for (i = 0; i < nd; i++) pd[npd++] = down[i];
            for (i = 0; i < nu; i++) pu[npu++] = upc[i];
            nplan++;
        }
        for (p = 0; p < nplan; p++) {            /* out of their divisions first */
            uint32_t i;
            for (i = 0; i < plan[p].nd; i++) w->dv[co->d0 + w->cl[pd[plan[p].d0 + i]].div].count--;
            for (i = 0; i < plan[p].nu; i++) w->dv[co->d0 + w->cl[pu[plan[p].u0 + i]].div].count--;
        }
        for (p = 0; p < nplan; p++) {            /* then into the division with the most room (ties: the first) */
            uint32_t g, i;
            for (g = 0; g < 2; g++) {
                const SmLevel *lv = &w->lv[co->l0 + (g == 0 ? plan[p].up : plan[p].lo)];
                const uint32_t *mv = g == 0 ? pu + plan[p].u0 : pd + plan[p].d0;
                uint32_t nm = g == 0 ? plan[p].nu : plan[p].nd;
                for (i = 0; i < nm; i++) {
                    uint32_t d, bd = lv->d0;
                    int32_t br = -100000;
                    for (d = lv->d0; d < (uint32_t)lv->d0 + lv->nd; d++) {
                        const SmDiv *dv = &w->dv[co->d0 + d];
                        int32_t room = (int32_t)dv->size - (int32_t)dv->count;
                        if (room > br) { br = room; bd = d; }
                    }
                    w->dv[co->d0 + bd].count++;
                    w->cl[mv[i]].div = (int16_t)bd;
                }
            }
            for (i = 0; i < plan[p].nd; i++) {   /* (4.3 loans: the place's level changed - plevel, _down) */
                relevel(w, &w->cl[pd[plan[p].d0 + i]]);
                w->cl[pd[plan[p].d0 + i]].place |= SM_PLACE_DOWN;
            }
            for (i = 0; i < plan[p].nu; i++) {
                relevel(w, &w->cl[pu[plan[p].u0 + i]]);
                w->cl[pu[plan[p].u0 + i]].place |= SM_PLACE_UP;
            }
        }
    }
    swc_reset(a, mark);
    return SM_OK;
}

/* P1 (driver 5.0, MC 27/11 -b 8, ABI 13): the host's divisions instead of promote() - the game's next division of
   every club (leaguesTableCopy after its season-end loop: play-offs, promedio, pgroups included). A club of an ending
   country moves to divs[club] (counts, level); a change of level marks the place SM_PLACE_UP / _DOWN as promote()
   does. sm_season_end_begin has checked divs (SM_E_DIVS) before any change. */
static uint32_t level_of(const SmWorld *w, const SmCountry *co, int32_t div)
{
    uint32_t L;
    for (L = 0; L < co->nl; L++) {
        const SmLevel *lv = &w->lv[co->l0 + L];
        if (div >= (int32_t)lv->d0 && div < (int32_t)(lv->d0 + lv->nd)) return L;
    }
    return co->nl;
}
static void host_divs(SmWorld *w, const uint8_t *bits, const uint16_t *divs)
{
    uint32_t i;
    for (i = 0; i < w->nc; i++) {
        SmClub *c = &w->cl[i];
        const SmCountry *co;
        uint32_t lo, ln;
        if (c->lcountry >= w->nco || !(bits[c->lcountry >> 3] >> (c->lcountry & 7u) & 1u) || divs[i] == (uint16_t)c->div)
            continue;
        co = &w->co[c->lcountry];
        lo = level_of(w, co, c->div), ln = level_of(w, co, divs[i]);
        if (c->div >= 0) w->dv[co->d0 + c->div].count--;
        w->dv[co->d0 + divs[i]].count++;
        c->div = (int16_t)divs[i];
        relevel(w, c);
        if (ln < lo) c->place |= SM_PLACE_UP;
        else if (ln > lo) c->place |= SM_PLACE_DOWN;
    }
}

static int32_t transfer_share(const SmWorld *w, const SmClub *c, const int32_t *smed, uint32_t season)
{
    int32_t r = squad_value_s(w, c, season) * 256 / smed[c->level];   /* (<= 32 x 24207 x 256: fits; no 64-bit division) */
    int32_t over = r - SM_WAGE_FREE256;
    return SM_TRANSFER_SHARE256 * 256 / (256 + SM_WAGE_K * (over > 0 ? over : 0));
}

/* ---- the season end (C6), in slices: begin (the ending countries' places, streaks, brands, promotions: the only
   part that reads the tables), then for each group - the countries of cset in index order, then (native) the native
   group - its phases on its own substreams stream(seed, cs, purpose, the group's key): ageing and retirements (its
   clubs in index order, a club a unit of its players; the native group then its free agents, a unit each), contract
   ends (SM_SE_W_CLUB a club), the squad-value medians of its levels, youngsters and money (SM_SE_W_CLUB a club);
   then the role lists. A native end runs in two rounds: every group's ageing and contract ends, then the drift and
   season + 1, then every group's medians, youngsters and money (the youngsters of a native end see its drift, as
   before C6; a country ending alone uses the drift of the last native end). Round 2 = native && season != cs. The draws of a group are one stream per
   purpose consumed in club index / arrival order (SmSeasonEnd.rng keeps it between slices): any slices give the moves
   and hashes of the one call, and a country's results never depend on the other countries' ends (only the pids of
   the new players do). */
enum { SE_AGE = 1, SE_CONTRACT, SE_MEDIANS, SE_MONEY, SE_LISTS, SE_LOANS };   /* (SE_LOANS: first, 4.3) */

static int cset_has(const SmSeasonEnd *s, uint32_t co) { return co < SM_MKT_NCO && (s->cset[co >> 3] >> (co & 7u) & 1u); }

/* the group's clubs: a country's own; the native group's: the clubs with no league, and (ageing) the clubs of the
   countries that ended in cs (their movers not aged yet) */
static int se_club(const SmWorld *w, const SmSeasonEnd *s, const SmClub *c)
{
    uint32_t co = c->lcountry;
    if (s->grp != SM_SE_NATIVE) return co == s->grp;
    if (co >= w->nco) return 1;
    return s->phase == SE_AGE && (!w->c6 || w->c6[co] == (uint8_t)s->cs);
}

static int se_round2(const SmWorld *w, const SmSeasonEnd *s) { return s->native && w->season != s->cs; }

/* the next group from country `from` on: a country of cset, else the native group (once: from <= nco), else the lists;
   its first phase: ageing, or (a native end's round 2) the medians */
static void se_enter(const SmWorld *w, SmSeasonEnd *s, uint32_t from)
{
    uint32_t co = from;
    while (co < w->nco && !cset_has(s, co)) co++;
    s->next = 0;
    if (co < w->nco) s->grp = (uint16_t)co;
    else if (s->native && from <= w->nco) s->grp = SM_SE_NATIVE;
    else { s->phase = SE_LISTS; return; }
    if (se_round2(w, s)) { s->phase = SE_MEDIANS; return; }
    s->phase = SE_AGE;
    stream_s(&s->rng[0], w, s->cs, "age", s->grp);
}

/* the records the youngsters still to come may take: 3 for each club whose money is still to do in this end */
static uint32_t se_need(const SmWorld *w, const SmSeasonEnd *s)
{
    uint32_t i, n = 0, co, g;
    int all = (s->native && !se_round2(w, s)) || s->phase == SE_LOANS;   /* (a native end's round 1, or the loans'
                                                    settle before every group: every group's money is still to do) */
    if (!s->phase) return 0;
    for (i = 0; i < w->nc; i++) {
        co = w->cl[i].lcountry;
        if (co < w->nco) { if (!cset_has(s, co)) continue; g = co; }
        else { if (!s->native) continue; g = SM_SE_NATIVE; }
        if ((s->phase <= SE_MONEY || s->phase == SE_LOANS) && (all || g > s->grp || (g == s->grp && (s->phase < SE_MONEY || i >= s->next))))
            n += SM_YOUTH_MIN + SM_YOUTH_N - 1;
    }
    return n + SM_SE_FILL_LIMIT;                 /* (the last pass's fills, entering SE_LISTS: at most the reserve) */
}

static int cmp_fa(const void *ctx, uint32_t a, uint32_t b)       /* the free agents' canonical order: (born, role,
                                                                     q, nat), then the pid (only exact ties) */
{
    const SmPlayer *x = &((const SmWorld *)ctx)->pl[a], *y = &((const SmWorld *)ctx)->pl[b];
    if (x->born != y->born) return x->born < y->born ? -1 : 1;
    if (x->role != y->role) return x->role < y->role ? -1 : 1;
    if (x->q != y->q) return x->q < y->q ? -1 : 1;
    if (x->nat != y->nat) return x->nat < y->nat ? -1 : 1;
    return x->pid < y->pid ? -1 : x->pid > y->pid;
}

/* one player's ageing and retirement in career season cs (skipped if already aged in cs: SM_F_AGED parity) */
static int age_one(SmWorld *w, SmSeasonEnd *s, uint32_t i, SmMoves *o)
{
    SmPlayer *p = &w->pl[i];
    uint32_t par = s->cs & 1u;
    int32_t ag, ae, ar;
    int ret = 0, e;
    if (p->club == SM_RETIRED || ((p->flags & SM_F_AGED) ? 1u : 0u) == par) return SM_OK;
    p->flags = (uint8_t)((p->flags & ~SM_F_AGED) | (par ? SM_F_AGED : 0u));
    ag = age_y(w, s->cs + 1u) - p->born;
    if (w->ageing == SM_AGEING_SI) {             /* (ageing off: only the unsigned free agents leave, no draws) */
        ae = ag - (p->role == SM_G ? SM_GK_AGE_SHIFT : 0);
        p->q = (uint16_t)clampq((int32_t)p->q + curve_age(ae) + ih(&s->rng[0], SM_AGE_K));
        ar = ag - (p->role == SM_G ? SM_RETIRE_GK_SHIFT : 0);
        ret = chance(&s->rng[0], curve_retire(ar));
        if (ret && p->club >= 0 && is_human(w, (uint32_t)p->club)) {   /* nothing fills it: never below its minima */
            const SmClub *h = &w->cl[p->club];
            ret = h->n > SM_SQUAD_MIN && h->rc[p->role] > ROLE_MIN[p->role];
        }
    }
    if (ret || (p->club == SM_FA && (ag >= SM_FA_RETIRE_AGE || (int32_t)s->cs - (int32_t)p->fa_since >= 1))) {
        if ((e = moves_add_s(o, w, s->cs, SM_K_RETIRE, SM_R_AGE, i, p->club, SM_RETIRED, 0))) return e;
        if (on_loan(p)) loan_end(w, p);          /* (4.3: retired on loan - the loan ends, no money) */
        if (p->club >= 0) rem(w, &w->cl[p->club], i);
        p->club = SM_RETIRED;
    }
    return SM_OK;
}

int sm_season_end_begin(SmWorld *w, SmSeasonEnd *s, const SmTable *t, uint32_t nt, const uint8_t *cset, uint32_t cs,
                        int native, const uint16_t *divs, SwcArena *a)
{
    uint32_t mark, i, k;
    uint32_t *tabi;
    uint16_t *pts, *gms;
    uint8_t bits[SM_MKT_NCO / 8];
    int e = SM_OK;
    if (!w || !s || !a || !s->smed || (nt && !t) || (w->ageing != SM_AGEING_NO && w->ageing != SM_AGEING_SI))
        return SM_E_ARG;
    if (w->open >= 2 || w->lg_open) return SM_E_OPEN;   /* (row 13: window instances between two buyers may stay open) */
    if (w->nco > SM_MKT_NCO || cs >= SM_SEASON_MAX || (native ? cs != w->season : cs != w->season && cs + 1u != w->season)
        || (!w->c6 && (cset || !native)))
        return SM_E_ARG;
    for (i = 0; i < SM_MKT_NCO / 8; i++) bits[i] = 0;
    for (i = 0; i < SM_MKT_NCO; i++) {           /* (a country once a career season: c6 = cs - 1) */
        int in = cset ? (cset[i >> 3] >> (i & 7u)) & 1 : i < w->nco && (!w->c6 || w->c6[i] == (uint8_t)(cs - 1u));
        if (!in) continue;
        if (i >= w->nco || (w->c6 && w->c6[i] != (uint8_t)(cs - 1u))) return SM_E_ARG;
        bits[i >> 3] |= (uint8_t)(1u << (i & 7u));
    }
    for (i = 0; i < nt; i++)                     /* (a table of <= nc rows: its places below SM_PLACE_DOWN, deviation 2) */
        if (t[i].n > w->nc || t[i].country >= w->nco || t[i].local >= w->co[t[i].country].nd || !(bits[t[i].country >> 3] >> (t[i].country & 7u) & 1u))
            return SM_E_ARG;
    if (divs)                                    /* (P1, ABI 13: every club; an ending country's in its divisions, any
                                                    other club - no league, a country not ending - where it is) */
        for (i = 0; i < w->nc; i++) {
            const SmClub *c = &w->cl[i];
            uint32_t co = c->lcountry;
            if (co < w->nco && (bits[co >> 3] >> (co & 7u) & 1u) ? divs[i] >= w->co[co].nd : divs[i] != (uint16_t)c->div)
                return SM_E_DIVS;
        }
    if (w->cap - w->np < sm_room(w, 2)) return SM_E_FULL;       /* (before any change: the state is kept) */
    mark = a->used;
    tabi = swc_alloc(a, 4u * (w->ndv ? w->ndv : 1u));
    pts = swc_alloc(a, 2u * w->nc);
    gms = swc_alloc(a, 2u * w->nc);
    if (!tabi || !pts || !gms) { e = SM_E_NOMEM; goto out; }
    for (i = 0; i < nt; i++) {                   /* places, streaks, brands */
        uint32_t nn = t[i].n, d = nn > 1 ? nn - 1 : 1, g;
        g = w->co[t[i].country].d0 + t[i].local;
        tabi[g] = i + 1;
        for (k = 0; k < nn; k++) {
            SmClub *c = &w->cl[t[i].rows[3 * k]];
            int32_t b;
            pts[t[i].rows[3 * k]] = t[i].rows[3 * k + 1];
            gms[t[i].rows[3 * k]] = t[i].rows[3 * k + 2];
            c->place = (uint16_t)k; c->nplace = (uint16_t)nn;
            c->streak = k == 0 ? (uint8_t)(c->streak < 255 ? c->streak + 1 : 255) : 0;
            b = sm_asr((int32_t)c->brand * SM_BRAND_KEEP256, 8) + (int32_t)((2u * SM_BRAND_SUCC * (d - k)) / d) - SM_BRAND_SUCC;
            c->brand = (int16_t)b;
        }
    }
    if (divs) host_divs(w, bits, divs);         /* (P1: the game's divisions, no promote) */
    else if ((e = promote(w, t, tabi, pts, gms, a))) goto out;   /* (the tables are the ending countries' only) */
    w->freed = 0;
    for (i = 0; i < SM_MKT_NCO / 8; i++) s->cset[i] = bits[i];
    s->native = native ? 1u : 0u; s->cs = (uint16_t)cs; s->pad = 0;
    se_enter(w, s, 0);
    if (w->nln) s->phase = SE_LOANS, s->next = 0;   /* (4.3: the armed loans settle first - after the promotions,
                                                    before the ageing; then the first group again, se_enter) */
    w->open = 2;
out:
    swc_reset(a, mark);
    return e;
}

/* MC 30/11 (driver 5.0 S1): every item of a season end has a bound on its moves - its units (SE_ITEM: the ageing's
   player 1, a club's contract ends or money SM_SE_W_CLUB, a loan SM_SE_W_LOAN, the medians none) or, for the lists'
   fills, SM_SE_FILL_LIMIT - so a slice of `budget` units appends at most max(budget, SM_SQUAD_CAP) + SM_SE_FILL_LIMIT
   moves (docs/market.md 5d). SM_CHECKS builds check it after every item (SM_E_STATE); SM_RED_SEBOUND = its red twin
   (a loan's bound 1, the units before the split: a loan's end + its parent's release FAILs it) */
#if defined(SM_CHECKS) || defined(SM_RED_SEBOUND)
#define SE_ITEM(b)  (ion = o->n, ib = (uint32_t)(b))
#define SE_BOUND()  do { if (o->n - ion > ib) { e = SM_E_STATE; goto out; } } while (0)
#else
#define SE_ITEM(b)  ((void)0)
#define SE_BOUND()  ((void)0)
#endif
#ifdef SM_RED_SEBOUND
#define SE_LOAN_BOUND 1u
#else
#define SE_LOAN_BOUND SM_SE_W_LOAN
#endif

int sm_season_end_step(SmWorld *w, SmSeasonEnd *s, uint32_t budget, SmMoves *o, SwcArena *a)
{
    const SmProfile *pf;
    uint32_t mark, i, j, k, done = 0, cost;
#if defined(SM_CHECKS) || defined(SM_RED_SEBOUND)
    uint32_t ion, ib = 0;
#endif
    int e = SM_OK;
    if (!w || !s || !o || !a || !s->smed) return SM_E_ARG;
    if (s->phase < SE_AGE || s->phase > SE_LOANS || w->open != 2) return SM_E_STATE;
#if defined(SM_CHECKS) || defined(SM_RED_SEBOUND)
    ion = o->n;                                  /* (outside any item: no move) */
#endif
    pf = &sm_profiles[w->profile];
    if (w->cap - w->np < se_need(w, s)) return SM_E_FULL;   /* (the youngsters still to come, before any change) */
    mark = a->used;
    if (s->phase == SE_LOANS) {                  /* 4.3 (C6 settle, oracle_i loan_settle): the ARMED loans whose borrower
                                                    ends now (its league country in cset; at a native end the clubs with
                                                    no league too), in deal order - OBLIG_COND met (STAY_UP: not relegated
                                                    at this end; PLACE: final place < arg) or RIGHT taken (the player in
                                                    the borrower's XI and the cash; a human deal: sm_loan_right's yes,
                                                    ABI 16): LOAN_BUY, the price paid, he stays;
                                                    else LOAN_END, back to the parent (over SM_SQUAD_MAX: its release).
                                                    MC 30/11 (driver 5.0 S1): one item a loan, SM_SE_W_LOAN units (its
                                                    moves: at most 2), sliced; s->next = the loans already gone through
                                                    and kept - at every slice's end ln is compacted again (the settled
                                                    ones out), so between two slices it is a valid table */
        uint32_t k = s->next, nl = w->nln;
        if (k > nl) { e = SM_E_STATE; goto out; }
        for (i = k; i < nl; i++) {
            SmLoan l = w->ln[i];
            SmClub *b = &w->cl[l.borrower], *par = &w->cl[l.parent];
            uint32_t x = find_pid(w, SM_LN_PID(&l)), co = b->lcountry, kd = l.kind & SM_LK_KIND;
            int met = 0;
            if (budget && done && done + SM_SE_W_LOAN > budget) break;
            done += SM_SE_W_LOAN;
            SE_ITEM(SE_LOAN_BOUND);
            if (!(l.kind & SM_LK_ARMED) || !(co < w->nco ? cset_has(s, co) : s->native)) { w->ln[k++] = l; continue; }
            if (kd == SM_LOAN_OBLIG_COND)
                met = SM_LN_COND(&l) == SM_LC_STAY_UP ? !(b->place & SM_PLACE_DOWN)
                    : SM_LN_COND(&l) == SM_LC_PLACE ? co < w->nco && b->nplace && (b->place & SM_PLACE_MASK) < SM_LN_ARG(&l) : 0;
            else if (kd == SM_LOAN_RIGHT) {
#ifndef SM_RED_HRSETTLE                         /* (the host's red twin: the CPU rule for a human RIGHT) */
                if ((l.kind & SM_LK_HUMAN) && is_human(w, l.borrower)) met = SM_LN_COND(&l) == 1u;   /* (ABI 16: the
                                                    human's choice, sm_loan_right; the host checked its bank) */
                else
#endif
                {
                    uint32_t ids[11], n = xi_ids(w, b, ids);
                    met = in_list(ids, n, x) && b->cash >= SM_LN_PRICE(&l);
                }
            }
            w->pl[x].fa_since = (uint16_t)w->season;   /* (4.3 FIFA loans, option A: bought = a new registration,
                                                    back at the parent = the count restarts) */
            if (met) {
                b->cash -= SM_LN_PRICE(&l);
                par->cash += SM_LN_PRICE(&l);
                e = moves_add_s(o, w, s->cs, SM_K_LOAN_BUY, kd == SM_LOAN_RIGHT ? SM_R_RIGHT : SM_R_STAY_UP + SM_LN_COND(&l) - 1u,
                                x, l.parent, l.borrower, SM_LN_PRICE(&l));
            } else {
                if (par->n >= SM_SQUAD_CAP) { e = SM_E_STATE; break; }   /* (loan i kept: nothing moved) */
                rem(w, b, x);
                add(w, par, x);
                w->pl[x].club = (int16_t)l.parent;
                e = moves_add_s(o, w, s->cs, SM_K_LOAN_END, SM_R_RETURN, x, l.borrower, l.parent, 0);
                if (!e && par->n > SM_SQUAD_MAX) e = release(w, par, o);
            }
#if defined(SM_CHECKS) || defined(SM_RED_SEBOUND)
            if (!e && o->n - ion > ib) e = SM_E_STATE;   /* (SE_BOUND, inside the loop: ln compacted below first) */
#endif
            if (e) { i++; break; }
        }
        {   /* the loans not gone through yet follow the kept ones: ln valid again, nln the table's new size */
            uint32_t j = k;
            for (; i < nl; i++) w->ln[j++] = w->ln[i];
            w->nln = j;
        }
        s->next = k;
        if (e) goto out;
        if (k < w->nln) { e = SM_MORE; goto out; }
        se_enter(w, s, 0);
    }
    for (;;) {
        SE_BOUND();                              /* (the last item's moves within its bound) */
        if (s->phase == SE_AGE && s->next >= w->nc + (s->grp == SM_SE_NATIVE ? 1u : 0u)) {
            s->phase = SE_CONTRACT; s->next = 0;
            stream_s(&s->rng[0], w, s->cs, "cend", s->grp);
        }
        if (s->phase == SE_CONTRACT && s->next >= w->nc) {
            if (!s->native) { s->phase = SE_MEDIANS; s->next = 0; }
            else if (s->grp != SM_SE_NATIVE) {   /* round 1: the country has aged in career season cs */
                if (w->c6) w->c6[s->grp] = (uint8_t)s->cs;
                se_enter(w, s, s->grp + 1u);
            } else {                             /* the native end's world-wide part: the drift, season + 1; round 2 */
                uint32_t n = 0, sum = 0;
                for (i = 0; i < w->nc; i++) for (j = 0; j < w->cl[i].n; j++) { sum += w->pl[w->cl[i].players[j]].q; n++; }
                w->drift = (n ? (int32_t)(sum / n) : 0) - w->q0;
                w->season++;
                se_enter(w, s, 0);
            }
            continue;
        }
        if (s->phase == SE_MONEY && s->next >= w->nc) {
            if (s->grp == SM_SE_NATIVE) s->phase = SE_LISTS;
            else {                               /* (alone: the country has ended career season cs) */
                if (w->c6 && !s->native) w->c6[s->grp] = (uint8_t)s->cs;
                se_enter(w, s, s->grp + 1u);
            }
            continue;
        }
        if (s->phase == SE_LISTS) {              /* (the new levels and q: the next windows' lists) */
            if (budget && done && done + SM_SE_W_LISTS * w->np > budget) { e = SM_MORE; goto out; }
            if (w->ageing == SM_AGEING_SI) {     /* MC 15/11 (h3, decisions a + c): after every group of the end, a
                                                    club of it still short gets youth players (fill_need's order;
                                                    oracle_i youth_gk; stream ygk of the club; pids after every
                                                    youngster of the end), at most SM_SE_FILL_LIMIT in the end. Here,
                                                    after the lists' budget check: it runs once */
                uint32_t nf = 0;
                SE_ITEM(SM_SE_FILL_LIMIT);
                for (i = 0; i < w->nc; i++) {
                    SmClub *c = &w->cl[i];
                    SwcRng gr;
                    uint32_t g = 0, co = c->lcountry;
                    int r, why;
                    if ((co < w->nco ? !cset_has(s, co) : !s->native) || is_human(w, i)) continue;
                    while ((r = fill_need(c, &why)) >= 0 && c->n < SM_SQUAD_MAX && nf < SM_SE_FILL_LIMIT) {
                        if (!g++) stream_s(&gr, w, s->cs, "ygk", i);
                        if ((e = make_player(w, c, 1, r, why, o, &gr, s->cs + 1u))) goto out;
                        nf++;
                    }
                }
            }
            SE_BOUND();
            if (w->lst) { if ((e = lists_build(w, w->lst, w->nl, a))) goto out; w->lst_np = w->np; }
            s->phase = 0;
            w->open = w->nwin ? 1u : 0u;         /* (row 13: the instances still open) */
            break;
        }
        if (s->phase == SE_AGE && s->next == w->nc) {      /* the native group's free agents, canonical order */
            uint32_t *fa, nfa = 0, nsub, par = s->cs & 1u, quota;
            if (budget && done && done + 1u > budget) { e = SM_MORE; goto out; }
            if (!(fa = swc_alloc(a, 4u * (w->np ? w->np : 1u)))) { e = SM_E_NOMEM; goto out; }
            for (i = 0; i < w->np; i++)
                if (w->pl[i].club == SM_FA && ((w->pl[i].flags & SM_F_AGED) ? 1u : 0u) != par) fa[nfa++] = i;
            quota = budget ? budget - done : nfa;    /* (the aged ones are out: the rest is the order's tail) */
            nsub = nfa;
            if (quota < nfa) {                   /* only the first `quota` of the order: born <= the cutoff year, sorted
                                                    (the same prefix as the whole sort, without it at every slice) */
                uint32_t bmin = 0xFFFFu, bmax = 0, cum = 0, cut, *cnt;
                for (k = 0; k < nfa; k++) {
                    uint32_t b = w->pl[fa[k]].born;
                    if (b < bmin) bmin = b;
                    if (b > bmax) bmax = b;
                }
                if (bmax - bmin < 256u && (cnt = swc_alloc(a, 4u * 256u))) {
                    for (k = 0; k < 256u; k++) cnt[k] = 0;
                    for (k = 0; k < nfa; k++) cnt[w->pl[fa[k]].born - bmin]++;
                    for (cut = 0; cum + cnt[cut] < quota; cut++) cum += cnt[cut];
                    for (k = nsub = 0; k < nfa; k++) if (w->pl[fa[k]].born - bmin <= cut) fa[nsub++] = fa[k];
                }
            }
            hsort(fa, nsub, cmp_fa, w);
            for (k = 0; k < nsub; k++) {
                if (budget && done && done + 1u > budget) { e = SM_MORE; goto out; }
                done++;
                SE_ITEM(1);
                if ((e = age_one(w, s, fa[k], o))) goto out;
                SE_BOUND();
            }
            if (nsub < nfa) { e = SM_MORE; goto out; }
            swc_reset(a, mark);
            s->next = w->nc + 1u;
            continue;
        }
        if (s->phase == SE_MEDIANS) {            /* the squad-value medians of the group's levels (cs + 1's ages) */
            uint16_t *key, g = s->grp;
            int32_t *v;
            uint32_t n = 0, lo = w->nc, hi = 0;
            for (i = 0; i < w->nc; i++)          /* (the group's clubs, inline: se_club in SE_MEDIANS) */
                if (g != SM_SE_NATIVE ? w->cl[i].lcountry == g : w->cl[i].lcountry >= w->nco) {
                    if (i < lo) lo = i;
                    hi = i + 1u; n++;
                }
            cost = SM_SE_W_MEDIANS * (n ? n : 1u);
            if (budget && done && done + cost > budget) { e = SM_MORE; goto out; }
            done += cost;
            SE_ITEM(0);
            key = swc_alloc(a, 2u * (n ? n : 1u));
            v = swc_alloc(a, 4u * (n ? n : 1u));
            if (!key || !v) { e = SM_E_NOMEM; goto out; }
            n = 0;
            for (i = lo; i < hi; i++)
                if (se_club(w, s, &w->cl[i])) { key[n] = w->cl[i].level; v[n++] = squad_value_s(w, &w->cl[i], s->cs + 1u); }
            if ((e = level_medians(w, key, v, n, s->smed, a, 0, 0))) goto out;
            for (i = 0; i < w->nkeys; i++) if (s->smed[i] <= 0) s->smed[i] = 1;
            swc_reset(a, mark);
            s->phase = SE_MONEY; s->next = 0;
            stream_s(&s->rng[0], w, s->cs, "ycnt", s->grp);
            stream_s(&s->rng[1], w, s->cs, "mkpl", s->grp);
            continue;
        }
        if (s->phase == SE_CONTRACT && w->ageing != SM_AGEING_SI) { s->next = w->nc; continue; }   /* (no contract ends) */
        if (s->phase != SE_AGE || s->grp != SM_SE_NATIVE) {   /* the group's next club, inline (se_club): a group no
                                                                 longer pays a full trip a club of the world */
            uint32_t x = s->next, g = s->grp;
            if (g != SM_SE_NATIVE) while (x < w->nc && w->cl[x].lcountry != g) x++;
            else while (x < w->nc && w->cl[x].lcountry < w->nco) x++;
            if (x != s->next) { s->next = x; continue; }
        }
        i = s->next;                             /* a club of phases 1, 2, 4 */
        if (!se_club(w, s, &w->cl[i]) || (s->phase != SE_AGE && is_human(w, i))) {
            s->next++;
            continue;
        }
        if (s->phase == SE_AGE && s->grp == SM_SE_NATIVE && w->cl[i].lcountry < w->nco) {   /* (an ended country's
                                                    club, again: only its movers not aged yet cost) */
            uint32_t par = s->cs & 1u;
            cost = 0;
            for (j = 0; j < w->cl[i].n; j++) cost += ((w->pl[w->cl[i].players[j]].flags & SM_F_AGED) ? 1u : 0u) != par;
            if (!cost) cost = 1;
        } else cost = s->phase == SE_AGE ? (w->cl[i].n ? w->cl[i].n : 1u) : SM_SE_W_CLUB;
        if (budget && done && done + cost > budget) { e = SM_MORE; goto out; }
        done += cost;
        SE_ITEM(cost);
        s->next++;
        if (s->phase == SE_AGE) {                /* ageing, retirements: its players in arrival order */
            SmClub *c = &w->cl[i];
            uint32_t ids[SM_SQUAD_CAP], m = c->n;
            for (j = 0; j < m; j++) ids[j] = c->players[j];
            for (j = 0; j < m; j++) if ((e = age_one(w, s, ids[j], o))) goto out;
        } else if (s->phase == SE_CONTRACT) {    /* contract ends: outside the XI, above the minima */
            SmClub *c = &w->cl[i];
            uint32_t x[11], nx, ids[SM_SQUAD_CAP], m = c->n;
            nx = xi_ids(w, c, x);
            for (j = 0; j < m; j++) ids[j] = c->players[j];
            for (j = 0; j < m; j++) {
                SmPlayer *p = &w->pl[ids[j]];
                if (in_list(x, nx, ids[j]) || c->n <= SM_SQUAD_MIN || c->rc[p->role] <= ROLE_MIN[p->role] || on_loan(p))
                    continue;
                if (!chance(&s->rng[0], pf->contract16)) continue;
                rem(w, c, ids[j]);
                p->club = SM_FA;
                p->fa_since = (uint16_t)(s->cs + 1u);
                if ((e = moves_add_s(o, w, s->cs, SM_K_CONTRACT_END, SM_R_CONTRACT, ids[j], (int32_t)i, SM_FA, 0))) goto out;
                w->freed++;
            }
        } else {                                 /* youngsters, income, cash */
            SmClub *c = &w->cl[i];
            uint32_t ny = w->ageing != SM_AGEING_SI ? 0 : SM_YOUTH_MIN + swc_rng_below(&s->rng[0], SM_YOUTH_N);
            int32_t cap, add_;
            for (k = 0; k < ny; k++)
                if (c->n < SM_SQUAD_MAX && (e = make_player(w, c, 1, -1, SM_R_YOUTH, o, &s->rng[1], s->cs + 1u))) goto out;
            c->income = income(w, c);
            add_ = transfer_share(w, c, s->smed, s->cs + 1u) * c->income >> 8;
            cap = c->income * SM_CASH_CAP256 >> 8;
            c->cash = c->cash + add_ < cap ? c->cash + add_ : cap;
        }
    }
out:
    swc_reset(a, mark);
    return e;
}

int sm_season_end(SmWorld *w, const SmTable *t, uint32_t nt, const uint8_t *cset, uint32_t cs, int native,
                  const uint16_t *divs, SmMoves *o, SwcArena *a)
{
    SmSeasonEnd s;
    uint32_t mark;
    int e;
    if (!w || !o || !a || (nt && !t)) return SM_E_ARG;
    if (w->open >= 2) return SM_E_OPEN;
    mark = a->used;
    s.smed = swc_alloc(a, 4u * (w->nkeys ? w->nkeys : 1u));
    if (!s.smed) return SM_E_NOMEM;
    e = sm_season_end_begin(w, &s, t, nt, cset, cs, native, divs, a);
    if (!e) e = sm_season_end_step(w, &s, 0, o, a);
    swc_reset(a, mark);
    return e;
}

/* ---- hashes ----------------------------------------------------------------------------------------------------- */
void sm_hash(const SmWorld *w, uint32_t *hp, uint32_t *hc)
{
    uint32_t h = 2166136261u, i;
    uint8_t b[16];
    for (i = 0; i < w->np; i++) {
        const SmPlayer *p = &w->pl[i];
        uint16_t c = (uint16_t)p->club;
        b[0] = (uint8_t)p->pid; b[1] = (uint8_t)(p->pid >> 8); b[2] = (uint8_t)(p->pid >> 16);
        b[3] = (uint8_t)(p->pid >> 24);
        b[4] = (uint8_t)c; b[5] = (uint8_t)(c >> 8);
        b[6] = (uint8_t)p->q; b[7] = (uint8_t)(p->q >> 8);
        b[8] = (uint8_t)p->born; b[9] = (uint8_t)(p->born >> 8);
        b[10] = (uint8_t)(p->flags & (SM_F_GEN | SM_F_FILLER));
        h = swc_fnv1a_more(h, b, 11);
    }
    *hp = h;
    h = 2166136261u;
    for (i = 0; i < w->nc; i++) {
        const SmClub *c = &w->cl[i];
        uint32_t ca = (uint32_t)c->cash, in = (uint32_t)c->income;
        uint16_t br = (uint16_t)c->brand;
        b[0] = (uint8_t)ca; b[1] = (uint8_t)(ca >> 8); b[2] = (uint8_t)(ca >> 16); b[3] = (uint8_t)(ca >> 24);
        b[4] = (uint8_t)in; b[5] = (uint8_t)(in >> 8); b[6] = (uint8_t)(in >> 16); b[7] = (uint8_t)(in >> 24);
        b[8] = (uint8_t)br; b[9] = (uint8_t)(br >> 8);
        b[10] = c->streak;
        b[11] = c->div < 0 ? 255 : (uint8_t)c->div;
        b[12] = (uint8_t)c->level; b[13] = (uint8_t)(c->level >> 8);
        h = swc_fnv1a_more(h, b, 14);
    }
    *hc = h;
}
