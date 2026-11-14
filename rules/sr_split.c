/*
 * sr_split.c -- mid-season splits (S4): one division's split spec compiled into the exe's SP_TAB entry, byte for
 * byte the Mod's tools/split.py entry() (its _round_robin / _orient / schedule / matrix as they are). The oracle
 * is split.py itself (tests/rules/s4split.py, read-only from a Mod checkout, as check.sh runs the Mod's C).
 *
 * Copyright (c) 2026 Davide Lorigliola. MIT licence (LICENSE).
 */
#include "swosrules.h"

typedef uint8_t  u8;
typedef uint16_t u16;
typedef int32_t  i32;
typedef uint32_t u32;

#define NP (SR_SPLIT_N * (SR_SPLIT_N - 1) / 2)

i32 sr_split_days_before(i32 n, i32 games)
{
    return n < 2 ? 0 : n * (n - 1) / 2 / (n / 2) * games;
}

/* split.py _round_robin: the circle method, a bye for odd m; flat pairs round by round */
static i32 round_robin(i32 m, sr_split_work *w, i32 *nrounds)
{
    u8 lst[SR_SPLIT_N + 1], t;
    const i32 k = m + (m & 1);
    i32 np = 0;
    for (i32 i = 0; i < k; i++) lst[i] = (u8)i;
    for (i32 r = 0; r < k - 1; r++) {
        for (i32 i = 0; i < k / 2; i++) {
            const u8 a = lst[i], b = lst[k - 1 - i];
            if ((a > b ? a : b) < m) { w->fa[np] = a; w->fb[np] = b; w->rnd[np] = (u8)r; np++; }
        }
        t = lst[k - 1];                                     /* [lst[0]] + [lst[-1]] + lst[1:-1] */
        for (i32 i = k - 1; i > 1; i--) lst[i] = lst[i - 1];
        lst[1] = t;
    }
    *nrounds = k - 1;
    return np;
}

/* the run a team would have after playing at home (side 1) / away (0) */
static i32 nrun(const sr_split_work *w, i32 t, i32 side) { return w->last[t] == side ? w->run[t] + 1 : 1; }

/* the entry of a dfs() frame at depth d with cost: 1 a frame to iterate, 0 returned at once */
static i32 enter(sr_split_work *w, i32 d, i32 cost, i32 np, i32 m, u32 *nodes, i32 *bestc)
{
    ++*nodes;
    if (*bestc >= 0 && (cost >= *bestc || *nodes > SR_SPLIT_NODES)) return 0;
    if (*bestc < 0 && *nodes > SR_SPLIT_FIRST) return 0;      /* ours (split.py: none): the search unwinds, refused */
    if (d == np) {
        *bestc = cost;
        for (i32 i = 0; i < np; i++) w->best[i][0] = w->out[i][0], w->best[i][1] = w->out[i][1];
        return 0;
    }
    const u8 a = w->fa[d], b = w->fb[d];
    i32 no = 0, s[2] = { 0, 0 };
    for (i32 o = 0; o < 2; o++) {
        const u8 h = o ? b : a, v = o ? a : b;
        if (w->home[h] + 1 > w->want[h] || w->rem[v] - 1 < w->want[v] - w->home[v]) continue;
        const i32 rh = nrun(w, h, 1), rv = nrun(w, v, 0);
        w->oh[d][no] = h; w->ov[d][no] = v;
        w->oc[d][no] = (u16)(cost + (rh >= 3) + (rv >= 3));
        s[no] = rh + rv;
        no++;
    }
    if (m > 10 && no == 2 && (w->oc[d][1] < w->oc[d][0] || (w->oc[d][1] == w->oc[d][0] && s[1] < s[0]))) {
        u8 t = w->oh[d][0]; w->oh[d][0] = w->oh[d][1]; w->oh[d][1] = t;   /* (a stable sort on (cost, runs)) */
        t = w->ov[d][0]; w->ov[d][0] = w->ov[d][1]; w->ov[d][1] = t;
        const u16 c = w->oc[d][0]; w->oc[d][0] = w->oc[d][1]; w->oc[d][1] = c;
    }
    w->no[d] = (u8)no;
    w->cur[d] = 0;
    return 1;
}

static void apply(sr_split_work *w, i32 d, i32 j)
{
    const u8 h = w->oh[d][j], v = w->ov[d][j];
    const i32 rh = nrun(w, h, 1), rv = nrun(w, v, 0);
    w->sl[d][0] = w->last[h]; w->sr_[d][0] = w->run[h]; w->sl[d][1] = w->last[v]; w->sr_[d][1] = w->run[v];
    w->last[h] = 1; w->run[h] = (int8_t)rh; w->last[v] = 0; w->run[v] = (int8_t)rv;
    w->home[h]++;
    w->out[d][0] = h; w->out[d][1] = v;
    w->rem[w->fa[d]]--; w->rem[w->fb[d]]--;
}

static void undo(sr_split_work *w, i32 d, i32 j)
{
    const u8 h = w->oh[d][j], v = w->ov[d][j];
    w->rem[w->fa[d]]++; w->rem[w->fb[d]]++;
    w->home[h]--;
    w->last[v] = w->sl[d][1]; w->run[v] = w->sr_[d][1]; w->last[h] = w->sl[d][0]; w->run[h] = w->sr_[d][0];
}

i32 sr_split_orient(i32 m, sr_split_work *w, u8 (*day)[SR_SPLIT_N / 2][3], i32 *npr)
{
    i32 nr, bestc = -1;
    u32 nodes = 0;
    if (!w || !day || m < 2 || m > SR_SPLIT_N) return -1;
    const i32 np = round_robin(m, w, &nr);
    const i32 games = m - 1, lo = games / 2, extra = m * games / 2 - m * lo;
    for (i32 p = 0; p < m; p++) {
        w->want[p] = (u8)(lo + (p < extra));
        w->home[p] = 0; w->last[p] = -1; w->run[p] = 0; w->rem[p] = 0;
    }
    for (i32 i = 0; i < np; i++) w->rem[w->fa[i]]++, w->rem[w->fb[i]]++;
    if (enter(w, 0, 0, np, m, &nodes, &bestc))
        for (i32 d = 0; d >= 0;) {
            if (w->cur[d] > 0) {
                undo(w, d, w->cur[d] - 1);
                if (bestc == 0) { d--; continue; }
            }
            if (w->cur[d] == w->no[d]) { d--; continue; }
            const i32 j = w->cur[d]++;
            apply(w, d, j);
            if (enter(w, d + 1, w->oc[d][j], np, m, &nodes, &bestc)) d++;
        }
    if (bestc < 0) return -1;
    const i32 per = np / nr;
    for (i32 i = 0; i < np; i++) {
        day[w->rnd[i]][i % per][0] = w->best[i][0];
        day[w->rnd[i]][i % per][1] = w->best[i][1];
    }
    *npr = per;
    return nr;
}

/* split.py schedule(): the days after the split, [(home place, away place, group)] a day, places global */
static i32 schedule(const sr_split_stage *st, sr_split_work *w, i32 base)
{
    i32 nd = 0, start = 0;
    for (i32 g = 0; g < st->ngroups; g++) {
        const i32 m = st->groups[g], r = st->rounds[g];
        i32 R = 0, per = 0;
        if (r) {
            R = sr_split_orient(m, w, w->one, &per);
            if (R < 0) return -1;
        }
        for (i32 k = 0; k < r; k++)
            for (i32 q = 0; q < R; q++) {
                const i32 dd = base + k * R + q;
                if (dd >= SR_SPLIT_DAYS) return -1;
                while (nd <= k * R + q) w->dn[base + nd++] = 0;
                for (i32 x = 0; x < per; x++) {
                    u8 *o = w->days[dd][w->dn[dd]++];
                    const u8 a = w->one[q][x][0], b = w->one[q][x][1];
                    o[0] = (u8)(start + (k % 2 ? b : a)); o[1] = (u8)(start + (k % 2 ? a : b)); o[2] = (u8)g;
                }
            }
        start += m;
    }
    return nd;
}

/* split.py matrix(): n x n, [a n + b] = 1 a hosts b after the split, 0 b does, 2 the calendar's (balance tie) */
static void matrix(const u8 *table, i32 ntable, i32 n, i32 games, i32 cycles, i32 home, sr_split_work *w, u8 *out)
{
    for (i32 a = 0; a < n; a++) for (i32 b = 0; b < n; b++) w->hb[a][b] = 0;
    for (i32 c = 0; c < games; c++) {
        const i32 swap = (cycles - c) & 1;
        for (i32 i = 0; i < ntable; i++) {
            const u8 a = table[2 * i + swap], b = table[2 * i + 1 - swap];
            if (a >= n || b >= n) continue;
            if (home == SR_SPLIT_BALANCE) w->hb[a][b]++;
            else if (c == home - 2) w->hb[a][b] = 1;        /* (reverseK: a hosted b in meeting K) */
        }
    }
    for (i32 a = 0; a < n; a++)
        for (i32 b = 0; b < n; b++)
            out[a * n + b] = (u8)(a == b ? 0 : home == SR_SPLIT_BALANCE
                                  ? (w->hb[a][b] < w->hb[b][a] ? 1 : w->hb[a][b] > w->hb[b][a] ? 0 : 2) : w->hb[b][a]);
}

static void p16(u8 *o, u32 v) { o[0] = (u8)v; o[1] = (u8)(v >> 8); }

i32 sr_split_entry(const sr_split_spec *sp, const u8 *table, i32 ntable, sr_split_work *w, u8 *out, i32 max)
{
    if (!sp || !w || !out || (ntable && !table)) return -1;
    const i32 n = sp->n, ns = sp->nstages, games = sp->games;
    if (n < 2 || n > SR_SPLIT_N || ns > SR_SPLIT_STAGES || games > 4) return -1;
    const i32 d1 = sr_split_days_before(n, games), cycles = games + (ns ? 1 : 0);
    i32 nd = 0, npairs = 0;
    u8 j0[SR_SPLIT_STAGES], gs[SR_SPLIT_STAGES][4], ng[SR_SPLIT_STAGES], fl[SR_SPLIT_STAGES], hasmat[SR_SPLIT_STAGES];
    for (i32 k = 0; k < ns; k++) {
        const sr_split_stage *st = &sp->st[k];
        if (st->after != d1 + nd) return -1;                /* (each stage where the last ends) */
        j0[k] = (u8)nd;
        hasmat[k] = 0;
        if (st->fixtures) {
            i32 mx = 0;
            if (st->has_mem) for (i32 c = 0; c < n; c++) mx = st->mem[c] > mx ? st->mem[c] : mx;
            ng[k] = (u8)(st->has_mem ? mx + 1 : 1);
            if (ng[k] > 4) return -1;
            for (i32 g = 0; g < ng[k]; g++) {
                i32 c = 0;
                if (st->has_mem) { for (i32 x = 0; x < n; x++) c += st->mem[x] == g; } else c = n;
                if (!c) return -1;
                gs[k][g] = (u8)c;
            }
            fl[k] = (u8)((st->reset ? 1 : 0) | 4 | (st->has_mem ? 8 : 0) | (st->wins ? 16 : 0));
            for (i32 d = 0, q = st->fday0; d < st->nfdays; d++) {
                if (nd >= SR_SPLIT_DAYS || q + d >= SR_SPLIT_DAYS) return -1;
                i32 pi = 0;
                for (i32 e = 0; e < st->fday0 + d; e++) pi += sp->fcount[e];
                w->dn[nd] = 0;
                for (i32 x = 0; x < sp->fcount[st->fday0 + d]; x++) {
                    u8 *o = w->days[nd][w->dn[nd]++];
                    o[0] = sp->fpair[2 * (pi + x)]; o[1] = sp->fpair[2 * (pi + x) + 1]; o[2] = 0;
                    if (o[0] >= n || o[1] >= n || w->dn[nd] > SR_SPLIT_N / 2) return -1;
                }
                nd++;
            }
            continue;
        }
        i32 sum = 0, single = 0;
        if (!st->ngroups || st->ngroups > 4) return -1;
        ng[k] = st->ngroups;
        for (i32 g = 0; g < st->ngroups; g++) { gs[k][g] = st->groups[g]; sum += st->groups[g]; single |= st->rounds[g] == 1; }
        if (sum != n) return -1;
        fl[k] = (u8)((st->reset ? 1 : 0) | (st->keep ? 2 : 0) | (st->has_perm ? 0x20 : 0));
        hasmat[k] = (u8)(st->home != SR_SPLIT_SEEDED && single);
        if (st->home > SR_SPLIT_BALANCE && games <= st->home - 2) return -1;   /* (reverseK needs K meetings) */
        const i32 sd = schedule(st, w, nd);
        if (sd < 0) return -1;
        if (hasmat[k])
            for (i32 d = nd; d < nd + sd; d++)
                for (i32 x = 0; x < w->dn[d]; x++) w->days[d][x][2] = (u8)(st->rounds[w->days[d][x][2]] == 1);
        else
            for (i32 d = nd; d < nd + sd; d++) for (i32 x = 0; x < w->dn[d]; x++) w->days[d][x][2] = 0;
        nd += sd;
    }
    for (i32 d = 0; d < nd; d++) npairs += w->dn[d];
    if (d1 + nd > SR_SPLIT_DAYS || (sp->nweeks && sp->nweeks != d1 + nd)) return -1;
    const i32 o_counts = 16 + 28 * ns, o_firsts = o_counts + nd + (nd & 1), o_pairs = o_firsts + 2 * nd;
    const i32 o = o_pairs + 3 * npairs;
    i32 mats = 0;                                           /* the tail's size: matrices, perms, members, weeks */
    for (i32 k = 0; k < ns; k++)
        mats += (hasmat[k] ? n * n : 0) + (sp->st[k].has_perm ? n : 0) + (sp->st[k].fixtures && sp->st[k].has_mem ? n : 0)
              + (k == 0 && sp->nweeks ? sp->nweeks : 0);
    i32 length = o + mats;
    length += -length & 3;
    if (length > max) return -2;
    for (i32 i = 0; i < length; i++) out[i] = 0;
    out[0] = sp->world; out[1] = sp->file; out[2] = sp->div; out[3] = (u8)n;
    out[4] = (u8)cycles; out[5] = (u8)d1; out[6] = (u8)nd; out[7] = (u8)ns;
    p16(out + 8, (u32)o_counts); p16(out + 10, (u32)o_firsts); p16(out + 12, (u32)o_pairs); p16(out + 14, (u32)length);
    for (i32 d = 0, kk = 0; d < nd; d++) {
        out[o_counts + d] = w->dn[d];
        p16(out + o_firsts + 2 * d, (u32)kk);
        for (i32 x = 0; x < w->dn[d]; x++, kk++)
            for (i32 c = 0; c < 3; c++) out[o_pairs + 3 * kk + c] = w->days[d][x][c];
    }
    i32 t = o;
    for (i32 k = 0; k < ns; k++) {
        const sr_split_stage *st = &sp->st[k];
        u8 *r = out + 16 + 28 * k;
        r[0] = j0[k]; r[1] = ng[k]; r[2] = fl[k];
        for (i32 g = 0, start = 0; g < ng[k]; g++) {
            r[4 + 3 * g] = (u8)start; r[5 + 3 * g] = gs[k][g]; r[6 + 3 * g] = st->fixtures ? 0 : st->points[g];
            start += gs[k][g];
        }
        if (hasmat[k]) {
            p16(r + 16, (u32)t);
            matrix(table, ntable, n, games, cycles, st->home, w, out + t);
            t += n * n;
        }
        if (st->has_perm) { p16(r + 18, (u32)t); for (i32 c = 0; c < n; c++) out[t + c] = st->perm[c]; t += n; }
        if (st->fixtures && st->has_mem) { p16(r + 20, (u32)t); for (i32 c = 0; c < n; c++) out[t + c] = st->mem[c]; t += n; }
        r[22] = st->cb; r[23] = st->table; r[24] = st->annual;
        if (k == 0 && sp->nweeks) { p16(r + 26, (u32)t); for (i32 d = 0; d < sp->nweeks; d++) out[t + d] = sp->weeks[d]; t += sp->nweeks; }
    }
    return length;
}
