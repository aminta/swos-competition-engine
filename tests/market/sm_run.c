/* The market module's host test runner: loads a world snapshot (world.smw) and the driver's final tables
   (tables-*.smt), both written by the Mod's tools/cpumarket/smw.py from oracle v3i, plays oracle_i.run()'s order
   (init; per season: the summer window from season 2, the winter window, the season end) and writes the moves TSV and
   the trace TSV in oracle_i's format, for tests/market/check.sh to diff against the goldens.

   The host keeps every record ever made (all[], by pid): the trace hashes it, retired players included, as the
   oracle does. By default the engine keeps its role lists (SmWorld.lst) and the host compacts after every season
   end (sm_compact); SM_RUN_PLAIN=1: neither (the lists rebuilt in every window, the retired records left in pl).

   sm_run WORLD.smw TABLES.smt (SMT2) PROFILE(realistic|calm) SEED MOVES.tsv TRACE.tsv [SEASONS] */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "swosmarket.h"
#include "sm_rules.h"                            /* (SM_SE_FILL_MAX: the season-end slice bound) */

static unsigned char *buf;
typedef struct {                                /* an SMT2 event: 'W' window / 'H' league half / 'E' season end; row 13:
                                                   'G' / 'S' / 'X' a group instance's begin / step / close */
    uint8_t type, kind;                         /* kind: the window's (0 summer, 1 winter), the leg, the native flag */
    uint16_t season;                            /* (E: the career season it belongs to) */
    uint16_t g, upto;                           /* (G / S / X: the group's id - its smallest home; S: its buyers done) */
    uint32_t wno, nco, nt;
    uint8_t cset[SM_MKT_NCO / 8];
    SmTable *t;
} Ev;
static size_t blen, bpos;

static void die(const char *m) { fprintf(stderr, "sm_run: %s\n", m); exit(2); }
static unsigned char *slurp(const char *fn, size_t *n)
{
    FILE *f = fopen(fn, "rb");
    unsigned char *b;
    long l;
    if (!f) die(fn);
    fseek(f, 0, SEEK_END); l = ftell(f); fseek(f, 0, SEEK_SET);
    b = malloc((size_t)l + 1);
    if (!b || fread(b, 1, (size_t)l, f) != (size_t)l) die(fn);
    fclose(f);
    *n = (size_t)l;
    return b;
}
static uint32_t u8(void) { if (bpos + 1 > blen) die("short file"); return buf[bpos++]; }
static uint32_t u16(void) { uint32_t x = u8(); return x | u8() << 8; }

static SmPlayer *all;
static uint32_t nall, capall;

static void keep(const SmWorld *w)               /* the host's copy of every record, by pid */
{
    uint32_t i;
    if (w->next_pid > capall) {
        capall = w->next_pid * 2;
        all = realloc(all, capall * sizeof *all);
        if (!all) die("memory");
    }
    for (i = 0; i < w->np; i++) all[w->pl[i].pid] = w->pl[i];
    nall = w->next_pid;
}

/* 4.3 loans (engine step 2): the records' invariants at every trace point - a live record's player at the borrower,
   marked on loan, once; a CPU pair; never EUROPE (MC 22/11 Q-L3, the red twin); the caps from the records (6 out, 6 in,
   3 a pair a season: the over-21s); every marked player with his record. The live peak for the report. */
static uint32_t ln_peak, *ln_ser, ln_nser, ln_cser;   /* (the live count at every trace point: the p99) */
static int cmp_u64(const void *a, const void *b) { uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b; return x < y ? -1 : x > y; }
static int cmp_u32(const void *a, const void *b) { uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b; return x < y ? -1 : x > y; }
static uint32_t ln_p99(void)
{
    if (!ln_nser) return 0;
    qsort(ln_ser, ln_nser, 4, cmp_u32);
    return ln_ser[(99u * ln_nser + 99u) / 100u - 1u];
}
static void ln_check(const SmWorld *w)
{
    uint32_t i, j, live = 0, marked = 0, nk = 0;
    uint8_t *out, *in;
    uint64_t *key;
    if (!w->loans && !w->nln) return;
    if (!(out = calloc(2u * w->nc + 2u, 1)) || !(key = malloc(8u * w->nln + 8u))) die("memory");
    in = out + w->nc;
    for (i = 0; i < w->nln; i++) {
        const SmLoan *l = &w->ln[i];
        uint32_t lo = 0, hi = w->np, m, pair = 0;
        if (SM_LN_COND(l) == SM_LC_EUROPE) die("loans: a CPU deal with a Europe clause");
        if (l->parent >= w->nc || l->borrower >= w->nc || l->parent == l->borrower) die("loans: the clubs");
        if ((w->human && (l->parent == w->human - 1u || l->borrower == w->human - 1u))
            || (w->human2 && (l->parent == w->human2 - 1u || l->borrower == w->human2 - 1u))) die("loans: a human club");
        if (l->kind & SM_LK_VOID) { if (l->kind & SM_LK_ARMED) die("loans: an armed VOID record"); continue; }
        live++;
        while (lo < hi) { m = (lo + hi) / 2; if (w->pl[m].pid < SM_LN_PID(l)) lo = m + 1; else hi = m; }
        if (lo >= w->np || w->pl[lo].pid != SM_LN_PID(l) || w->pl[lo].club != (int16_t)l->borrower || w->pl[lo].fa_since != SM_FA_LOAN)
            die("loans: a record's player not at the borrower on loan");
        key[nk++] = (uint64_t)l->parent << 20 | (uint64_t)l->borrower;   /* (FIFA-exact, MC 26/11: the pair at any age) */
        (void)pair;
        if (l->kind & SM_LK_YOUNG) continue;     /* (SM_LK_YOUNG = loan_free at the deal: outside the 6 / 6) */
        if (++out[l->parent] > SM_LOAN_OUT_MAX || ++in[l->borrower] > SM_LOAN_IN_MAX) die("loans: 6 out / 6 in passed");
    }
    qsort(key, nk, 8, cmp_u64);                  /* (3 live a pair: equal keys in a run) */
    for (i = j = 0; i < nk; i++) {
        j = i && key[i] == key[i - 1] ? j + 1 : 1;
        if (j > SM_LOAN_PAIR_MAX) die("loans: 3 live a pair passed");
    }
    free(key);
    for (i = 0; i < w->np; i++) marked += w->pl[i].club >= 0 && w->pl[i].fa_since == SM_FA_LOAN;
    if (marked != live) die("loans: a player on loan without his record (or two records)");
    if (live > ln_peak) ln_peak = live;
    if (ln_nser == ln_cser && !(ln_ser = realloc(ln_ser, 4u * (ln_cser = ln_cser ? 2u * ln_cser : 1024u)))) die("memory");
    ln_ser[ln_nser++] = live;
    free(out);
}

static void trace(FILE *f, const char *step, uint32_t season, uint32_t k, const SmWorld *w)
{
    uint32_t hp, hc;
    SmWorld v = *w;
    ln_check(w);
    keep(w);
    v.pl = all; v.np = nall;
    sm_hash(&v, &hp, &hc);
    fprintf(f, "%s\t%u\t%u\t%08x\t%08x\n", step, season, k, hp, hc);
}

static void moves(FILE *f, const SmMoves *m)
{
    uint32_t i;
    for (i = 0; i < m->n; i++) {
        const SmMove *x = &m->m[i];
        fprintf(f, "%u\t%s\t%s\t%u\t%d\t%d\t%d\n", x->season, sm_kind_names[x->kind], sm_reason_names[x->reason & 0x7F], x->pid,
                x->from, x->to, x->price);
    }
}

static uint32_t arena_cap;                    /* SM_RUN_ARENA=N: an arena of N bytes (the arena-exhaustion test) */

static void check(int e, const char *what)
{
    if (e == SM_E_NOMEM && arena_cap) {         /* the exe's path: the market off for the season, restarted after */
        fprintf(stderr, "sm_run: %s: SM_E_NOMEM, the arena (%u B) full: the market off\n", what, arena_cap);
        exit(3);
    }
    if (e) { fprintf(stderr, "sm_run: %s failed: %d\n", what, e); exit(1); }
}

/* SM_RUN_DUMP=S:DIR: the engine's state before season S's summer window (DIR/STATE.BIN: tests/market/dos reads it,
   little-endian i386 layouts) and what its summer window, winter window and season end must give (DIR/EXPECT.TXT:
   step, moves, the engine's own two hashes) */
static uint32_t dump_s;
static FILE *expect;

static void put(FILE *f, const void *p, size_t n)
{
    static const unsigned char z[4] = {0, 0, 0, 0};
    if (n && fwrite(p, 1, n, f) != n) die("dump");
    if (n % 4) fwrite(z, 1, 4 - n % 4, f);
}
static void put32(FILE *f, uint32_t x) { put(f, &x, 4); }

static void dump(const SmWorld *w, const char *dir, uint32_t s, const SmTable *t, uint32_t nt)
{
    char fn[1024];
    FILE *f;
    uint32_t i, r;
    snprintf(fn, sizeof fn, "%s/STATE.BIN", dir);
    if (!(f = fopen(fn, "wb"))) die(fn);
    put(f, "SMB3", 4);                     /* (SMB2: + ageing, 15/11; SMB3: ageing tri-state, ABI 7) */
    put32(f, sizeof(SmPlayer)); put32(f, sizeof(SmClub)); put32(f, sizeof(SmCountry)); put32(f, sizeof(SmLevel));
    put32(f, sizeof(SmDiv));
    put32(f, w->np); put32(f, w->nc); put32(f, w->nco); put32(f, w->nlv); put32(f, w->ndv); put32(f, w->nkeys);
    put32(f, w->start_year); put32(f, w->next_pid); put32(f, (uint32_t)w->seed); put32(f, (uint32_t)(w->seed >> 32));
    put32(f, w->season); put32(f, w->profile); put32(f, (uint32_t)w->q0); put32(f, (uint32_t)w->drift);
    put32(f, (uint32_t)w->base_min);
    for (r = 0; r < SM_ROLES; r++) put32(f, w->nl[r]);
    put32(f, w->lst_np); put32(f, s); put32(f, nt); put32(f, w->ageing);
    put(f, w->pl, w->np * sizeof *w->pl);
    put(f, w->cl, w->nc * sizeof *w->cl);
    put(f, w->co, w->nco * sizeof *w->co);
    put(f, w->lv, w->nlv * sizeof *w->lv);
    put(f, w->dv, w->ndv * sizeof *w->dv);
    put(f, w->level_base, w->nkeys * 4u);
    put(f, w->level_youth, w->nkeys * 4u);
    put(f, w->lst, w->lst_np == w->np && w->lst ? w->np * 4u : 0);
    for (i = 0; i < nt; i++) {
        uint16_t h[4];
        h[0] = t[i].country; h[1] = t[i].local; h[2] = t[i].n; h[3] = 0;
        put(f, h, 8);
        put(f, t[i].rows, 6u * t[i].n);
    }
    fclose(f);
    snprintf(fn, sizeof fn, "%s/EXPECT.TXT", dir);
    if (!(expect = fopen(fn, "w"))) die(fn);
}

/* one call; SM_RUN_FULLTEST=1: first the same call with one free record too few, which must return SM_E_FULL and
   leave the world (both hashes, np, season), the moves and the arena as they were */
static int full_test, plain;
static uint32_t nfull, npmax, dropped, roommax[2];
static double tmax[3];

/* every player in exactly one place: his club's list once (and no other), or a free agent / retired */
static void squads_check(const SmWorld *w, const char *what, uint32_t s)
{
    uint32_t i, j, inl = 0, out = 0, *seen = calloc(w->np ? w->np : 1, 4);
    if (!seen) die("memory");
    for (i = 0; i < w->nc; i++)
        for (j = 0; j < w->cl[i].n; j++) {
            uint32_t x = w->cl[i].players[j];
            if (x >= w->np || seen[x]++ || w->pl[x].club != (int16_t)i) {
                fprintf(stderr, "sm_run: %s, season %u: player %u in club %u's list twice or not his club\n", what, s, x, i);
                exit(1);
            }
            inl++;
        }
    for (i = 0; i < w->np; i++) if (w->pl[i].club < 0) out++;
    if (inl + out != w->np) { fprintf(stderr, "sm_run: %s, season %u: %u listed + %u out != %u\n", what, s, inl, out, w->np); exit(1); }
    free(seen);
}

/* SM_RUN_SMW_TEST=1: the SMW1 stream (sm_smw.c) fed in chunks of 1, 7, 8192 bytes and whole gives the same world
   (sm_init's hashes), and a bad stream is refused - a wrong tag / version, a bad role, bytes after the snapshot, a
   truncated one, np past cap, mem too small - with the error kept for every later call. */
static uint32_t smw_rng;                 /* (chunk 0: random chunk sizes from this LCG - the fuzz) */
static size_t smw_chunk(size_t chunk)
{
    if (chunk) return chunk;
    smw_rng = smw_rng * 1664525u + 1013904223u;
    switch (smw_rng >> 30) {                    /* (short chunks, record-sized ones, window-sized ones) */
    case 0:  return 1 + (smw_rng >> 8) % 8;
    case 1:  return 1 + (smw_rng >> 8) % 40;
    case 2:  return 1 + (smw_rng >> 8) % 4096;
    default: return 1 + (smw_rng >> 8) % 65536;
    }
}

static int smw_parse_s(SmWorld *w, const unsigned char *b, size_t n, size_t chunk, uint32_t cap, uint32_t msize,
                       unsigned char *mem, SmSmw *out, uint32_t *used)
{
    SmSmw sw;
    size_t at, c;
    int e;
    if ((e = sm_smw_begin(&sw, w, mem, msize, cap))) return e;
    for (at = 0; at < n; at += c) {
        c = smw_chunk(chunk);
        if ((e = sm_smw_feed(&sw, b + at, (uint32_t)(n - at < c ? n - at : c)))) {
            if (out) *out = sw;
            if (sm_smw_feed(&sw, b, 1) != e || sm_smw_end(&sw, 0) != e) die("smw test: the error not kept");
            return e;
        }
    }
    if (out) *out = sw;
    return sm_smw_end(&sw, used);
}

static int smw_parse(SmWorld *w, const unsigned char *b, size_t n, size_t chunk, uint32_t cap, uint32_t msize,
                     unsigned char *mem)
{
    return smw_parse_s(w, b, n, chunk, cap, msize, mem, 0, 0);
}

static int smw_ne(const SmSmw *a, const SmSmw *b)  /* (field by field: a struct copy need not keep the padding;
                                                       w: each parse's own SmWorld) */
{
    return a->mem != b->mem || a->size != b->size || a->at != b->at || a->cap != b->cap
        || a->np != b->np || a->nc != b->nc || a->nco != b->nco || a->ndv != b->ndv || a->i != b->i || a->j != b->j
        || a->acc != b->acc || a->ph != b->ph || a->f != b->f || a->k != b->k || a->err != b->err;
}

/* MC 14/11, the feed's fast path (whole player records / club list entries): >= 1000 random splits of the stream
   (seeded) give the byte path's world (chunks of 1: every field through put()) byte for byte - mem, SmWorld, the
   parse state - and a bad player role / club list entry at a random record the same error with the same state */
static void smw_fuzz(const unsigned char *b0, size_t n, uint32_t cap, uint32_t msize, unsigned char *al, unsigned char *b)
{
    unsigned char *ref = malloc(msize);
    SmWorld w, w1;
    SmSmw s0, s1;
    uint32_t k, used = 0, splits = 0, nbad[2] = { 0, 0 }, e0, e1, np, off, c, at;
    if (!ref) die("memory");
    if (smw_parse_s(&w1, b0, n, 1, cap, msize, al, &s1, &used)) die("smw fuzz: the byte path refused");
    memcpy(ref, al, used);
    for (k = 0, smw_rng = 0x5EED; k < 1000; k++) {
        memset(al, 0xA5, used);
        if (smw_parse_s(&w, b0, n, 0, cap, msize, al, &s0, 0)) die("smw fuzz: a good stream refused");
        if (memcmp(al, ref, used) || memcmp(&w, &w1, sizeof w) || smw_ne(&s0, &s1))
            die("smw fuzz: a split changed the world");
        splits++;
    }
    np = w1.np;
    for (k = 0; k < 200; k++) {               /* the error cases: a role (players) or a list entry (clubs) */
        memcpy(b, b0, n);
        smw_rng = smw_rng * 1664525u + 1013904223u;
        if (k & 1) {
            b[off = (uint32_t)n - 9u * (np - (smw_rng >> 8) % np)] = SM_ROLES;
        } else {                              /* (the clubs start after header, countries + levels, divisions) */
            for (at = 26u + 6u * w1.nco + 6u * w1.nlv + 8u * w1.ndv, c = 0, off = 0; c < w1.nc; c++) {
                at += 10u;
                if (w1.cl[c].n && (smw_rng >> 8) % 7 == c % 7 && !off) off = at + 4u * ((smw_rng >> 4) % w1.cl[c].n);
                at += 4u * w1.cl[c].n;
            }
            if (!off) continue;
            b[off] = 0xFF, b[off + 1] = 0xFF, b[off + 2] = 0xFF, b[off + 3] = 0x7F;
        }
        memset(al, 0xA5, used);
        e1 = (uint32_t)smw_parse_s(&w1, b, n, 1, cap, msize, al, &s1, 0);
        memcpy(ref, al, used);
        memset(al, 0xA5, used);
        e0 = (uint32_t)smw_parse_s(&w, b, n, 0, cap, msize, al, &s0, 0);
        if (e0 != e1 || !e0 || memcmp(al, ref, used) || memcmp(&w, &w1, sizeof w) || smw_ne(&s0, &s1))
            die("smw fuzz: an error differs from the byte path's");
        nbad[k & 1]++;
    }
    printf("market smw fast path: %u random splits = the byte path (mem %u B, world, state); %u bad roles + %u bad "
           "club list entries, random splits: the byte path's error and state\n", splits, used, nbad[1], nbad[0]);
    free(ref);
}

static void smw_test(const unsigned char *b0, size_t n, uint32_t cap, uint64_t seed, int profile)
{
    static const size_t chunks[4] = { 1, 7, 8192, 0 };
    uint32_t np = (uint32_t)(b0[8] | b0[9] << 8 | b0[10] << 16), nc = (uint32_t)(b0[12] | b0[13] << 8 | b0[14] << 16),
             nco = (uint32_t)(b0[16] | b0[17] << 8), ndv = (uint32_t)(b0[18] | b0[19] << 8), h[2], h0[2] = { 0, 0 }, k, bad = 0;
    /* the main run's formula on the cap (no fixed 64 MB: blobhost's bump heap gives 192 MB and never frees - the
       fuzz's reference copy took a second 64 MB, then sm_init's arena failed: "sm_run: memory" under the blob) */
    uint32_t msize = cap * (uint32_t)sizeof(SmPlayer) + nc * (uint32_t)sizeof(SmClub) + nco * (uint32_t)sizeof(SmCountry)
                   + ndv * (uint32_t)(sizeof(SmDiv) + sizeof(SmLevel)) + 5u * 16u;
    size_t nb = n + 4u + 2u * nc;                    /* (the snapshot + SMW1's optional BRD0 table) */
    unsigned char *mem, *al, *b = malloc(nb + 1);
    int16_t br0[2];
    SmWorld w;
    SwcArena a;
    if (cap < np || msize / sizeof(SmPlayer) < cap) die("smw test: the cap");   /* (no silent truncation) */
    mem = malloc(msize + 15u);
    if (!mem || !b || !(a.base = malloc(a.size = SM_ARENA_MAX))) die("memory");
    al = mem + ((16u - ((uintptr_t)mem & 15u)) & 15u);
    for (k = 0; k < 4; k++) {
        if (smw_parse(&w, b0, n, chunks[k] ? chunks[k] : n, cap, msize, al)) die("smw test: a good stream refused");
        w.next_pid = w.np;
        w.ageing = SM_AGEING_SI;
        if (swc_init(&a, a.base, a.size) || sm_init(&w, seed, (uint8_t)profile, 1, &a)) die("smw test: sm_init");
        sm_hash(&w, &h[0], &h[1]);
        if (!k) h0[0] = h[0], h0[1] = h[1];
        else if (h[0] != h0[0] || h[1] != h0[1]) die("smw test: a chunk size changed the world");
    }
    smw_fuzz(b0, n, cap, msize, al, b);
#define SMW_BAD(what, len, cp, ms, edit, want) do { memcpy(b, b0, n); edit; \
        if (smw_parse(&w, b, len, 7, cp, ms, al) != (want)) die("smw test: not refused: " what); bad++; } while (0)
    SMW_BAD("tag", n, cap, msize, b[0] ^= 1, SM_E_ARG);
    SMW_BAD("version", n, cap, msize, b[4] = 2, SM_E_ARG);
    SMW_BAD("role", n, cap, msize, b[n - 9] = SM_ROLES, SM_E_ARG);         /* (the last player's role) */
    SMW_BAD("a byte after", n + 1, cap, msize, b[n] = 0, SM_E_ARG);
    SMW_BAD("truncated", n - 1, cap, msize, (void)0, SM_E_ARG);
    SMW_BAD("header only", 20, cap, msize, (void)0, SM_E_ARG);
    SMW_BAD("np past cap", n, np - 1, msize, (void)0, SM_E_NOMEM);
    SMW_BAD("mem too small", n, cap, 16u * cap, (void)0, SM_E_NOMEM);
    /* BRD0 (option 2: brand0 from revenue): club 0 = 100, club 1 = -SM_BRAND_MAX, the rest none (-32768): after sm_init
       those two have their table brands, every other club the plain stream's (squad value); chunks of 1 and 7 */
#define BRD0(b) do { memcpy(b, b0, n); memcpy(b + n, "BRD0", 4); \
        for (k = 0; k < nc; k++) { int16_t v = k == 0 ? 100 : k == 1 ? -SM_BRAND_MAX : SM_BRAND_NONE; \
            b[n + 4 + 2 * k] = (unsigned char)((uint16_t)v & 0xFF); b[n + 5 + 2 * k] = (unsigned char)((uint16_t)v >> 8); } } while (0)
    if (nc < 2) die("smw test: BRD0 needs 2 clubs");
    if (smw_parse(&w, b0, n, n, cap, msize, al)) die("smw test: plain");
    w.next_pid = w.np, w.ageing = SM_AGEING_SI;
    if (swc_init(&a, a.base, a.size) || sm_init(&w, seed, (uint8_t)profile, 1, &a)) die("smw test: sm_init");
    br0[0] = w.cl[2].brand, br0[1] = w.cl[nc - 1].brand;
    for (k = 0; k < 2; k++) {
        uint32_t j;
        BRD0(b);
        if (smw_parse(&w, b, nb, k ? 7 : 1, cap, msize, al)) die("smw test: a good BRD0 stream refused");
        for (j = 0; j < nc; j++)
            if (w.cl[j].brand != (j == 0 ? 100 : j == 1 ? -SM_BRAND_MAX : SM_BRAND_NONE)) die("smw test: BRD0 not placed");
        w.next_pid = w.np, w.ageing = SM_AGEING_SI;
        if (swc_init(&a, a.base, a.size) || sm_init(&w, seed, (uint8_t)profile, 1, &a)) die("smw test: BRD0 sm_init");
        if (w.cl[0].brand != 100 || w.cl[1].brand != -SM_BRAND_MAX || w.cl[2].brand != br0[0] || w.cl[nc - 1].brand != br0[1])
            die("smw test: BRD0 brands after sm_init");
    }
#define SMW_BADB(what, len, edit) do { BRD0(b); edit; \
        if (smw_parse(&w, b, len, 7, cap, msize, al) != SM_E_ARG) die("smw test: not refused: BRD0 " what); bad++; } while (0)
    SMW_BADB("tag", nb, b[n + 3] = '1');
    SMW_BADB("brand past +max", nb, (b[n + 4] = (unsigned char)((SM_BRAND_MAX + 1) & 0xFF), b[n + 5] = (SM_BRAND_MAX + 1) >> 8));
    SMW_BADB("brand past -max", nb, (b[n + 4] = (unsigned char)((uint16_t)(-SM_BRAND_MAX - 1) & 0xFF),
                                     b[n + 5] = (unsigned char)((uint16_t)(-SM_BRAND_MAX - 1) >> 8)));
    SMW_BADB("tag cut", n + 2, (void)0);
    SMW_BADB("table cut", nb - 1, (void)0);
    SMW_BADB("a byte after", nb + 1, b[nb] = 0);
#undef SMW_BADB
#undef BRD0
#undef SMW_BAD
    printf("market smw stream: chunks of 1, 7, 8192 and whole: the same init hashes %08x %08x; BRD0 (brand0 from "
           "revenue) placed and kept by sm_init; %u bad streams refused\n",
           h0[0], h0[1], bad);
    free(mem), free(b), free(a.base);
    exit(0);
}

/* SM_RUN_UNDO_TEST=1: the undo of a purchase AND a later release of the same player (the sample never has one):
   world A: the human buys P from S directly; world B: P went S -> Y -> free agents in a block (made by notes, logged
   as the CPU's moves), then the human buys P with from_seen = S. Both hashes must agree, and B's block entries
   become void. */
static void undo_test(const SmWorld *w0, SwcArena *a)
{
    SmWorld A = *w0, B = *w0;
    SmMove m[2];
    SmMoves blk;
    uint32_t i, ha, hca, hb, hcb, x = 0;
    int16_t S = -1, Y = -1, H = -1;
    (void)a;
    A.pl = malloc(w0->cap * sizeof *w0->pl); B.pl = malloc(w0->cap * sizeof *w0->pl);
    A.cl = malloc(w0->nc * sizeof *w0->cl); B.cl = malloc(w0->nc * sizeof *w0->cl);
    if (!A.pl || !B.pl || !A.cl || !B.cl) die("memory");
    memcpy(A.pl, w0->pl, w0->np * sizeof *w0->pl); memcpy(B.pl, w0->pl, w0->np * sizeof *w0->pl);
    memcpy(A.cl, w0->cl, w0->nc * sizeof *w0->cl); memcpy(B.cl, w0->cl, w0->nc * sizeof *w0->cl);
    A.lst = B.lst = 0; A.lst_np = B.lst_np = 0;
    for (i = 0; i < w0->nc && (S < 0 || Y < 0 || H < 0); i++)       /* three clubs with room */
        if (w0->cl[i].n > 16 && w0->cl[i].n < 28) { if (S < 0) S = (int16_t)i; else if (Y < 0) Y = (int16_t)i; else H = (int16_t)i; }
    if (H < 0) die("undo test: no clubs");
    x = w0->cl[S].players[0];
    m[0].season = (uint16_t)w0->season; m[0].kind = SM_K_SUMMER; m[0].reason = SM_R_NEED; m[0].pid = w0->pl[x].pid;
    m[0].from = S; m[0].to = Y; m[0].price = 1000;
    m[1] = m[0]; m[1].kind = SM_K_RELEASE; m[1].reason = SM_R_SQUAD_MAX; m[1].from = Y; m[1].to = SM_FA; m[1].price = 0;
    blk.m = m; blk.n = 2; blk.max = 2;
    check(sm_note_move(&B, m[0].pid, Y, 1000, S, 0), "undo test S->Y");            /* (the "CPU's" two moves) */
    check(sm_note_move(&B, m[0].pid, SM_FA, 0, Y, 0), "undo test Y->FA");
    B.cl[Y].sold_starters = A.cl[Y].sold_starters;               /* (a CPU release does not count as a sale) */
    check(sm_note_move(&A, m[0].pid, H, 777, S, 0), "undo test A");
    check(sm_note_move(&B, m[0].pid, H, 777, S, &blk), "undo test B");
    sm_hash(&A, &ha, &hca); sm_hash(&B, &hb, &hcb);
    if (ha != hb || hca != hcb || m[0].kind != SM_K_VOID || m[1].kind != SM_K_VOID || B.cl[Y].arrivals != A.cl[Y].arrivals) {
        fprintf(stderr, "sm_run: undo test: %08x %08x vs %08x %08x, kinds %u %u\n", ha, hca, hb, hcb, m[0].kind, m[1].kind);
        exit(1);
    }
    free(A.pl); free(B.pl); free(A.cl); free(B.cl);
    fprintf(stderr, "sm_run: undo test (purchase + release of the same player, then the human's buy): ok\n");
}

/* SM_RUN_FAPICK_TEST=1 (MC 15/11, item 3a): the closing fills' free agent from the role lists is the whole scan's pick.
   A summer window on the world, all its buyers, then club X loses its goalkeepers (to the free agents) and the
   closing must fill them: case 0 two free goalkeepers tie on the best q (the lower index wins), case 1 the best is a
   SM_F_NEW one (the human's new record, released: not in the lists -> the scan); each with the kept lists and with
   the arena's. */
static void fapick_test(const SmWorld *w0, SwcArena *a)
{
    int cs, kept;
    for (cs = 0; cs < 2; cs++)
        for (kept = 0; kept < 2; kept++) {
            SmWorld A = *w0;
            SmWin wn;
            SmMoves mv;
            uint32_t i, k, want = 0xFFFFFFFFu, qmax = 0, x[2], nx = 0, got = 0xFFFFFFFFu;
            int32_t X = -1, Hc = -1;
            int e;
            memset(&wn, 0, sizeof wn);
            A.pl = malloc(w0->cap * sizeof *w0->pl); A.cl = malloc(w0->nc * sizeof *w0->cl);
            A.lst = kept ? malloc(w0->cap * 4u) : 0; A.lst_np = 0;
            wn.order = malloc(2u * w0->nc); wn.cap = malloc(4u * w0->nkeys); wn.need = malloc(4u * SM_NEED_MAX);
            mv.max = 1u << 16; mv.m = malloc(mv.max * sizeof *mv.m); mv.n = 0;
            if (!A.pl || !A.cl || (kept && !A.lst) || !wn.order || !wn.cap || !wn.need || !mv.m) die("memory");
            memcpy(A.pl, w0->pl, w0->np * sizeof *w0->pl); memcpy(A.cl, w0->cl, w0->nc * sizeof *w0->cl);
            A.human = A.human2 = 0;
            check(sm_window_begin(&A, &wn, 0, 2u * A.season, 0, 0, a), "fapick test: begin");
            while (wn.next < wn.nbuy) if (sm_window_step(&A, &wn, 1, &mv, a) != SM_MORE) die("fapick test: the buyers");
            for (i = 0; i < A.nc && (X < 0 || Hc < 0); i++) {
                if (A.cl[i].rc[SM_G] >= 1 && A.cl[i].n >= SM_SQUAD_MIN + 3 && X < 0) X = (int32_t)i;
                else if (A.cl[i].n < SM_SQUAD_CAP - 2 && Hc < 0) Hc = (int32_t)i;
            }
            if (X < 0 || Hc < 0) die("fapick test: no clubs");
            while (A.cl[X].rc[SM_G]) {           /* X's goalkeepers to the free agents */
                for (k = 0; A.pl[A.cl[X].players[k]].role != SM_G; k++) {}
                check(sm_note_move(&A, A.pl[A.cl[X].players[k]].pid, SM_FA, 0, X, 0), "fapick test: release");
            }
            for (i = 0; i < A.np; i++) if (A.pl[i].club == SM_FA && A.pl[i].role == SM_G && A.pl[i].q > qmax) qmax = A.pl[i].q;
            if (qmax + 2u > SM_Q_MAX16) qmax = SM_Q_MAX16 - 2u;
            if (cs == 0) {                       /* two free goalkeepers above every other, equal q */
                for (i = 0; i < A.np && nx < 2; i++) if (A.pl[i].club == SM_FA && A.pl[i].role == SM_G) x[nx++] = i;
                if (nx < 2) die("fapick test: two free goalkeepers");
                A.pl[x[0]].q = A.pl[x[1]].q = (uint16_t)(qmax + 1u);
                want = x[0];
            } else {                             /* the human's new goalkeeper, released: the best */
                uint32_t pid;
                A.human = (uint16_t)(Hc + 1);
                check(sm_note_new(&A, (uint32_t)Hc, 1, (uint16_t)(A.start_year + A.season - 25u), SM_G, (uint16_t)(qmax + 2u), &pid), "fapick test: new");
                check(sm_note_move(&A, pid, SM_FA, 0, Hc, 0), "fapick test: new -> FA");
                want = A.np - 1u;
                if (!(A.pl[want].flags & SM_F_NEW)) die("fapick test: SM_F_NEW not set");
            }
            A.lst_np = 0;                        /* (q changed: the lists again) */
            mv.n = 0;
            if ((e = sm_window_step(&A, &wn, 0, &mv, a))) { fprintf(stderr, "sm_run: fapick test: the closing: %d\n", e); exit(1); }
            for (i = 0; i < mv.n && got == 0xFFFFFFFFu; i++)
                if (mv.m[i].kind == SM_K_FREE && mv.m[i].to == X) got = mv.m[i].pid;
            if (got != A.pl[want].pid) {
                fprintf(stderr, "sm_run: fapick test case %d (%s lists): pid %u signed, %u wanted\n", cs, kept ? "kept" : "arena", got, A.pl[want].pid);
                exit(1);
            }
            free(A.pl); free(A.cl); free(A.lst); free(wn.order); free(wn.cap); free(wn.need); free(mv.m);
        }
    fprintf(stderr, "sm_run: fapick test (the closing's free agent: a tie on q -> the lower index; a SM_F_NEW best -> the scan; kept and arena lists): ok\n");
}

/* the season end being run (C6: an 'E' event of the SMT2 file): its countries (bits), career season, native flag */
static uint8_t e_cset[SM_MKT_NCO / 8];
static uint32_t e_cs;
static int e_native;
static uint8_t c6buf[SM_MKT_NCO];               /* SmWorld.c6 (the exe's: SmMktHost.c6_season) */
/* SM_RUN_DIVS=FILE (P1, ABI 13; the Mod's smw.py --divs): the host's divisions of each season end, one line an 'E'
   event in order - "E season nc" and nc divisions (-1: none) - given to sm_season_end(_begin) instead of the
   promotions (dp-: promote's own, logged by the plain run: the plain goldens; dv-: oracle_i.p1_swap's trades).
   SM_RUN_DIVS_RED=1 (red twin): read, then not given (NULL: the promotions). SM_RUN_DIVS_TEST=1: at the first season end, before the real begin, refused divisions (a division past the
   country's, a club with no league given one) - SM_E_DIVS and nothing changed. */
static FILE *divs_f;
static uint16_t *divs_buf;
static const uint16_t *e_divs;
static uint32_t divs_n, divs_moved, divs_tests;
static int divs_test;
static SmSeasonEnd se_t;                         /* (the refusals' begin: never opened) */

/* SM_RUN_DRAIN=1 (driver 5.0 S1, MC 27/11 -b 9 = Q3): the exe's drain. Every window / season-end / weeks step writes
   into a fresh out (n = 0; room: what the host log has left, or SM_RUN_DRAIN_MAX entries) and the host appends it to
   its log: the engine never sees an earlier slice's moves (sm_note_move's block stays the host's whole unpublished
   log). The peak per slice is reported for windows and season ends apart; SM_RUN_DRAIN_MAX=K: a slice past K entries
   ends the run (SM_E_MOVES), so a passing run proves K. SM_RUN_DRAIN_RED=1 (red twin): the first non-empty drain
   loses its last move - the goldens must differ. */
static int drain, drain_red, drain_lost;
static uint32_t drain_max, pk_win, pk_se, dr_slices, dr_empty;
static void drain_in(SmMoves *mv, SmMoves *sl)
{
    sl->m = mv->m + mv->n;
    sl->n = 0;
    sl->max = mv->max - mv->n;
    if (drain_max && drain_max < sl->max) sl->max = drain_max;
}
static int drain_out(SmMoves *mv, const SmMoves *sl, uint32_t *pk, int e)
{
    if (e == SM_E_MOVES) { fprintf(stderr, "sm_run: drain: a slice past %u moves (SM_E_MOVES)\n", sl->max); exit(1); }
    if (sl->n > *pk) *pk = sl->n;
    dr_slices++;
    dr_empty += !sl->n;
    mv->n += sl->n;
    if (drain_red && !drain_lost && sl->n) { mv->n--; drain_lost = 1; }
    return e;
}
static int win_step(SmWorld *w, SmWin *s, uint32_t b, SmMoves *mv, SwcArena *a)
{
    SmMoves sl;
    if (!drain) return sm_window_step(w, s, b, mv, a);
    drain_in(mv, &sl);
    return drain_out(mv, &sl, &pk_win, sm_window_step(w, s, b, &sl, a));
}
static int se_step(SmWorld *w, SmSeasonEnd *s, uint32_t b, SmMoves *mv, SwcArena *a)
{
    SmMoves sl;
    if (!drain) return sm_season_end_step(w, s, b, mv, a);
    drain_in(mv, &sl);
    return drain_out(mv, &sl, &pk_se, sm_season_end_step(w, s, b, &sl, a));
}

static int call(SmWorld *w, int what, uint32_t s, const SmTable *t, uint32_t nt, SmMoves *mv, SwcArena *a)
{
    SmMoves sl;
    mv->n = 0;
    if (!drain)
        return what == 2 ? sm_season_end(w, t, nt, e_cset, e_cs, e_native, e_divs, mv, a) : sm_window(w, what, 2 * s + (uint32_t)what, mv, a);
    drain_in(mv, &sl);                           /* (one call = one slice) */
    return drain_out(mv, &sl, what == 2 ? &pk_se : &pk_win, what == 2 ? sm_season_end(w, t, nt, e_cset, e_cs, e_native, e_divs, &sl, a)
                                                                    : sm_window(w, what, 2 * s + (uint32_t)what, &sl, a));
}

/* SM_RUN_PIDMAP=V1:V2 (before sm_init; tests/market/sample/PIDMAP.W5 and PIDMAP-v2.W5, pidmap.py on the sample world):
   v1: every club's players (arrival order = players.csv order) have loc slot j at their place j, one (file, ordinal) a
   club, ascending over the clubs; npid = np. A flipped body byte, a short buffer and a bad tag: SM_E_ARG. v2: pids 5,
   100, 1000 retired (loc SM_PID_NONE, their records: pid lo, pid hi, 7, then 0..34), every other loc as v1. */
static void pidmap_test(const SmWorld *w, const char *spec)
{
    char p1[512], *p2;
    size_t n1, n2;
    unsigned char *b1, *b2;
    SmPidMap m, m2;
    uint32_t c, j, prev = 0, nchk = 0;
    if (strlen(spec) >= sizeof p1 || !(p2 = strchr(strcpy(p1, spec), ':'))) die("SM_RUN_PIDMAP=V1:V2");
    *p2++ = 0;
    b1 = slurp(p1, &n1);
    b2 = slurp(p2, &n2);
    if (sm_pidmap_open(&m, b1, (uint32_t)n1) || m.npid != w->np || m.nret || m.ver != 1 || m.world != 5)
        die("pidmap v1: open / header");
    for (c = 0; c < w->nc; c++) {
        uint32_t fo = 0;
        for (j = 0; j < w->cl[c].n; j++) {
            uint32_t loc = sm_pidmap_loc(&m, w->pl[w->cl[c].players[j]].pid);
            if (loc == SM_PID_NONE || (loc & 31u) != j) die("pidmap v1: slot");
            if (!j) { fo = loc >> 5; if (c && fo <= prev) die("pidmap v1: club order"); prev = fo; }
            else if (loc >> 5 != fo) die("pidmap v1: one club, one (file, ordinal)");
            nchk++;
        }
    }
    if (sm_pidmap_loc(&m, m.npid) != SM_PID_NONE || sm_pidmap_retired(&m, 5)) die("pidmap v1: past npid / retired");
    b1[SM_PIDMAP_HEADER + 7] ^= 1;
    if (sm_pidmap_open(&m2, b1, (uint32_t)n1) != SM_E_ARG) die("pidmap: a flipped byte accepted");
    b1[SM_PIDMAP_HEADER + 7] ^= 1;
    if (sm_pidmap_open(&m2, b1, (uint32_t)n1 - 1) != SM_E_ARG || sm_pidmap_open(&m2, b1, 31) != SM_E_ARG) die("pidmap: short");
    b1[0] = 'X';
    if (sm_pidmap_open(&m2, b1, (uint32_t)n1) != SM_E_ARG) die("pidmap: bad tag accepted");
    b1[0] = 'P';
    if (sm_pidmap_open(&m2, b2, (uint32_t)n2) || m2.nret != 3 || m2.ver != 2 || m2.lineage != m.lineage) die("pidmap v2: header");
    for (j = 0; j < m.npid; j++) {
        const uint8_t *r = sm_pidmap_retired(&m2, j);
        int ret = j == 5 || j == 100 || j == 1000;
        if (ret != (sm_pidmap_loc(&m2, j) == SM_PID_NONE) || ret != (r != 0)) die("pidmap v2: retired");
        if (!ret && sm_pidmap_loc(&m2, j) != sm_pidmap_loc(&m, j)) die("pidmap v2: loc");
        if (ret && (r[0] != (j & 255u) || r[1] != (j >> 8) || r[2] != 7 || r[3] != 0 || r[37] != 34)) die("pidmap v2: record");
    }
    fprintf(stderr, "sm_run: pidmap: %u players at their slots in %u clubs, 3 corrupt copies refused, 3 retired records\n",
            nchk, w->nc);
    free(b1);
    free(b2);
}

/* SM_RUN_BUDGET=N: every window in slices of N units (sm_window_begin / sm_window_step), not one call.
   SM_RUN_HUMAN=FILE: the host's own moves (oracle_i's test humans, smw.py --human / --human2): a first line "human C"
   (the human's club, SmWorld.human = C + 1: SM_CF_HUMAN), optionally "human2 B" (its B team, smw.py --humanb), then
   "new wno at club nat born role q pid" lines (sm_note_new; pid = the id the oracle gave) among lines "wno at pid to price [from_seen]" (from_seen: the club the human saw him at; the CPU moves of the window so far are the block),
   sm_note_move'd when the window's next buyer is `at` (at = nbuy: after the last buyer, before the fills); the
   slices stop there whatever N is. */
typedef struct { uint32_t wno, at, pid; int32_t to, price, from_seen; int has_from;
                 uint32_t isnew, club, nat, born, role, q; } Human;   /* isnew: a "new" line (sm_note_new, pid = the id
                                                                         it must return) */
static Human *hum;

/* SM_CHECKS (host builds, market.mk): the engine's own consistency checks report here (MC 15/11: nnew) */
static int check_expect;                         /* SM_RUN_NNEW_TEST: the corrupt-nnew case expects the report */
void sm_check_failed(const char *what, uint32_t got, uint32_t want)
{
    if (check_expect) {
        fprintf(stderr, "sm_run: nnew test (SmWorld.nnew: 2 kept through NAME.MKT save / load, the closing clean; a "
                "corrupt header nnew 0 caught by SM_CHECKS: %u SM_F_NEW, nnew %u): ok\n", got, want);
        exit(0);
    }
    fprintf(stderr, "sm_run: SM_CHECKS %s: %u, wanted %u\n", what, got, want);
    exit(4);
}
static uint32_t nhum, ihum, budget, nslices, nhuman, nnew, nfullnew;
static uint32_t job_s, job_c;                  /* "job S C": the human takes club C at season S's start (B team none) */   /* nnew: sm_note_new's records (not in sm_room) */
static SmWin win;
static uint32_t win_room;

/* row 13 (--weeks files): the open instances, a host table in begin order as the exe's - their buyer orders packed in
   one nc array (a close shifts the later runs down), one cap and one need array shared (win's) */
static SmWin wt[SM_WIN_OPEN_MAX];
static uint32_t wt_n, wt_mv0[SM_WIN_OPEN_MAX], wk_tot, wk_steps;
static uint16_t *wk_order;
static uint32_t *wk_key;                         /* (P1, item 68: the buyers' keys, packed as wk_order) */

static uint32_t wk_find(uint32_t g)
{
    uint32_t k;
    for (k = 0; k < wt_n; k++) if (wt[k].g == g) return k;
    die("SMT2: a step / close of a group not open");
    return 0;
}

static void wk_event(SmWorld *w, const Ev *e, SmMoves *mv, SwcArena *a, FILE *fm, FILE *ft)
{   /* oracle_i.run_weeks's events: begin (G), step to a buyer boundary (S: units of one, never past it), close (X) */
    uint32_t k, off = 0, n;
    int r;
    mv->n = 0;
    if (e->type == 'G') {
        if (wt_n >= SM_WIN_OPEN_MAX) die("weeks: SM_WIN_OPEN_MAX");
        for (k = 0; k < wt_n; k++) off += wt[k].nbuy;
        k = wt_n;
        memset(&wt[k], 0, sizeof wt[k]);
        wt[k].order = wk_order + off, wt[k].key = wk_key + off, wt[k].cap = win.cap, wt[k].need = win.need;
        if (e->wno != 2u * e->season + e->kind) die("SMT2: a window number");
        check(sm_window_begin(w, &wt[k], e->kind, e->wno, e->cset, e->g, a), "weeks: sm_window_begin");
        if (off + wt[k].nbuy > w->nc) die("weeks: the packed orders past nc (groups not disjoint?)");
        wt_mv0[k] = wk_tot;
        if (w->nwin != ++wt_n) die("weeks: nwin");
        return;
    }
    k = wk_find(e->g);
    if (e->type == 'S') {
        if (e->upto > wt[k].nbuy) die("SMT2: a step past the buyers");
        while (wt[k].next < e->upto || w->open == 3) {
            if ((r = win_step(w, &wt[k], 1, mv, a)) != SM_MORE) { fprintf(stderr, "sm_run: weeks: a step: %d\n", r); exit(1); }
            wk_steps++;
        }
        moves(fm, mv); wk_tot += mv->n;
        return;
    }
    check(win_step(w, &wt[k], 0, mv, a), "weeks: the close");
    moves(fm, mv); wk_tot += mv->n;
    trace(ft, wt[k].kind ? "winter" : "summer", e->season, wk_tot - wt_mv0[k], w);
    off = (uint32_t)(wt[k].order - wk_order), n = wt[k].nbuy;   /* (the packed orders: the later runs shift down) */
    for (r = (int)(k + 1); r < (int)wt_n; r++) wt[r].order -= n, wt[r].key -= n;
    {
        uint32_t end = 0, j;
        for (j = 0; j < wt_n; j++) end += wt[j].nbuy;
        memmove(wk_order + off, wk_order + off + n, 2u * (end - off - n));
        memmove(wk_key + off, wk_key + off + n, 4u * (end - off - n));
    }
    memmove(&wt[k], &wt[k + 1], (wt_n - k - 1) * sizeof wt[0]);
    memmove(&wt_mv0[k], &wt_mv0[k + 1], (wt_n - k - 1) * sizeof wt_mv0[0]);
    wt_n--;
    if (w->nwin != wt_n) die("weeks: nwin after a close");
}

static void full_window(SmWorld *w, SmMoves *mv, SwcArena *a, int begin, int what, uint32_t wno, uint32_t b)
{   /* SM_RUN_FULLTEST for a slice that needs room: one record short -> SM_E_FULL and nothing changed */
    uint32_t cap = w->cap, hp, hc, hp2, hc2, np = w->np, used = a->used, nx = w->next_pid, lnp = w->lst_np;
    uint32_t room = sm_room(w, what), nmv = mv->n;
    SmWin keep_ = win;
    int e;
    if (!room) return;
    sm_hash(w, &hp, &hc);
    w->cap = w->np + room - 1;
    e = begin ? sm_window_begin(w, &win, what, wno, 0, 0, a) : sm_window_step(w, &win, b, mv, a);
    sm_hash(w, &hp2, &hc2);
    if (e != SM_E_FULL || hp2 != hp || hc2 != hc || w->np != np || mv->n != nmv || a->used != used || w->next_pid != nx ||
        w->lst_np != lnp || memcmp(&keep_, &win, sizeof win)) {
        fprintf(stderr, "sm_run: window %u, %s, cap one short: %d (SM_E_FULL wanted), or the state changed\n", wno,
                begin ? "begin" : "last slice", e);
        exit(1);
    }
    w->cap = cap;
}

/* while a window or a season end is open: sm_compact, both begins and sm_note_move (in a season end) must say
   SM_E_OPEN and change nothing */
static uint32_t nopen;
static SmSeasonEnd se;
static SmLeague lg;
static int league;
static void open_test(SmWorld *w, SwcArena *a)
{
    uint32_t hp, hc, hp2, hc2, np = w->np, d = 12345;
    SmWin w2 = win;
    int e1, e2, e3, e4 = SM_E_OPEN;
    sm_hash(w, &hp, &hc);
    if (w->open == 1) {                          /* (row 13, MC 22/11 Q2: instances between two buyers - compact,
                                                    season ends, legs and other begins are allowed; past
                                                    SM_WIN_OPEN_MAX open a begin is refused, nothing changed) */
        uint8_t nw = w->nwin;
        w->nwin = SM_WIN_OPEN_MAX;
        e2 = sm_window_begin(w, &w2, 0, 1, 0, 0, a);
        w->nwin = nw;
        sm_hash(w, &hp2, &hc2);
        if (e2 != SM_E_STATE || hp != hp2 || hc != hc2 || w->np != np) {
            fprintf(stderr, "sm_run: open 1: a begin past SM_WIN_OPEN_MAX: %d (SM_E_STATE wanted), or the state changed\n", e2);
            exit(1);
        }
        nopen++;
        return;
    }
    e1 = sm_compact(w, &d);
    e2 = sm_window_begin(w, &w2, 0, 1, 0, 0, a);
    e3 = sm_season_end_begin(w, &se, 0, 0, 0, w->season, 1, 0, a);
    if ((w->open == 2 || w->open == 3) && w->np) e4 = sm_note_move(w, w->pl[0].pid, SM_FA, 0, w->pl[0].club, 0);
    if (w->open == 3 && w->human && sm_note_new(w, w->human - 1u, 1, 1970, 0, 100, 0) != SM_E_OPEN) e4 = -101;
    if (league) { SmLeague l2 = lg; l2.phase = 0; if (sm_league_begin(w, &l2, 0, 0) != SM_E_OPEN) e4 = -100; }
    sm_hash(w, &hp2, &hc2);
    if (e1 != SM_E_OPEN || e2 != SM_E_OPEN || e3 != SM_E_OPEN || e4 != SM_E_OPEN || d != 12345 || hp != hp2 ||
        hc != hc2 || w->np != np) {
        fprintf(stderr, "sm_run: open %u: %d %d %d %d (SM_E_OPEN wanted), or the state changed\n", w->open, e1, e2, e3, e4);
        exit(1);
    }
    nopen++;
}

/* SM_RUN_MKT_TEST=1: NAME.MKT (sm_mkt.c) at every slice boundary (each window / season-end / league-leg step that
   returns SM_MORE) and between the steps: the world + the open state + the moves so far (as the block log) saved,
   read back into a FRESH world (the snapshot streamed again, a new arena, new host arrays; in chunks of 1, 7, 4096
   bytes or whole, in turn; SM_RUN_MKT_EVERY=N: one slice boundary in N, every step boundary), the run continued on the loaded world - so the moves / traces must stay the goldens - and
   the loaded world saved again = the same bytes. Once: the refusals (sm_mkt_refusals). */
static int mkt_test;
static const unsigned char *smw_buf;
static size_t smw_len, smw_msize;
static uint32_t smw_cap, mkt_n, mkt_chunk1, mkt_bad;
static size_t mkt_max;
static double mkt_tsave, mkt_tload;              /* (the slowest save / load, ms of CPU: loans 2b, MC 24/11 (b)) */
static uint32_t mkt_nln;                          /* (the loan records in the largest file) */
typedef struct { unsigned char *b; size_t n, max; long fail_at; } MBuf;

static int mput(void *ctx, const void *p, uint32_t n)
{
    MBuf *m = ctx;
    if (m->fail_at >= 0 && m->n + n > (size_t)m->fail_at) return -77;   /* (an injected write error) */
    if (m->n + n > m->max) {
        m->max = 2 * (m->n + n);
        if (!(m->b = realloc(m->b, m->max))) die("memory");
    }
    memcpy(m->b + m->n, p, n);
    m->n += n;
    return (int)n;
}

typedef struct { SmWorld w; SwcArena a; SmWin win[SM_WIN_OPEN_MAX]; SmSeasonEnd se; SmLeague lg; SmMoves mv; SmMktHost h;
                 unsigned char *mem; } MWorld;

static void mw_free(MWorld *x)
{
    free(x->mem); free(x->a.base); free(x->w.game); free(x->w.ln); free(x->win[0].order); free(x->win[0].key); free(x->win[0].cap); free(x->win[0].need); free(x->se.smed); free(x->lg.row);
    free(x->lg.str); free(x->mv.m);
    memset(x, 0, sizeof *x);
}

static int mkt_read(MWorld *x, const unsigned char *b, size_t n, size_t chunk, uint32_t arena, uint32_t mvmax)
{   /* the exe's load: the shipped snapshot, then the .MKT over it */
    SmSmw sw;
    SmMkt mk;
    size_t at;
    unsigned char *al;
    int e;
    memset(x, 0, sizeof *x);
    if (!(x->mem = malloc(smw_msize + 15)) || !(x->a.base = malloc(arena))) die("memory");
    al = x->mem + ((16u - ((uintptr_t)x->mem & 15u)) & 15u);
    if (sm_smw_begin(&sw, &x->w, al, (uint32_t)smw_msize, smw_cap) || sm_smw_feed(&sw, smw_buf, (uint32_t)smw_len)
        || sm_smw_end(&sw, 0)) die("mkt test: the snapshot");
    x->w.game_cap = (uint16_t)SM_GAME_MAX;       /* (ABI 8: the host's game-origin store, as the exe's) */
    if (!(x->w.game = malloc(SM_GAME_REC * SM_GAME_MAX))) die("memory");
    x->w.ln_cap = SM_LOAN_MAX;                   /* (4.3: the host's loans table, as the exe's) */
    if (!(x->w.ln = malloc(sizeof(SmLoan) * SM_LOAN_MAX))) die("memory");
    if (swc_init(&x->a, x->a.base, arena)) die("arena");
    x->win[0].order = malloc(2u * x->w.nc + 2); x->win[0].key = malloc(4u * x->w.nc + 4);
    x->win[0].cap = malloc(4u * x->w.nkeys + 4);
    x->win[0].need = malloc(4u * SM_NEED_MAX); x->se.smed = malloc(4u * x->w.nkeys + 4);
    x->lg.row = malloc(8u * x->w.nc + 2); x->lg.str = malloc(2u * x->w.nc + 2);
    x->mv.max = mvmax; x->mv.m = malloc((size_t)mvmax * sizeof(SmMove) + 1);
    if (!x->win[0].order || !x->win[0].key || !x->win[0].cap || !x->win[0].need || !x->se.smed || !x->lg.row || !x->lg.str || !x->mv.m) die("memory");
    if (!b) return SM_OK;                        /* (b NULL: the fresh world from the snapshot only) */
    if ((e = sm_mkt_begin(&mk, &x->w, x->win, &x->se, &x->lg, &x->mv, &x->h, &x->a))) return e;
    for (at = 0; at < n; at += chunk)
        if ((e = sm_mkt_feed(&mk, b + at, (uint32_t)(n - at < chunk ? n - at : chunk)))) {
            if (sm_mkt_feed(&mk, b, 1) != e || sm_mkt_end(&mk) != e) die("mkt test: the error not kept");
            return e;
        }
    return sm_mkt_end(&mk);
}

static void mkt_host(SmMktHost *h, uint32_t k)
{
    uint32_t i;
    memset(h, 0, sizeof *h);
    h->car_fnv = 0x9E3779B9u * (k + 1), h->played_fnv = k ^ 0x5A5A5A5Au, h->world = 5, h->mk = (uint8_t)(k & 1);
    for (i = 0; i < SM_MKT_HPID; i++) h->hpid[i] = i < 16 ? k * 31u + i : SM_PID_NONE;
    for (i = 0; i < SM_MKT_NCO; i++) h->c6_season[i] = (uint8_t)(i * k), h->c6_year[i] = (uint16_t)(i + k);
    if (k % 3) {                                 /* (ABI 12: a host tail in 2 saves of 3 - tag 1 the Mod's xlist shape,
                                                    u16 n + 32 words; k % 3 == 2 also tag 2 empty and tag 9 unknown) */
        uint8_t *t = h->htail;
        uint32_t n = 0;
        t[n++] = 1, t[n++] = 66, t[n++] = 0;
        for (i = 0; i < 66; i++) t[n++] = (uint8_t)(i * 7 + k);
        if (k % 3 == 2) {
            t[n++] = 2, t[n++] = 0, t[n++] = 0;
            t[n++] = 9, t[n++] = 3, t[n++] = 0, t[n++] = 0xAA, t[n++] = 0xBB, t[n++] = (uint8_t)k;
        }
        h->htail_len = (uint16_t)n;
    }
}

static void mkt_refusals(const SmWorld *w, const SmMoves *mv, const MBuf *m, uint32_t arena, uint32_t mvmax);
static uint32_t mkt_fa_ref;
static void mkt_fix_fnv(unsigned char *b, size_t n);

static uint32_t rd32(const unsigned char *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static void wr32(unsigned char *p, uint32_t v) { p[0] = (uint8_t)v, p[1] = (uint8_t)(v >> 8), p[2] = (uint8_t)(v >> 16), p[3] = (uint8_t)(v >> 24); }

static int mkt_to3(const MBuf *m, MBuf *o)
{   /* ABI 8's NAME.MKT (format 3) of a format-4 file with at most one open record, the every-club one (grp 0): the
       old-save twin (MC 22/11 Q7). The record's head cut to 32 B, its order padded to nc; no record = a closed
       window's zero head. 0 = no such file (an instance of a group open, or two). */
    uint32_t nc = m->b[28] | m->b[29] << 8, nk = m->b[26] | m->b[27] << 8, nwin = m->b[118], ws = 128, i, nb = 0;
    uint32_t z5 = rd32(m->b + 96), z3 = 32u + 2u * nc + 4u * nk + 4u * SM_NEED_MAX, at, tail;
    if (nwin > 1 || m->b[124] || rd32(m->b + 120) || m->b[126] || m->b[127]) return 0;   /* (4.3: loans - format 5
                                                                                       only; ABI 12: a tail - 6 only) */
    for (i = 0; i < 5; i++) ws += rd32(m->b + 76 + 4 * i);
    if (nwin && m->b[ws + 34]) return 0;
    if (nwin) nb = m->b[ws + 2] | m->b[ws + 3] << 8;
    o->n = m->n - z5 + z3;
    if (!(o->b = calloc(o->n, 1))) die("memory");
    memcpy(o->b, m->b, ws);
    o->b[4] = 3, o->b[118] = 0;
    wr32(o->b + 8, rd32(m->b + 8) - z5 + z3);
    wr32(o->b + 96, z3);
    at = ws;
    if (nwin) memcpy(o->b + at, m->b + ws, 32), memcpy(o->b + at + 32, m->b + ws + SM_WIN_HEAD4, 2u * nb);
    at += 32u + 2u * nc;
    tail = ws + z5 - 4u * nk - 4u * SM_NEED_MAX;           /* (cap, need and every section after: as they are) */
    memcpy(o->b + at, m->b + tail, m->n - tail);
    mkt_fix_fnv(o->b, o->n);
    return 1;
}

static void mkt_strip7(const MBuf *m, MBuf *o)
{   /* 5.0 item 68: format 6 of a format-7 file - each open record's keys cut (+119 0): the old-format twins' base, and
       what their loaded worlds' saves (keys made from the order) are compared by */
    uint32_t nwin = m->b[118], ws = 128, i, at, cut = 0, from;
    for (i = 0; i < 5; i++) ws += rd32(m->b + 76 + 4 * i);
    o->n = m->n;
    if (!(o->b = malloc(m->n))) die("memory");
    at = from = ws;
    if (m->b[119])
        for (i = 0; i < nwin; i++) {             /* (head 72, order 2 x nbuy, keys 4 x nbuy) */
            uint32_t nb = m->b[from + 2] | m->b[from + 3] << 8, r = SM_WIN_HEAD4 + 2u * nb;
            memcpy(o->b + at, m->b + from, r);
            at += r, from += r + 4u * nb, cut += 4u * nb;
        }
    memcpy(o->b, m->b, ws);
    memcpy(o->b + at, m->b + from, m->n - from);
    o->n = m->n - cut;
    o->b[4] = 6, o->b[119] = 0;
    wr32(o->b + 96, rd32(m->b + 96) - cut);
    wr32(o->b + 8, rd32(m->b + 8) - cut);
    mkt_fix_fnv(o->b, o->n);
}

static int mkt_same7(const MBuf *a, const MBuf *b6)
{   /* a's format-6 cut equal to b6 */
    MBuf c = { 0, 0, 0, -1 };
    int r;
    mkt_strip7(a, &c);
    r = c.n == b6->n && !memcmp(c.b, b6->b, c.n);
    free(c.b);
    return r;
}

static uint32_t mkt_every = 1, mkt_calls, mkt_f3, mkt_f4, mkt_t5, mkt_tbad;
static void mkt_tail_twins(const MBuf *m1, const SmMktHost *h, const SmWorld *w, const SwcArena *a, const SmMoves *mv, size_t chunk);

static void mkt_rt(SmWorld *w, SwcArena *a, SmMoves *mv, int force)
{
    static MWorld cur;                          /* (the last loaded world: freed when the next one replaces it) */
    static const size_t chunks[4] = { 4096, 7, 0, 1 };
    MWorld x;
    MBuf m1 = { 0, 0, 0, -1 }, m2 = { 0, 0, 0, -1 }, m6 = { 0, 0, 0, -1 };
    SmMktHost h;
    uint32_t hp, hc, hp2, hc2, k = mkt_n++;
    size_t chunk;
    int e;
    if (!force && mkt_calls++ % mkt_every) { mkt_n--; return; }
    chunk = chunks[k % 4];
    mkt_host(&h, k);
    if (w->c6) memcpy(h.c6_season, w->c6, w->nco);   /* (C6: the exe's c6 is this block's) */
    {
        clock_t t0 = clock();
        double ms;
        check(sm_mkt_save(w, wt_n ? wt : &win, &se, &lg, mv, &h, mput, &m1), "sm_mkt_save");
        ms = (double)(clock() - t0) * 1000.0 / CLOCKS_PER_SEC;
        if (ms > mkt_tsave) mkt_tsave = ms;
    }
    if (m1.n > mkt_max) mkt_max = m1.n, mkt_nln = w->nln;
    if (chunk == 1 && (mkt_chunk1++ % 16)) chunk = 0;          /* (1-byte chunks: one boundary in 16 of theirs) */
    if (!mkt_bad || (mkt_bad == 1 && w->nln)) { mkt_bad += w->nln ? 2 : 1; mkt_refusals(w, mv, &m1, a->size, mv->max); }
    else if (!mkt_fa_ref) {                      /* (again at the first save with a free agent: deviation 1's checks) */
        uint32_t i;
        for (i = 0; i < w->np && w->pl[i].club != SM_FA; i++) {}
        if (i < w->np) mkt_refusals(w, mv, &m1, a->size, mv->max);
    }
                                                 /* (again at the first save with loans: their checks, 4.3) */
    {
        clock_t t0 = clock();
        double ms;
        if ((e = mkt_read(&x, m1.b, m1.n, chunk ? chunk : m1.n, a->size, mv->max))) {
            fprintf(stderr, "sm_run: mkt test %u: the save refused (%d)\n", k, e);
            exit(1);
        }
        ms = (double)(clock() - t0) * 1000.0 / CLOCKS_PER_SEC;   /* (the exe's load: the snapshot + the .MKT) */
        if (chunk != 1 && ms > mkt_tload) mkt_tload = ms;        /* (1-byte chunks: not the exe's reads) */
    }
    sm_hash(w, &hp, &hc); sm_hash(&x.w, &hp2, &hc2);
    if (hp != hp2 || hc != hc2 || memcmp(&x.h, &h, sizeof h) || x.mv.n != mv->n
        || memcmp(x.mv.m, mv->m, (size_t)mv->n * sizeof(SmMove)))
        die("mkt test: the loaded world differs");
    x.lg.played = lg.played;
    check(sm_mkt_save(&x.w, x.win, &x.se, &x.lg, &x.mv, &x.h, mput, &m2), "sm_mkt_save (loaded)");
    if (m2.n != m1.n || memcmp(m1.b, m2.b, m1.n)) die("mkt test: the loaded world saves other bytes");
    mkt_strip7(&m1, &m6);                        /* (item 68: the old formats' twins from the file with no keys) */
    {   /* the format-3 twin: the same world read from ABI 8's file saves the same format-4 bytes */
        MBuf m3 = { 0, 0, 0, -1 }, m4 = { 0, 0, 0, -1 };
        MWorld y;
        if (mkt_to3(&m6, &m3)) {
            if ((e = mkt_read(&y, m3.b, m3.n, chunk ? chunk : m3.n, a->size, mv->max))) {
                fprintf(stderr, "sm_run: mkt test %u: the format-3 twin refused (%d)\n", k, e);
                exit(1);
            }
            y.lg.played = lg.played;
            check(sm_mkt_save(&y.w, y.win, &y.se, &y.lg, &y.mv, &y.h, mput, &m4), "sm_mkt_save (format 3 loaded)");
            if (!mkt_same7(&m4, &m6)) die("mkt test: the format-3 twin saves other bytes");
            mkt_f3++;
            mw_free(&y); free(m3.b); free(m4.b);
        }
    }
    mkt_tail_twins(&m6, &h, w, a, mv, chunk);
    if (!w->nln && !h.htail_len) {   /* loans 2b, MC 24/11 deviation 4: the same file as format 4 (ABI 9 / 10, the loans' bytes +120 / +124
                        0 and no section) loads with zero loans and the switch off; the loans-off world saves the same
                        format-5 bytes again */
        MBuf m4 = { 0, 0, 0, -1 }, m5 = { 0, 0, 0, -1 };
        MWorld y;
        if (!(m4.b = malloc(m6.n))) die("memory");
        memcpy(m4.b, m6.b, m6.n), m4.n = m6.n;
        m4.b[4] = 4, m4.b[124] = 0;
        mkt_fix_fnv(m4.b, m4.n);
        if ((e = mkt_read(&y, m4.b, m4.n, chunk ? chunk : m4.n, a->size, mv->max)) || y.w.nln || y.w.loans) {
            fprintf(stderr, "sm_run: mkt test %u: the format-4 twin: %d, nln %u, loans %u\n", k, e, y.w.nln, y.w.loans);
            exit(1);
        }
        if (!m6.b[124]) {
            y.lg.played = lg.played;
            check(sm_mkt_save(&y.w, y.win, &y.se, &y.lg, &y.mv, &y.h, mput, &m5), "sm_mkt_save (format 4 loaded)");
            if (!mkt_same7(&m5, &m6)) die("mkt test: the format-4 twin saves other bytes");
            free(m5.b);
        }
        mkt_f4++;
        mw_free(&y); free(m4.b);
    }
    x.w.lst = w->lst;                            /* (host-owned kept lists: lst_np = 0, the next step rebuilds them) */
    if (w->c6) { memcpy(c6buf, x.h.c6_season, x.w.nco); x.w.c6 = c6buf; }
    *w = x.w, *a = x.a, win = x.win[0], se = x.se, lg = x.lg;
    if (wk_order) {                              /* (row 13: the loaded instances - their orders packed in x's array) */
        uint32_t j;
        if (x.w.nwin != wt_n) die("mkt test: the loaded world's nwin");
        wk_order = x.win[0].order, wk_key = x.win[0].key;
        for (j = 0; j < wt_n; j++) wt[j] = x.win[j];
    }
    free(mv->m); *mv = x.mv;                     /* (the moves so far: the block log, read back) */
    x.mv.m = 0;
    if (k) { cur.mv.m = 0; mw_free(&cur); }      /* (the first time: main's own arrays - left) */
    cur = x;
    free(m1.b); free(m2.b); free(m6.b);
}

static void mkt_tail_twins(const MBuf *m1, const SmMktHost *h, const SmWorld *w, const SwcArena *a, const SmMoves *mv, size_t chunk)
{   /* ABI 12 (MC 28/11), the host tail HOSTX (the file's last section before the FNV): (1) format 5 = the same file with no
       tail (+4 5, +126 0, the section cut): read with htail_len 0, htail_bad 0, the world the same (the host seeds its
       list from the .CAR); (2) a truncated chain (a record's len + 1, sizes kept): read, the tail ignored (htail_len 0,
       htail_bad 1), the world the same - never refused; (3) a tail longer than SM_MKT_HTAIL (600 B, the sizes fixed):
       read, skipped (htail_len 0, htail_bad 1), the world the same */
    uint32_t hl = h->htail_len, hp, hc, hp2, hc2, n0 = (uint32_t)m1->n - 4u - hl;
    unsigned char *b;
    MWorld y;
    int e, v;
    sm_hash(w, &hp, &hc);
    for (v = hl ? 0 : 2; v < 3; v++) {
        uint32_t n = v == 2 ? n0 + 600u + 4u : v == 1 ? (uint32_t)m1->n : n0 + 4u;
        if (!(b = calloc(n, 1))) die("memory");
        memcpy(b, m1->b, n0);
        if (v == 0) b[4] = 5, b[126] = b[127] = 0;
        if (v == 1) memcpy(b + n0, m1->b + n0, hl), b[n0 + 1]++;   /* (the first record's len + 1: past the end) */
        if (v == 2) b[126] = (uint8_t)600u, b[127] = (uint8_t)(600u >> 8), memset(b + n0, 0x5C, 600);
        wr32(b + 8, n);
        mkt_fix_fnv(b, n);
        if ((e = mkt_read(&y, b, n, chunk ? chunk : n, a->size, mv->max))) {
            fprintf(stderr, "sm_run: mkt tail twin %d refused (%d)\n", v, e);
            exit(1);
        }
        sm_hash(&y.w, &hp2, &hc2);
        if (hp != hp2 || hc != hc2 || y.h.htail_len || y.h.htail_bad != (v ? 1 : 0)
            || memcmp(y.h.hpid, h->hpid, sizeof h->hpid) || y.mv.n != mv->n)
            die(v == 0 ? "mkt tail twin: format 5 (no tail)" : v == 1 ? "mkt tail twin: a truncated chain"
                       : "mkt tail twin: a tail past SM_MKT_HTAIL");
        if (v == 0) mkt_t5++; else mkt_tbad++;
        mw_free(&y); free(b);
    }
}

static void mkt_fix_fnv(unsigned char *b, size_t n)
{
    uint32_t h = swc_fnv1a(b, (uint32_t)(n - 4));
    memcpy(b + n - 4, &h, 4);
}

static void mkt_refusals(const SmWorld *w, const SmMoves *mv, const MBuf *m, uint32_t arena, uint32_t mvmax)
{   /* each must be a refusal (SM_E_ARG; never a crash), the error kept; FIXED = the FNV made valid again, so the
       semantic check itself refuses it */
    size_t n = m->n;
    unsigned char *b = malloc(n + 8);
    uint32_t bad = 0, np, cl0;
    MWorld x;
    MBuf f = { 0, 0, 0, -1 };
    SmMktHost h;
    memcpy(&np, m->b + 44, 4);
    cl0 = 128 + 4u * SM_MKT_HPID + 3u * SM_MKT_NCO + 8u * (uint32_t)(m->b[26] | m->b[27] << 8) + 16u * np;
#define BAD(what, len, edit, fix) do { memcpy(b, m->b, n); edit; if (fix) mkt_fix_fnv(b, len); \
        if (mkt_read(&x, b, len, 4096, arena, mvmax) != SM_E_ARG) die("mkt test: not refused: " what); \
        mw_free(&x); bad++; } while (0)
    BAD("tag", n, b[0] ^= 1, 1);
    BAD("format 1 (ABI 6)", n, b[4] = 1, 1);
    BAD("format 8", n, b[4] = 8, 1);
    BAD("format 5 with a tail size (+126)", n, (b[4] = 5, b[126] = b[126] ? b[126] : 1), 1);
    BAD("reserved byte +125", n, b[125] = 1, 1);
    BAD("keys byte +119 = 2", n, b[119] = 2, 1);
    BAD("keys byte +119 in format 6", n, (b[4] = 6, b[119] = 1), 1);
    if (m->b[119]) {                             /* (format 7: the first open record's keys out of order) */
        uint32_t ws = 128, i, nb;
        for (i = 0; i < 5; i++) ws += rd32(m->b + 76 + 4 * i);
        nb = m->b[ws + 2] | m->b[ws + 3] << 8;
        if (nb >= 2) BAD("keys increasing", n, wr32(b + ws + SM_WIN_HEAD4 + 2u * nb + 4u, rd32(b + ws + SM_WIN_HEAD4 + 2u * nb) + 1u), 1);
    }
    BAD("format 4 with loans (+120)", n, (b[4] = 4, b[120] = b[120] ? b[120] : 1), 1);
    BAD("the loans switch 2", n, b[124] = 2, 1);
    BAD("nwin past SM_WIN_OPEN_MAX", n, b[118] = (uint8_t)(SM_WIN_OPEN_MAX + 1u), 1);
    BAD("format 3 with nwin (+118)", n, (b[4] = 3, b[118] = 1), 1);
    BAD("format 2 with a game section (+116)", n, (b[4] = 2, b[116] = 1), 1);
    BAD("ngame past the host's store", n, (b[116] = (uint8_t)(SM_GAME_MAX + 1u), b[117] = (uint8_t)((SM_GAME_MAX + 1u) >> 8)), 1);
    BAD("rules version", n, b[6]++, 1);
    BAD("total size", n, b[8]++, 1);
    BAD("another world: nc", n, b[28]++, 1);
    BAD("another world: nkeys", n, b[26]++, 1);
    BAD("another world: start year", n, b[34]++, 1);
    BAD("np past cap", n, (b[44] = 0xFF, b[45] = 0xFF, b[46] = 0xFF), 1);
    BAD("a section size", n, b[76 + 4 * 5]++, 1);
    BAD("reserved bytes (+113)", n, b[113] = 1, 1);
    BAD("another mode (a later form)", n, b[112] = 1, 1);
    BAD("open = 4", n, b[23] = 4, 1);
    BAD("ageing 0 (unset)", n, b[25] = 0, 1);
    BAD("ageing 3", n, b[25] = 3, 1);
    BAD("nnew past np", n, (b[114] = 0xFF, b[115] = 0xFF), 1);
    if (m->b[23] != 1 && m->b[23] != 3) BAD("nnew outside a window", n, b[114] = 1, 1);
    {   /* the window section: its head's spare bytes, the need cursor, a need's role */
        uint32_t ws = 128, i;
        for (i = 0; i < 5; i++) ws += (uint32_t)(m->b[76 + 4 * i] | m->b[77 + 4 * i] << 8 | m->b[78 + 4 * i] << 16);
        uint32_t nd = rd32(m->b + 96) - 4u * SM_NEED_MAX;   /* (the need table: the section's tail) */
        if (m->b[118]) {                         /* (format 4: an open record's head) */
            BAD("the window head's spare bytes", n, b[ws + 10] = 1, 1);
            BAD("the record's spare bytes", n, b[ws + 68] = 1, 1);
            BAD("a record not open", n, b[ws] = 0, 1);
            BAD("grp 2", n, b[ws + 34] = 2, 1);
            BAD("kn past nn", n, (b[ws + 6] = (uint8_t)(b[ws + 8] + 1), b[ws + 7] = b[ws + 9]), 1);
            BAD("nn past SM_NEED_MAX", n, (b[ws + 8] = SM_NEED_MAX + 1, b[ws + 9] = 0), 1);
            BAD("a need's role", n, (b[ws + 8] = b[ws + 8] ? b[ws + 8] : 1, b[ws + 6] = 0, b[ws + 7] = 0,
                b[ws + nd] = 9), 1);
            BAD("nwin 0 with a record", n, b[118] = 0, 1);
        }
    }
    BAD("a player's role", n, b[128 + 4 * SM_MKT_HPID + 3 * SM_MKT_NCO + 8 * (b[26] | b[27] << 8) + 14] = 9, 1);
    BAD("players not ascending", n, memcpy(b + cl0 - 16, b + cl0 - 32, 4), 1);
    {   /* loans 2b, MC 24/11 deviation 1: the season and the fa_since marks; 2: a club's place (SmPlayer: club +10,
           fa_since +12; SmClub head: place +18, nplace +20) */
        uint32_t p0 = cl0 - 16u * np, i, fa = np, cp = np;
        BAD("a season past SM_SEASON_MAX", n, wr32(b + 36, SM_SEASON_MAX + 1u), 1);
        for (i = 0; i < np && (fa == np || cp == np); i++) {
            int16_t club = (int16_t)(m->b[p0 + 16 * i + 10] | m->b[p0 + 16 * i + 11] << 8);
            uint16_t fs = (uint16_t)(m->b[p0 + 16 * i + 12] | m->b[p0 + 16 * i + 13] << 8);
            if (club == SM_FA && fa == np) fa = i;
            if (club >= 0 && fs != SM_FA_LOAN && cp == np) cp = i;
        }
        if (cp == np) die("mkt test: no club player for the fa_since refusals");
        if (fa < np) {                           /* (the first save with a free agent: once, mkt_rt) */
            BAD("a free agent's fa_since SM_FA_LOAN", n, (b[p0 + 16 * fa + 12] = 0xFF, b[p0 + 16 * fa + 13] = 0xFF), 1);
            BAD("a fa_since past SM_SEASON_MAX", n, (b[p0 + 16 * fa + 12] = (uint8_t)(SM_SEASON_MAX + 1u),
                                                     b[p0 + 16 * fa + 13] = (uint8_t)((SM_SEASON_MAX + 1u) >> 8)), 1);
            mkt_fa_ref = 1;
        }
        BAD("a club player's fa_since = the reader's mark", n, (b[p0 + 16 * cp + 12] = 0xFE, b[p0 + 16 * cp + 13] = 0xFF), 1);
        BAD("a club player on loan with no record", n, (b[p0 + 16 * cp + 12] = 0xFF, b[p0 + 16 * cp + 13] = 0xFF), 1);
        BAD("a club's place past its nplace", n, (b[cl0 + 18] = 3, b[cl0 + 19] = 0, b[cl0 + 20] = 3, b[cl0 + 21] = 0), 1);
        BAD("a club's nplace past nc", n, (b[cl0 + 20] = 0xFF, b[cl0 + 21] = 0xFF), 1);
    }
    BAD("a club's n past 32", n, b[cl0 + 27] = 33, 1);
    if (!m->b[cl0 + 27] || !m->b[cl0 + 32 + 4u * m->b[cl0 + 27] + 27]) die("mkt test: clubs 0 / 1 empty");
    BAD("a club list past np", n, memset(b + cl0 + 32, 0xFF, 4), 1);
    BAD("another club's player", n, memcpy(b + cl0 + 32, b + cl0 + 64 + 4u * b[cl0 + 27], 4), 1);
    BAD("open vs the phases", n, b[23] = b[23] ? 0 : 1, 1);
    {   /* 4.3 loans (format 5): the records' checks - the section is the file's tail before the FNV */
        const uint32_t ls = (uint32_t)sizeof(SmLoan);   /* (12 B since loans 2b: pa, parent +4, borrower +6, kind +8,
                                                           ca +9, price4 +10) */
        uint32_t nln = rd32(m->b + 120), lo = (uint32_t)n - 4u - ls * nln - (m->b[126] | (uint32_t)m->b[127] << 8), i, k = nln;   /* (ABI 12: HOSTX after the loans) */
        for (i = 0; i < nln; i++) if (!(m->b[lo + ls * i + 8] & SM_LK_VOID)) { k = i; break; }
        if (k < nln) {
            uint32_t r = lo + ls * k;
            BAD("loans with the switch off", n, b[124] = 0, 1);
            BAD("a loan's borrower = its parent", n, memcpy(b + r + 6, b + r + 4, 2), 1);
            BAD("a loan VOID and ARMED", n, b[r + 8] |= SM_LK_VOID | SM_LK_ARMED, 1);
            BAD("a loan's kind 3", n, b[r + 8] |= SM_LK_KIND, 1);
            /* (a cond past 3 cannot be written: 2 bits of ca since loans 2b) */
            BAD("a loan's player not on loan at the borrower", n, b[r + 6] ^= 1, 1);
            BAD("a player on loan without his record", n, b[r + 8] |= SM_LK_VOID, 1);
            for (i = 0; i < nln; i++)
                if (i != k && !(m->b[lo + ls * i + 8] & SM_LK_VOID)) {
                    BAD("two records of one player", n, memcpy(b + lo + ls * i, b + r, ls), 1);
                    break;
                }
        }
    }
    BAD("a byte flipped (FNV)", n, b[n / 2] ^= 0x40, 0);
    BAD("the FNV itself", n, b[n - 1] ^= 1, 0);
    BAD("truncated", n - 1, (void)0, 0);
    BAD("a byte more", n + 1, b[n] = 0, 0);
    BAD("the header only", 128, (void)0, 0);
#undef BAD
    mkt_host(&h, 0);                             /* a fill error mid-file: returned at once, nothing more written */
    f.fail_at = (long)(n / 2);
    if (sm_mkt_save(w, wt_n ? wt : &win, &se, &lg, mv, &h, mput, &f) != -77 || f.n > n / 2) die("mkt test: a put error not returned");
    free(f.b);
    fprintf(stderr, "sm_run: mkt refusals: %u bad files refused, the error kept\n", bad);
    free(b);
}

/* SM_RUN_NNEW_TEST=1 (MC 15/11, item 3b): SmWorld.nnew. A summer window, its first buyer done, two sm_note_new
   records (nnew 2); NAME.MKT saved and read into a fresh world: nnew 2 again, the window finished there with the
   SM_CHECKS count clean and no SM_F_NEW left. Then the same file with header +114 = 0 (FNV fixed: a valid file):
   the closing's SM_CHECKS must catch it. (nnew past np: a refusal, mkt_refusals.) */
static void nnew_test(SmWorld *w, SwcArena *a)
{
    SmMoves mv;
    MBuf m = { 0, 0, 0, -1 };
    SmMktHost h;
    MWorld x;
    uint32_t i, pid, k;
    mv.max = 1u << 16; mv.m = malloc(mv.max * sizeof *mv.m); mv.n = 0;
    if (!mv.m) die("memory");
    if (!lg.row && (!(lg.row = calloc(4u * w->nc + 1, 2)) || !(lg.str = calloc(w->nc + 1u, 2)))) die("memory");
    w->human = 1;                                /* (club 0: the human's) */
    check(sm_window_begin(w, &win, 0, 2u * w->season, 0, 0, a), "nnew test: begin");
    do check(sm_window_step(w, &win, 1, &mv, a) == SM_MORE ? SM_OK : -99, "nnew test: a slice");
    while (w->open == 3 || win.next < 1);
    for (k = 0; k < 2; k++)
        check(sm_note_new(w, 0, 1, (uint16_t)(w->start_year + w->season - 25u), (uint8_t)(1 + k), 300, &pid), "nnew test: new");
    if (w->nnew != 2) die("nnew test: nnew after two sm_note_new");
    mkt_host(&h, 0);
    if (w->c6) memcpy(h.c6_season, w->c6, w->nco);
    check(sm_mkt_save(w, &win, &se, &lg, &mv, &h, mput, &m), "nnew test: save");
    if (m.b[114] != 2 || m.b[115]) die("nnew test: the header's nnew");
    check(mkt_read(&x, m.b, m.n, m.n, a->size, mv.max), "nnew test: load");
    if (x.w.nnew != 2) die("nnew test: nnew after the load");
    check(sm_window_step(&x.w, x.win, 0, &x.mv, &x.a), "nnew test: the closing (loaded)");
    for (i = 0; i < x.w.np; i++) if (x.w.pl[i].flags & SM_F_NEW) die("nnew test: SM_F_NEW left");
    if (x.w.nnew || x.w.open) die("nnew test: the window not closed");
    mw_free(&x);
    m.b[114] = 0;                                /* a corrupt (but well-formed) nnew: 0 with two SM_F_NEW players */
    mkt_fix_fnv(m.b, m.n);
    check(mkt_read(&x, m.b, m.n, m.n, a->size, mv.max), "nnew test: load (nnew 0)");
    check_expect = 1;
    sm_window_step(&x.w, x.win, 0, &x.mv, &x.a);
    die("nnew test: the corrupt nnew not caught");
}

/* SM_RUN_GAME_TEST=1 (ABI 8, MC 20/11): the game-origin players. sm_note_game / sm_note_gone / sm_game_rec on the
   sample world (club 0 the human's): the refusals (sm_note_new on a CPU club - the human-only call stays refused -,
   sm_note_game on the human's club / past nc / no name, sm_note_gone on a human club / a wrong club / twice), a game
   player made at a CPU club (pid next_pid, last arrival, SM_F_GEN | SM_F_GAME, the record kept), a player gone (in no
   club, not a free agent, his entry dropped), a full store (MC 20/11: SM_E_FULL, nothing made - no plain generated
   player -, no store: the same), the reuse of a released player's entry (he retires: MC 20/11 Q2) and the reuse of a
   left player's entry; inside a window (SM_F_NEW, nnew; the window closes clean); NAME.MKT format 3 round trip (the
   same bytes, the store and the flags back), a format-2 file read (no game section), and the store's refusals. */
static uint32_t pidx(const SmWorld *w, uint32_t pid)   /* pl's index of pid (ascending ids) */
{
    uint32_t lo = 0, hi = w->np, m;
    while (lo < hi) { m = (lo + hi) / 2; if (w->pl[m].pid < pid) lo = m + 1; else hi = m; }
    return lo;
}

static void game_test(SmWorld *w, SwcArena *a)
{
    SmMoves mv;
    MBuf m = { 0, 0, 0, -1 };
    SmMktHost h;
    MWorld x;
    uint8_t rec[6][38], store[SM_GAME_REC * 3];
    uint32_t i, k, pid[6], q, x1, y1, n0, np0, nb = 0;
    int e;
    const uint8_t *g;
    const SmClub *c;
#define GT(c, what) do { if (!(c)) die("game test: " what); nb++; } while (0)
    mv.max = 1u << 16; mv.m = malloc(mv.max * sizeof *mv.m); mv.n = 0;
    if (!mv.m) die("memory");
    if (!lg.row && (!(lg.row = calloc(4u * w->nc + 1, 2)) || !(lg.str = calloc(w->nc + 1u, 2)))) die("memory");
    for (k = 0; k < 6; k++) {                    /* (the game's invented records: nat, name, position / face, skills) */
        memset(rec[k], 0, 38);
        rec[k][0] = (uint8_t)(10 + k), rec[k][2] = (uint8_t)(12 + k);
        snprintf((char *)rec[k] + 3, 22, "INVENTED N%u", k);
        rec[k][26] = (uint8_t)((1 + k % 7) << 5 | 1 << 3), rec[k][28] = 0x34, rec[k][29] = 0x56, rec[k][32] = (uint8_t)(20 + k);
    }
    w->human = 1;                                /* (club 0: the human's) */
    w->game = store, w->game_cap = 3, w->ngame = 0;
    c = &w->cl[1];
    np0 = w->np;
    GT(sm_note_new(w, 1, 1, 1999, 1, 300, &pid[0]) == SM_E_ARG, "sm_note_new took a CPU club");
    GT(sm_note_game(w, 0, rec[0], 1999, 1, 320, &pid[0]) == SM_E_ARG, "sm_note_game took the human's club");
    GT(sm_note_game(w, w->nc, rec[0], 1999, 1, 320, &pid[0]) == SM_E_ARG, "sm_note_game took a club past nc");
    GT(sm_note_game(w, 1, 0, 1999, 1, 320, &pid[0]) == SM_E_ARG, "sm_note_game took no record");
    rec[5][3] = 0;
    GT(sm_note_game(w, 1, rec[5], 1999, 1, 320, &pid[0]) == SM_E_ARG, "sm_note_game took a record with no name");
    rec[5][3] = 'X';
    GT(sm_note_game(w, 1, rec[0], 1999, SM_ROLES, 320, &pid[0]) == SM_E_ARG, "sm_note_game took a bad role");
    GT(w->np == np0 && w->ngame == 0, "a refusal changed the world");
    n0 = c->n;
    check(sm_note_game(w, 1, rec[0], 1999, SM_D, 320, &pid[0]), "game test: sm_note_game");
    x1 = w->np - 1u;
    GT(w->pl[x1].pid == pid[0] && pid[0] == w->next_pid - 1u && w->pl[x1].club == 1 && c->n == n0 + 1u
       && c->players[c->n - 1u] == x1 && w->pl[x1].nat == rec[0][0] && w->pl[x1].q == 320 && w->pl[x1].role == SM_D
       && (w->pl[x1].flags & (SM_F_GEN | SM_F_GAME | SM_F_NEW)) == (SM_F_GEN | SM_F_GAME), "the game player's record");
    GT((g = sm_game_rec(w, pid[0])) && !memcmp(g, rec[0], 38) && w->ngame == 1, "sm_game_rec");
    GT(!sm_game_rec(w, w->pl[0].pid), "sm_game_rec of a shipped player");
    y1 = c->players[0];                          /* (a shipped player of club 1) */
    GT(sm_note_gone(w, w->pl[y1].pid, 2) == SM_E_STATE, "sm_note_gone at a wrong club");
    GT(sm_note_gone(w, w->pl[w->cl[0].players[0]].pid, 0) == SM_E_ARG, "sm_note_gone took the human's club");
    n0 = c->n;
    check(sm_note_gone(w, w->pl[y1].pid, 1), "game test: sm_note_gone");
    for (i = 0, k = 0; i < c->n; i++) k += c->players[i] == y1;
    GT(w->pl[y1].club == SM_RETIRED && c->n == n0 - 1u && !k && w->lst_np == 0, "the gone player still somewhere");
    GT(sm_note_gone(w, w->pl[y1].pid, 1) == SM_E_ARG, "sm_note_gone twice");
    check(sm_note_game(w, 2, rec[1], 1999, SM_M, 400, &pid[1]), "game test: game 2");
    check(sm_note_game(w, 2, rec[2], 1999, SM_A, 500, &pid[2]), "game test: game 3");
    GT(w->ngame == 3, "three entries");
    np0 = w->np, n0 = w->cl[2].n, q = w->next_pid;      /* (MC 20/11: the cap+1-th call refused, nothing made) */
    pid[3] = 0xFFFFFFFFu;
    e = sm_note_game(w, 2, rec[3], 1999, SM_A, 500, &pid[3]);
    GT(e == SM_E_FULL && w->np == np0 && w->cl[2].n == n0 && w->next_pid == q && w->ngame == 3 && pid[3] == 0xFFFFFFFFu,
       "a full store: not refused (a plain generated player made?)");
    for (k = 0; k < 3; k++) GT(!memcmp(sm_game_rec(w, pid[k]), rec[k], 38), "a full store: an entry changed");
    {   /* no store at all: refused the same way */
        uint8_t *gs = w->game;
        w->game = 0;
        GT(sm_note_game(w, 2, rec[3], 1999, SM_A, 500, &pid[3]) == SM_E_FULL && w->np == np0, "no store: not refused");
        w->game = gs;
    }
    pid[3] = pid[2];                             /* (kept as a valid pid for the loaded-entry checks below) */
    check(sm_note_gone(w, pid[1], 2), "game test: a game player gone");
    GT(w->ngame == 2 && !sm_game_rec(w, pid[1]) && !memcmp(sm_game_rec(w, pid[2]), rec[2], 38)
       && !memcmp(sm_game_rec(w, pid[0]), rec[0], 38), "a gone game player's entry");
    check(sm_note_game(w, 3, rec[4], 1999, SM_G, 200, &pid[4]), "game test: game 4");
    q = pidx(w, pid[2]);                     /* (game 3 retires: a season end's retirement, by hand) */
    for (i = 0; i < w->cl[2].n && w->cl[2].players[i] != q; i++) ;
    for (; i + 1 < w->cl[2].n; i++) w->cl[2].players[i] = w->cl[2].players[i + 1];
    w->cl[2].n--, w->cl[2].rc[SM_A]--, w->pl[q].club = SM_RETIRED;
    check(sm_note_game(w, 3, rec[5], 1999, SM_M, 300, &pid[5]), "game test: game 5 (reuse)");
    GT(w->ngame == 3 && !sm_game_rec(w, pid[2]) && !memcmp(sm_game_rec(w, pid[5]), rec[5], 38), "the retired's entry reused");
    /* NAME.MKT format 3: the store through a save / load */
    w->game_cap = 3;
    mkt_host(&h, 0);
    if (w->c6) memcpy(h.c6_season, w->c6, w->nco);
    check(sm_mkt_save(w, &win, &se, &lg, &mv, &h, mput, &m), "game test: save");
    GT(m.b[4] == 7 && m.b[116] == 3 && !m.b[117], "the header's format / ngame");
    check(mkt_read(&x, m.b, m.n, 7, a->size, mv.max), "game test: load");
    {
        uint32_t hp, hc, hp2, hc2;
        MBuf m2 = { 0, 0, 0, -1 };
        sm_hash(w, &hp, &hc); sm_hash(&x.w, &hp2, &hc2);
        GT(hp == hp2 && hc == hc2 && x.w.ngame == 3 && !memcmp(x.w.game, w->game, 3u * SM_GAME_REC), "the loaded store");
        for (k = 0; k < 6; k++) GT((sm_game_rec(&x.w, pid[k]) != 0) == (k == 0 || k == 4 || k == 5), "a loaded entry");
        x.lg.played = lg.played;
        check(sm_mkt_save(&x.w, x.win, &x.se, &x.lg, &x.mv, &x.h, mput, &m2), "game test: save (loaded)");
        GT(m2.n == m.n && !memcmp(m.b, m2.b, m.n), "the loaded world saves other bytes");
        free(m2.b);
    }
    mw_free(&x);
    {   /* the store's refusals (FNV made valid: the semantic checks refuse) */
        unsigned char *b = malloc(m.n);
        size_t gs = m.n - 4 - 3u * SM_GAME_REC - sizeof(SmLoan) * rd32(m.b + 120) - (m.b[126] | (size_t)m.b[127] << 8);   /* (the game section: before the loans and HOSTX) */
#define GBAD(what, edit) do { memcpy(b, m.b, m.n); edit; mkt_fix_fnv(b, m.n); \
        GT(mkt_read(&x, b, m.n, 4096, a->size, mv.max) == SM_E_ARG, "not refused: " what); mw_free(&x); } while (0)
        GBAD("an entry twice", memcpy(b + gs + SM_GAME_REC, b + gs, 4));
        GBAD("an entry past next_pid", memset(b + gs, 0xFF, 4));
        GBAD("an entry with no name", b[gs + 4 + 3] = 0);
        GBAD("a game player without an entry", memcpy(b + gs, &w->pl[0].pid, 4));
        memcpy(b, m.b, m.n);
        {   /* a host with no store */
            MWorld y;
            mkt_read(&y, 0, 0, 0, a->size, mv.max);
            free(y.w.game); y.w.game = 0; y.w.game_cap = 0;
            {
                SmMkt mk;
                int r = sm_mkt_begin(&mk, &y.w, y.win, &y.se, &y.lg, &y.mv, &y.h, &y.a);
                if (!r) r = sm_mkt_feed(&mk, b, (uint32_t)m.n);
                if (!r) r = sm_mkt_end(&mk);
                GT(r == SM_E_ARG, "not refused: a host with no store");
            }
            mw_free(&y);
        }
#undef GBAD
        free(b);
    }
    free(m.b);
    /* format 2 (ABI 7's) still read: a save with no store entries, its format 2 */
    {
        uint16_t ng = w->ngame;
        MBuf m2 = { 0, 0, 0, -1 };
        for (k = 0; k < w->np; k++) w->pl[k].flags &= (uint8_t)~SM_F_GAME;
        w->ngame = 0;
        check(sm_mkt_save(w, &win, &se, &lg, &mv, &h, mput, &m2), "game test: save (no store)");
        GT(m2.b[4] == 7 && !m2.b[116], "ngame 0");
        {   /* (ABI 8's format 3 first, then its format 2) */
            MBuf m3 = { 0, 0, 0, -1 };
            GT(mkt_to3(&m2, &m3), "a format-3 twin");
            free(m2.b); m2 = m3;
        }
        m2.b[4] = 2;
        mkt_fix_fnv(m2.b, m2.n);
        check(mkt_read(&x, m2.b, m2.n, m2.n, a->size, mv.max), "game test: a format-2 file");
        GT(x.w.ngame == 0 && x.w.np == w->np, "the format-2 world");
        mw_free(&x);
        free(m2.b);
        w->ngame = ng;
    }
    /* MC 20/11 Q2: a full store evicts a released (free agent) player's entry - he retires with it - and refuses only
       with every entry's player at a club */
    GT(w->ngame == 3 && w->game_cap == 3, "the store full before the eviction");
    q = pidx(w, pid[4]);                         /* (game 4 released by hand: a free agent, in no club) */
    for (i = 0; i < w->cl[3].n && w->cl[3].players[i] != q; i++) ;
    for (; i + 1 < w->cl[3].n; i++) w->cl[3].players[i] = w->cl[3].players[i + 1];
    w->cl[3].n--, w->cl[3].rc[SM_G]--, w->pl[q].club = SM_FA;
    GT(sm_note_game(w, 2, rec[1], 1999, SM_M, 400, &pid[1]) == SM_MORE, "a released player's entry evicted: not SM_MORE");
    GT(w->ngame == 3 && w->pl[q].club == SM_RETIRED && !sm_game_rec(w, pid[4]) && !memcmp(sm_game_rec(w, pid[1]), rec[1], 38)
       && !memcmp(sm_game_rec(w, pid[0]), rec[0], 38) && !memcmp(sm_game_rec(w, pid[5]), rec[5], 38),
       "the released player's entry not evicted (or he did not retire with it)");
    np0 = w->np;
    GT(sm_note_game(w, 2, rec[3], 1999, SM_A, 500, &pid[3]) == SM_E_FULL && w->np == np0, "every entry live: not refused");
    /* inside a window: SM_F_NEW + nnew, a gone player, the window closes clean (SM_CHECKS) */
    w->game_cap = 3, w->ngame = 0;
    for (k = 0; k < w->np; k++) w->pl[k].flags &= (uint8_t)~SM_F_GAME;
    check(sm_window_begin(w, &win, 0, 2u * w->season, 0, 0, a), "game test: begin");
    do check(sm_window_step(w, &win, 1, &mv, a) == SM_MORE ? SM_OK : -99, "game test: a slice");
    while (w->open == 3 || win.next < 1);
    for (k = 1; k < w->nc && (w->cl[k].n >= SM_SQUAD_CAP || w->cl[k].n < 2); k++) ;
    check(sm_note_game(w, k, rec[0], 1999, SM_D, 320, &pid[0]), "game test: in the window");
    q = pidx(w, pid[0]);
    GT((w->pl[q].flags & (SM_F_NEW | SM_F_GAME)) == (SM_F_NEW | SM_F_GAME) && w->nnew == 1, "SM_F_NEW / nnew");
    check(sm_note_gone(w, w->pl[w->cl[k].players[0]].pid, (int32_t)k), "game test: gone in the window");
    check(sm_window_step(w, &win, 0, &mv, a), "game test: the closing");
    GT(!w->open && !w->nnew && !(w->pl[q].flags & SM_F_NEW) && (w->pl[q].flags & SM_F_GAME), "the window's end");
    GT(!memcmp(sm_game_rec(w, pid[0]), rec[0], 38), "the store after the window");
#undef GT
    fprintf(stderr, "sm_run: game test (sm_note_game / sm_note_gone / sm_game_rec, the store full and reused, a window, "
            "NAME.MKT format 7 round trip (host tail) + format 5 / 3 / 2 read + 5 refusals): %u checks ok\n", nb);
    exit(0);
}

/* SM_RUN_AGEING_TEST=1 (MC 15/11, ABI 7): a new career on realistic and calm x NO / SI keeps SmWorld.ageing 1 / 2
   (never 0) through sm_init, a window and a NAME.MKT round trip (header +25); UNSET (0) is refused by sm_init and
   sm_season_end_begin (SM_E_ARG, nothing changed); a .MKT with 0: mkt_refusals. */
static void ageing_test(uint64_t seed)
{
    uint32_t pr, ag, n = 0;
    for (pr = 0; pr < 2; pr++)
        for (ag = SM_AGEING_NO; ag <= SM_AGEING_SI; ag++) {
            MWorld x, y;
            MBuf m = { 0, 0, 0, -1 };
            SmMktHost h;
            int e;
            mkt_read(&x, 0, 0, 0, SM_ARENA_MAX * 4u, 1u << 16);
            x.w.next_pid = x.w.np;
            x.w.ageing = SM_AGEING_UNSET;
            if (sm_init(&x.w, seed, (uint8_t)pr, 1, &x.a) != SM_E_ARG) die("ageing test: sm_init took UNSET");
            x.w.ageing = (uint8_t)ag;
            check(sm_init(&x.w, seed, (uint8_t)pr, 1, &x.a), "ageing test: sm_init");
            check(sm_window(&x.w, 0, 2, &x.mv, &x.a), "ageing test: a window");
            x.w.ageing = SM_AGEING_UNSET;
            e = sm_season_end_begin(&x.w, &x.se, 0, 0, 0, x.w.season, 1, 0, &x.a);
            if (e != SM_E_ARG || x.w.open) die("ageing test: sm_season_end_begin took UNSET");
            x.w.ageing = (uint8_t)ag;
            x.mv.n = 0;
            mkt_host(&h, 0);
            if (x.w.c6) memcpy(h.c6_season, x.w.c6, x.w.nco);
            check(sm_mkt_save(&x.w, x.win, &x.se, &x.lg, &x.mv, &h, mput, &m), "ageing test: save");
            if (m.b[25] != ag) die("ageing test: the header's ageing");
            check(mkt_read(&y, m.b, m.n, m.n, SM_ARENA_MAX * 4u, 1u << 16), "ageing test: load");
            if (y.w.ageing != ag) die("ageing test: ageing after the load");
            mw_free(&x); mw_free(&y); free(m.b);
            n++;
        }
    fprintf(stderr, "sm_run: ageing test: %u careers (realistic / calm x NO / SI) keep ageing 1 / 2 through init, a window "
            "and save / load; UNSET refused by sm_init and sm_season_end_begin\n", n);
    exit(0);
}

/* SM_RUN_SE_BUDGET=N (default: SM_RUN_BUDGET): every season end in slices of N units (sm_season_end_begin /
   _step); SM_RUN_FULLTEST: the begin and the first step with one record short too */
static uint32_t se_budget, se_slices;
static int prof;                         /* SM_RUN_PROF=1: every window / season-end slice on stderr: where it began and
                                            ended (buyers; phase/group/next), its moves and its host time */

static void full_se(SmWorld *w, SmMoves *mv, SwcArena *a, int begin, const SmTable *t, uint32_t nt)
{
    uint32_t cap = w->cap, hp, hc, hp2, hc2, np = w->np, used = a->used, nx = w->next_pid, lnp = w->lst_np, nmv = mv->n;
    uint32_t season = w->season;
    SmSeasonEnd keep_ = se;
    int e;
    sm_hash(w, &hp, &hc);
    if (begin) w->cap = w->np + sm_room(w, 2) - 1;
    else {                                       /* the first step: 3 records a club of the ending groups, one short */
        uint32_t i, n = 0, co;
        for (i = 0; i < w->nc; i++) {
            co = w->cl[i].lcountry;
            n += co < w->nco ? (e_cset[co >> 3] >> (co & 7u)) & 1u : (uint32_t)e_native;
        }
        w->cap = w->np + (uint32_t)(SM_YOUTH_MIN + SM_YOUTH_N - 1) * n - 1;
    }
    e = begin ? sm_season_end_begin(w, &se, t, nt, e_cset, e_cs, e_native, e_divs, a) : sm_season_end_step(w, &se, se_budget, mv, a);
    sm_hash(w, &hp2, &hc2);
    if (e != SM_E_FULL || hp2 != hp || hc2 != hc || w->np != np || mv->n != nmv || a->used != used || w->next_pid != nx ||
        w->lst_np != lnp || w->season != season || memcmp(&keep_, &se, sizeof se)) {
        fprintf(stderr, "sm_run: season end %u, %s, cap one short: %d (SM_E_FULL wanted), or the state changed\n",
                season, begin ? "begin" : "first step", e);
        exit(1);
    }
    w->cap = cap;
}

static int sliced_se(SmWorld *w, const SmTable *t, uint32_t nt, SmMoves *mv, SwcArena *a, int full)
{
    int e, first = 1, first_more = 1;
    mv->n = 0;
    if (full) full_se(w, mv, a, 1, t, nt);
    if ((e = sm_season_end_begin(w, &se, t, nt, e_cset, e_cs, e_native, e_divs, a))) return e;
    do {
        if (full && first) full_se(w, mv, a, 0, t, nt);
        first = 0;
        se_slices++;
        {
            uint32_t p0 = se.phase, g0 = se.grp, n0 = se.next, m0 = mv->n;
            clock_t t0 = clock();
            e = se_step(w, &se, se_budget, mv, a);
            if (prof) fprintf(stderr, "prof se %u: %u/%u/%u .. %u/%u/%u moves %u %.3f ms\n", e_cs, p0, g0, n0, se.phase, se.grp,
                              se.next, mv->n - m0, (double)(clock() - t0) * 1000.0 / CLOCKS_PER_SEC);
            if (se_budget && (e == SM_OK || e == SM_MORE)   /* (MC 30/11: a slice's bound, docs/market.md 5d) */
                && mv->n - m0 > (se_budget > SM_SQUAD_CAP ? se_budget : (uint32_t)SM_SQUAD_CAP) + SM_SE_FILL_MAX)
                die("season end: a slice past max(budget, SM_SQUAD_CAP) + SM_SE_FILL_MAX moves");
        }
        if (e == SM_MORE && first_more) { first_more = 0; open_test(w, a); }
        if (e == SM_MORE && mkt_test) mkt_rt(w, a, mv, 0);
    } while (e == SM_MORE);
    if (!e && w->open != (w->nwin ? 1u : 0u)) die("season end done, w->open not the instances' (row 13: open = nwin ? 1 : 0)");
    return e;
}

/* SM_RUN_SEOPEN_TEST=1 (row 13, MC 22/11: the 403c20 bug's twin): a sliced season end (open 2) while an instance of
   a group sits between two buyers (nwin 1). NAME.MKT saved there must read back (format 4: open 2 with an open
   record) and save the same bytes; then the season end finishes (open = nwin ? 1 : 0 = 1) and the instance closes
   (open 0). e: the SMT2's first native season end (its tables). */
static void seopen_test(SmWorld *w, SwcArena *a, const Ev *e)
{
    static SmMoves mv;
    uint8_t cs[SM_MKT_NCO / 8] = { 1 };          /* (the group: home 0) */
    int r;
    uint32_t i, m0, nlv = 0, nret = 0, nce = 0;
    int16_t *cap0;
    uint16_t *lv0;
    mv.max = 1u << 16; mv.m = malloc(mv.max * sizeof *mv.m); mv.n = 0;
    if (!mv.m || !(wk_order = malloc(2u * w->nc + 2)) || !(wk_key = malloc(4u * w->nc + 4))) die("memory");
    if (!lg.row && (!(lg.row = calloc(4u * w->nc + 1, 2)) || !(lg.str = calloc(w->nc + 1u, 2)))) die("memory");
    if (!se.smed && !(se.smed = malloc(4u * (w->nkeys ? w->nkeys : 1u)))) die("memory");
    memset(&wt[0], 0, sizeof wt[0]);
    wt[0].order = wk_order, wt[0].key = wk_key, wt[0].cap = win.cap, wt[0].need = win.need;
    check(sm_window_begin(w, &wt[0], 0, 2u * w->season, cs, 0, a), "seopen test: the group's begin");
    wt_n = 1;
    memcpy(e_cset, e->cset, sizeof e_cset);
    e_cs = e->season, e_native = e->kind;
    if (!(cap0 = malloc(4u * w->nkeys)) || !(lv0 = malloc(2u * w->nc))) die("memory");
    memcpy(cap0, wt[0].cap, 4u * w->nkeys);      /* (MC's C6 3, CHOSEN: the caps written at the begin stay till the
                                                    close, promotions or not) */
    for (i = 0; i < w->nc; i++) lv0[i] = w->cl[i].level;
    m0 = mv.n;
    check(sm_season_end_begin(w, &se, e->t, e->nt, e_cset, e_cs, e_native, 0, a), "seopen test: sm_season_end_begin");
    if ((r = sm_season_end_step(w, &se, 1, &mv, a)) != SM_MORE || w->open != 2 || w->nwin != 1)
        { fprintf(stderr, "sm_run: seopen test: one slice: %d, open %u, nwin %u\n", r, w->open, w->nwin); exit(1); }
    mkt_test = 1;
    mkt_rt(w, a, &mv, 1);                        /* (save, read into a fresh world, the same bytes again: it goes on) */
    if (w->open != 2 || w->nwin != 1 || wt_n != 1) die("seopen test: the loaded world");
    while ((r = sm_season_end_step(w, &se, 0, &mv, a)) == SM_MORE) {}
    check(r, "seopen test: the season end's rest");
    if (w->open != 1 || w->nwin != 1) die("seopen test: open after the season end (1 wanted: the instance)");
    if (memcmp(cap0, wt[0].cap, 4u * w->nkeys)) die("seopen test: a cap changed by the season end");
    for (i = 0; i < w->nc; i++) nlv += w->cl[i].level != lv0[i];
    for (i = m0; i < mv.n; i++)                  /* (the group's own clubs: contract ends and retirements mid-window) */
        if (mv.m[i].from >= 0 && w->cl[mv.m[i].from].home == 0)
            nret += mv.m[i].kind == SM_K_RETIRE, nce += mv.m[i].kind == SM_K_CONTRACT_END;
    if (!nlv || (w->ageing == SM_AGEING_SI && (!nret || !nce)))
        { fprintf(stderr, "sm_run: seopen test: %u level changes, %u retirements, %u contract ends\n", nlv, nret, nce); exit(1); }
    check(sm_window_step(w, &wt[0], 0, &mv, a), "seopen test: the instance's close");
    if (w->open || w->nwin) die("seopen test: open after the close");
    fprintf(stderr, "sm_run: seopen test (a season end sliced while a group's instance sits between buyers: NAME.MKT "
            "at open 2 with 1 open record read back, the same bytes; open 1 after it, 0 after the close; the group's "
            "own clubs: %u retirements + %u contract ends mid-window; %u clubs changed level, the caps kept): ok\n",
            nret, nce, nlv);
    exit(0);
}

/* SM_RUN_LOANFIFA_TEST=1 (FIFA-exact loans, MC 26/11; the oracle's test_loans_fifa_* twins, RSTP art. 10):
   (1) R2 the pair: 3 live loans s -> c (2 of them free) refuse a 4th even for a free player; c -> s is another pair; one
       ended -> accepted. Red: the old per-season over-21 key counts 1 there.
   (2) R3 club-trained: s at 6 out, a 20-year-old refused at 2 seasons since his registration, free at 3; an over-21
       club-trained one counts; a permanent move (sm_note_move, loans on) restarts since.
   (3) R3's age by the parent's season end: s's country not ended in this career season -> 21 free; ended -> 22 by the
       next end, not free (red: the old age-at-deal rule exempted him); AGEING NO -> free. */
#ifdef SM_CHECKS                                /* (sm_loan_caps: SM_CHECKS only) */
static void loanfifa_test(SmWorld *w, SwcArena *a)
{
    SmWorld w2;
    SmLoan *tab = 0;
    SmPlayer *p;
    uint32_t i, k, sc = 0xFFFFFFFFu, cc = 0xFFFFFFFFu, pi = 0xFFFFFFFFu, nb = 0, old = 0;
    uint8_t c6s;
    int r;
    for (i = 0; i < w->nc && cc == 0xFFFFFFFFu; i++) {   /* (two CPU clubs of one league country, with players) */
        const SmClub *c = &w->cl[i];
        if (c->lcountry >= w->nco || c->n < 2 || (w->human && i == w->human - 1u) || (w->human2 && i == w->human2 - 1u))
            continue;
        if (sc == 0xFFFFFFFFu) sc = i;
        else if (c->lcountry == w->cl[sc].lcountry) cc = i;
    }
    if (cc == 0xFFFFFFFFu || !w->c6) die("loanfifa test: no two CPU clubs of one league country (or no C6)");
    w2 = *w;
    if (!(w2.pl = malloc(sizeof(SmPlayer) * w->cap)) || !(w2.cl = malloc(sizeof(SmClub) * w->nc))
        || !(w2.c6 = malloc(w->nco)) || !(tab = malloc(sizeof(SmLoan) * 16u))) die("memory");
    memcpy(w2.pl, w->pl, sizeof(SmPlayer) * w->cap);
    memcpy(w2.cl, w->cl, sizeof(SmClub) * w->nc);
    memcpy(w2.c6, w->c6, w->nco);
    w2.lst = 0, w2.lst_np = 0, w2.open = 0;
    w2.loans = 1, w2.ln = tab, w2.nln = 0, w2.ln_cap = 16, w2.ln_full = 0;
    w2.season = 5;                               /* (room for SM_LOAN_TRAINED seasons since a registration) */
    pi = w2.cl[sc].players[0];
    p = &w2.pl[pi];
    c6s = w2.c6[w2.cl[sc].lcountry] = (uint8_t)(w2.season - 1u);   /* (s's end still ahead in this career season) */
    /* (1) */
    p->born = (uint16_t)(w2.start_year + (w2.ageing == SM_AGEING_SI ? w2.season - 1u : 0u) - 19u);
    p->fa_since = (uint16_t)(w2.season - SM_LOAN_TRAINED);
    if ((r = sm_loan_caps(&w2, pi, sc, cc, a)) != 3) { fprintf(stderr, "sm_run: loanfifa test: setup %d (3)\n", r); exit(1); }
    for (k = 0; k < 3; k++) {
        if (sm_loan_pack(&tab[w2.nln++], 900000u + k, sc, cc, SM_LOAN_STRAIGHT | ((k + 1u) & 3u) << 2 | SM_LK_ARMED
                         | (k < 2 ? SM_LK_YOUNG : 0u), 0, 0, 0, 0)) die("loanfifa test: a record");
        old += k == 2 && ((k + 1u) & 3u) == 3u;  /* (the old key: over-21s of one deal season) */
    }
    if ((r = sm_loan_caps(&w2, pi, sc, cc, a)) != 2) { fprintf(stderr, "sm_run: loanfifa test: R2 a 4th live loan s -> c: %d (2)\n", r); exit(1); }
    if (old >= SM_LOAN_PAIR_MAX) die("loanfifa test: red twin - the old per-season key would refuse it too");
    if (!((r = sm_loan_caps(&w2, pi, cc, sc, a)) & 1)) { fprintf(stderr, "sm_run: loanfifa test: R2 c -> s refused: %d\n", r); exit(1); }
    tab[0] = tab[--w2.nln];
    if (!((r = sm_loan_caps(&w2, pi, sc, cc, a)) & 1)) { fprintf(stderr, "sm_run: loanfifa test: R2 a freed place: %d\n", r); exit(1); }
    /* (2) */
    w2.nln = 0;
    for (i = k = 0; i < w2.nc && k < SM_LOAN_OUT_MAX; i++) {
        if (i == sc || i == cc) continue;
        if (sm_loan_pack(&tab[w2.nln++], 900100u + k, sc, i, SM_LOAN_STRAIGHT | 1u << 2 | SM_LK_ARMED, 0, 0, 0, 0))
            die("loanfifa test: a record");
        k++;
    }
    p->born = (uint16_t)(w2.start_year + (w2.ageing == SM_AGEING_SI ? w2.season - 1u : 0u) - 20u);
    for (k = 0; k < 2; k++) {
        p->fa_since = (uint16_t)(w2.season - SM_LOAN_TRAINED + 1u - k);
        if ((r = sm_loan_caps(&w2, pi, sc, cc, a)) != (k ? 3 : 0)) {
            fprintf(stderr, "sm_run: loanfifa test: R3 %u seasons at the club: %d (%d)\n", SM_LOAN_TRAINED - 1u + k, r, k ? 3 : 0);
            exit(1);
        }
    }
    p->born = (uint16_t)(p->born - 3u);
    if ((r = sm_loan_caps(&w2, pi, sc, cc, a)) != 0) { fprintf(stderr, "sm_run: loanfifa test: R3 an over-21 outside the 6 / 6: %d\n", r); exit(1); }
    {
        uint32_t q = w2.cl[cc].players[w2.cl[cc].n - 1u];
        w2.pl[q].fa_since = 1;
        check(sm_note_move(&w2, w2.pl[q].pid, (int32_t)sc, 0, (int32_t)cc, 0), "loanfifa test: a permanent move");
        if (w2.pl[q].fa_since != (uint16_t)w2.season) die("loanfifa test: a permanent move did not restart since");
    }
    /* (3) */
    w2.nln = 0;
    w2.ageing = SM_AGEING_SI;
    p->born = (uint16_t)(w2.start_year + w2.season - 1u - 21u);
    p->fa_since = (uint16_t)(w2.season - SM_LOAN_TRAINED);
    if (!((r = sm_loan_caps(&w2, pi, sc, cc, a)) & 2)) { fprintf(stderr, "sm_run: loanfifa test: end ahead, 21: %d (free)\n", r); exit(1); }
    w2.c6[w2.cl[sc].lcountry] = (uint8_t)w2.season;
    if ((r = sm_loan_caps(&w2, pi, sc, cc, a)) & 2) { fprintf(stderr, "sm_run: loanfifa test: end passed, 22 by the next: %d (not free)\n", r); exit(1); }
    if ((int32_t)(w2.start_year + w2.season - 1u) - p->born > SM_LOAN_AGE_FREE) die("loanfifa test: red twin - not 21 now");
    w2.ageing = SM_AGEING_NO;
    p->born = (uint16_t)(w2.start_year - 21u);
    if (!((r = sm_loan_caps(&w2, pi, sc, cc, a)) & 2)) { fprintf(stderr, "sm_run: loanfifa test: AGEING NO: %d (free)\n", r); exit(1); }
    (void)c6s; (void)nb;
    free(w2.pl); free(w2.cl); free(w2.c6); free(tab);
    fprintf(stderr, "sm_run: loanfifa test: R2 pair at any age (red: per-season key), R3 club-trained 2/3 seasons + over-21 +"
            " a move restarts since, R3 age by the parent's season end (red: age at the deal) + AGEING NO: ok\n");
    exit(0);
}
#else                                           /* (blobhost: sm_run.c without SM_CHECKS, no sm_loan_caps) */
static void loanfifa_test(SmWorld *w, SwcArena *a)
{
    (void)w; (void)a;
    fprintf(stderr, "sm_run: loanfifa test needs an SM_CHECKS build (market.mk)\n");
    exit(1);
}
#endif

/* SM_RUN_HLOAN_TEST=1 (5.0 S5a, MC 152: the human borrows - sm_loan, ABI 15; RIGHT, ABI 16, MC 187; bonuses, ABI 17,
   MC 191: part (2a) - sm_bonus_worth's 8 refusals, the STAY_UP / TOP / GOALS values against the formulas, a goalkeeper's
   GOALS worth 0, 1 under the minimum fee with a worthless bonus 4 / a bad one SM_E_ARG, then x1's STRAIGHT deal made 1
   under the minimum with a STAY UP bonus; red twin SM_RED_BWORTH (worth 0) FAILs). On the first
   native season end's world: a human club h of that end's countries and four CPU lenders' players the quote lends
   (answer 0).
   (1) refusals, nothing changed (hashes, nln): SM_E_ARG for RIGHT with a cond / an arg, kind 3, a STRAIGHT with a
       price / cond, OBLIG_COND with cond NONE / PLACE arg 0 / STAY_UP arg 1, a negative fee, `to` not human; 3 a free agent / a human's player /
       the wrong from_seen; 1 the lender's best player (its XI); 2 the caps (3 live loans of the pair; 6 over-21s out
       of the lender; 6 into h); 4 a fee or a buy price under the quote's minima. The quote: min[1] a multiple of 4.
   (2) the deals: x1 STRAIGHT at the minimum fee, x2 OBLIG_COND PLACE 63 at the minimum price: they join h, on loan,
       records SM_LK_HUMAN | SM_LK_ARMED, the fees paid, the lenders' sold_starters unchanged; x1 asked again -> 3;
       sm_note_move of x1 (sold, released) SM_E_STATE, nothing changed (red twin SM_RED_HLGUARD: no guard -> FAIL).
   (2b) RIGHT (ABI 16): x3, x4 at the minimum price (a price 4 under: 4); records RIGHT | HUMAN | ARMED, cond 0;
       sm_loan_right refusals (SM_E_ARG, the table unchanged): yes 2, x1's STRAIGHT, x2's OBLIG_COND, a player with
       no loan, a CPU deal's RIGHT record; then x3 yes, x4 yes then no: cond bits 1 / 0 (red twin SM_RED_HRIGHT: the
       choice not stored -> FAIL). h's cash set to x2's + x3's prices - 4: the CPU rule (cash >= price) would not buy x3.
   (3) the season end: x1 SM_K_LOAN_END back to his lender, x2 SM_K_LOAN_BUY (h pays the price, its place < 63), x3
       SM_K_LOAN_BUY SM_R_RIGHT at its price (the human's yes; red twin SM_RED_HRSETTLE: the CPU rule for a human RIGHT
       -> FAIL), x4 SM_K_LOAN_END back to his lender (the human's no); no record left. */
static void hloan_test(SmWorld *w, SwcArena *a, const Ev *e)
{
    static SmMoves mv;
    static SmLoan tab[64];
    uint32_t i, j, h = 0xFFFFFFFFu, x[4] = { 0, 0, 0, 0 }, nx = 0, hp, hc, hp2, hc2, nb = 0, ne = 0;
    int32_t mn[2], q1[2], q2[2], q3[2], q4[2], hcash, c1, c2;
    (void)hp2;
    uint8_t ss1, ss2;
    uint16_t fs;
    uint32_t pid0, pid1;
    int r;
    SmPlayer *p;
    mv.max = 1u << 16; mv.m = malloc(mv.max * sizeof *mv.m); mv.n = 0;
    if (!mv.m) die("memory");
    w->loans = 1, w->ln = tab, w->nln = 0, w->ln_cap = 64, w->ln_full = 0, w->human2 = 0;
    for (i = 0; i < w->nc && nx < 4; i++) {      /* (h: the first of the end's countries four lenders lend to) */
        const SmClub *c = &w->cl[i];
        if (c->lcountry >= w->nco || !(e->cset[c->lcountry >> 3] >> (c->lcountry & 7u) & 1u)) continue;
        w->human = i + 1u, nx = 0;
        for (j = 0; j < w->np && nx < 4; j++) {
            uint32_t k, same = 0;
            p = &w->pl[j];
            for (k = 0; k < nx; k++) same |= p->club == w->pl[x[k]].club;
            if (p->club < 0 || (uint32_t)p->club == i || same) continue;
            if (sm_loan(w, p->pid, i, p->club, SM_LOAN_STRAIGHT, 0, 0, 0, 0, mn, 0, 0) == 0) x[nx++] = j;
        }
        h = i;
    }
    if (nx < 4) die("hloan test: no human club with four lenders");
    {   /* (1) */
        uint32_t pid = w->pl[x[0]].pid, fa = 0xFFFFFFFFu, hm = w->cl[h].players[0], best = 0, k;
        int32_t s1 = w->pl[x[0]].club;
        const SmClub *sc = &w->cl[s1];
        struct { uint32_t to, kind, cond, arg; int32_t fee, price; const char *what; } bad[] = {
            { h, SM_LOAN_RIGHT, SM_LC_STAY_UP, 0, 0, 4, "RIGHT + cond" }, { h, SM_LOAN_RIGHT, 0, 1, 0, 4, "RIGHT + arg" },
            { h, 3, 0, 0, 0, 4, "kind 3" }, { h, 0, 0, 0, 0, 4, "STRAIGHT + price" },
            { h, 0, SM_LC_STAY_UP, 0, 0, 0, "STRAIGHT + cond" }, { h, 1, SM_LC_NONE, 0, 0, 4, "OBLIG_COND cond NONE" },
            { h, 1, SM_LC_PLACE, 0, 0, 4, "PLACE arg 0" }, { h, 1, SM_LC_STAY_UP, 1, 0, 4, "STAY_UP arg 1" },
            { h, 0, 0, 0, -1, 0, "fee -1" }, { (uint32_t)w->pl[x[1]].club, 0, 0, 0, 0, 0, "to not human" } };
        sm_hash(w, &hp, &hc);
        for (i = 0; i < sizeof bad / sizeof bad[0]; i++)
            if ((r = sm_loan(w, pid, bad[i].to, s1, bad[i].kind, bad[i].cond, bad[i].arg, bad[i].fee, bad[i].price, 0, 0, 0))
                != SM_E_ARG) { fprintf(stderr, "sm_run: hloan test: %s: %d (SM_E_ARG)\n", bad[i].what, r); exit(1); }
        for (j = 0; j < w->np && fa == 0xFFFFFFFFu; j++) if (w->pl[j].club == SM_FA) fa = j;
        if (fa != 0xFFFFFFFFu && (r = sm_loan(w, w->pl[fa].pid, h, SM_FA, 0, 0, 0, 0, 0, mn, 0, 0)) != 3)
            { fprintf(stderr, "sm_run: hloan test: a free agent: %d (3)\n", r); exit(1); }
        if ((r = sm_loan(w, w->pl[hm].pid, h, (int32_t)h, 0, 0, 0, 0, 0, mn, 0, 0)) != 3)
            { fprintf(stderr, "sm_run: hloan test: the human's own player: %d (3)\n", r); exit(1); }
        if ((r = sm_loan(w, pid, h, w->pl[x[1]].club, 0, 0, 0, 0, 0, mn, 0, 0)) != 3)
            { fprintf(stderr, "sm_run: hloan test: the wrong from_seen: %d (3)\n", r); exit(1); }
        for (k = 1; k < sc->n; k++) if (w->pl[sc->players[k]].q > w->pl[sc->players[best]].q) best = k;
        if ((r = sm_loan(w, w->pl[sc->players[best]].pid, h, s1, 0, 0, 0, 0, 0, mn, 0, 0)) != 1)
            { fprintf(stderr, "sm_run: hloan test: the lender's best player: %d (1)\n", r); exit(1); }
        for (k = 0; k < 3; k++) sm_loan_pack(&tab[w->nln++], 900000u + k, (uint32_t)s1, h, SM_LK_ARMED | SM_LK_YOUNG, 0, 0, 0, 0);
        if ((r = sm_loan(w, pid, h, s1, 0, 0, 0, 0, 0, mn, 0, 0)) != 2) { fprintf(stderr, "sm_run: hloan test: the pair's 3: %d (2)\n", r); exit(1); }
        w->nln = 0;
        for (k = 0; k < 2 * SM_LOAN_OUT_MAX; k++)  /* (6 over-21s out of s1, then 6 into h, to / from other clubs) */
            sm_loan_pack(&tab[w->nln++], 900100u + k, k < SM_LOAN_OUT_MAX ? (uint32_t)s1 : 1000u + k,
                         k < SM_LOAN_OUT_MAX ? 1000u + k : h, SM_LK_ARMED, 0, 0, 0, 0);
        fs = w->pl[x[0]].fa_since;
        w->pl[x[0]].fa_since = (uint16_t)w->season;   /* (not club-trained: inside the caps) */
        if ((r = sm_loan(w, pid, h, s1, 0, 0, 0, 0, 0, mn, 0, 0)) != 2) { fprintf(stderr, "sm_run: hloan test: 6 out + 6 in: %d (2)\n", r); exit(1); }
        tab[0] = tab[--w->nln];                  /* (5 out, 6 in) */
        if ((r = sm_loan(w, pid, h, s1, 0, 0, 0, 0, 0, mn, 0, 0)) != 2) { fprintf(stderr, "sm_run: hloan test: 6 into h: %d (2)\n", r); exit(1); }
        w->nln = 0;
        w->pl[x[0]].fa_since = fs;
        sm_hash(w, &hp2, &hc2);
        if (hp2 != hp || hc2 != hc) die("hloan test: a refusal changed the world");
    }
    {   /* (2) */
        SmClub *c, *s1 = &w->cl[w->pl[x[0]].club], *s2 = &w->cl[w->pl[x[1]].club];
        int32_t f1 = w->pl[x[0]].club, f2 = w->pl[x[1]].club;
        check(sm_loan(w, w->pl[x[0]].pid, h, f1, 0, 0, 0, 0, 0, q1, 0, 0), "hloan test: quote 1");
        check(sm_loan(w, w->pl[x[1]].pid, h, f2, 1, SM_LC_PLACE, 63, 0, 0, q2, 0, 0), "hloan test: quote 2");
        if ((q1[1] & 3) || (q2[1] & 3) || q2[1] <= 0) die("hloan test: a buy price not a positive multiple of 4");
        sm_hash(w, &hp, &hc);
        if (q1[0] > 0 && (r = sm_loan(w, w->pl[x[0]].pid, h, f1, 0, 0, 0, q1[0] - 1, 0, 0, 0, 0)) != 4)
            { fprintf(stderr, "sm_run: hloan test: a fee under the minimum: %d (4)\n", r); exit(1); }
        if ((r = sm_loan(w, w->pl[x[1]].pid, h, f2, 1, SM_LC_PLACE, 63, q2[0], q2[1] - 4, 0, 0, 0)) != 4)
            { fprintf(stderr, "sm_run: hloan test: a price under the minimum: %d (4)\n", r); exit(1); }
        sm_hash(w, &hp2, &hc2);
        if (hp2 != hp || hc2 != hc || w->nln) die("hloan test: an under-minimum offer changed the world");
        {   /* (2a) ABI 17 bonuses (MC 191): sm_bonus_worth's refusals and values; a fee 1 under the minimum: 4 with
               a bonus worth 0, 0 (the deal below) with a STAY UP bonus worth >= 1 */
            static const uint8_t eg[SM_ROLES] = SM_BONUS_GOALS;
            uint32_t pid = w->pl[x[0]].pid, gk = 0xFFFFFFFFu, rl, cn;
            int32_t wv, wv2, gd = -1;
            const SmClub *hc0 = &w->cl[h];
            struct { uint32_t pid, to, bonus; int32_t amount; const char *what; } bb[] = {
                { pid, h, 1u << 2, 100, "NONE + arg" }, { pid, h, SM_BC_STAY_UP | 1u << 2, 100, "STAY_UP arg 1" },
                { pid, h, SM_BC_TOP, 100, "TOP arg 0" }, { pid, h, SM_BC_GOALS, 100, "GOALS arg 0" },
                { pid, h, 256u | SM_BC_TOP, 100, "bonus > 255" }, { pid, h, SM_BC_STAY_UP, -1, "amount -1" },
                { pid, w->nc, SM_BC_STAY_UP, 100, "to past nc" }, { 0xFFFFFFu, h, SM_BC_STAY_UP, 100, "no such pid" } };
            if (q1[0] <= 0) die("hloan test: x1's minimum fee 0 (the bonus case needs one)");
            for (i = 0; i < sizeof bb / sizeof bb[0]; i++) {
                wv = 12345;
                if ((r = sm_bonus_worth(w, bb[i].pid, bb[i].to, bb[i].bonus, bb[i].amount, &wv)) != SM_E_ARG || wv != 12345)
                    { fprintf(stderr, "sm_run: hloan test: sm_bonus_worth %s: %d (SM_E_ARG)\n", bb[i].what, r); exit(1); }
            }
            if (hc0->lcountry < w->nco && hc0->div >= 0) gd = (int32_t)w->co[hc0->lcountry].d0 + hc0->div;
            if (gd < 0) die("hloan test: the human club has no division");
            rl = w->dv[gd].relegated, cn = w->dv[gd].count;
            check(sm_bonus_worth(w, pid, h, SM_BC_STAY_UP, 1024, &wv), "hloan test: worth STAY_UP");
            if (wv != (int32_t)((1024u * (256u - 256u * rl / cn)) >> 8)) die("hloan test: worth STAY_UP != 1024 x (1 - rel / n)");
            check(sm_bonus_worth(w, pid, h, SM_BC_TOP | SM_LN_ARG_MAX << 2, 1024, &wv), "hloan test: worth TOP 63");
            check(sm_bonus_worth(w, pid, h, SM_BC_TOP | 1u << 2, 1024, &wv2), "hloan test: worth TOP 1");
            if ((cn <= SM_LN_ARG_MAX && wv != 1024) || wv2 != (int32_t)(1024u * (256u / cn) >> 8) || wv2 > wv)
                die("hloan test: worth TOP n");
            check(sm_bonus_worth(w, pid, h, SM_BC_GOALS | 1u << 2, 1024, &wv), "hloan test: worth GOALS 1");
            check(sm_bonus_worth(w, pid, h, SM_BC_GOALS | 20u << 2, 1024, &wv2), "hloan test: worth GOALS 20");
            if (wv != (int32_t)(1024u * (256u * eg[w->pl[x[0]].role] / (eg[w->pl[x[0]].role] + 1u)) >> 8) || wv2 > wv)
                die("hloan test: worth GOALS n");
            for (j = 0; j < w->np && gk == 0xFFFFFFFFu; j++) if (w->pl[j].role == SM_G && w->pl[j].club >= 0) gk = j;
            if (gk == 0xFFFFFFFFu) die("hloan test: no goalkeeper");
            check(sm_bonus_worth(w, w->pl[gk].pid, h, SM_BC_GOALS | 1u << 2, 1000000, &wv), "hloan test: worth GOALS GK");
            if (wv) die("hloan test: a goalkeeper's GOALS bonus worth something");
            sm_hash(w, &hp, &hc);
            if ((r = sm_loan(w, pid, h, f1, 0, 0, 0, q1[0] - 1, 0, 0, SM_BC_STAY_UP, 0)) != 4
                || (r = sm_loan(w, pid, h, f1, 0, 0, 0, q1[0] - 1, 0, 0, SM_BC_TOP, 1000)) != SM_E_ARG)
                { fprintf(stderr, "sm_run: hloan test: a fee 1 under, a worthless / bad bonus: %d (4, SM_E_ARG)\n", r); exit(1); }
            sm_hash(w, &hp2, &hc2);
            if (hp2 != hp || hc2 != hc || w->nln) die("hloan test: a refused bonus offer changed the world");
        }
        c = &w->cl[h];
        hcash = c->cash, c1 = s1->cash, c2 = s2->cash, ss1 = s1->sold_starters, ss2 = s2->sold_starters;
        nb = c->arrivals;
        check(sm_loan(w, w->pl[x[0]].pid, h, f1, 0, 0, 0, q1[0] - 1, 0, 0, SM_BC_STAY_UP, 4 * q1[0] + 1024),
              "hloan test: the STRAIGHT deal (a fee 1 under + a STAY UP bonus)");
        check(sm_loan(w, w->pl[x[1]].pid, h, f2, 1, SM_LC_PLACE, 63, q2[0], q2[1], 0, 0, 0), "hloan test: the OBLIG_COND deal");
        if (w->nln != 2 || w->pl[x[0]].club != (int16_t)h || w->pl[x[1]].club != (int16_t)h
            || w->pl[x[0]].fa_since != SM_FA_LOAN || w->pl[x[1]].fa_since != SM_FA_LOAN
            || (tab[0].kind & (SM_LK_HUMAN | SM_LK_ARMED | SM_LK_KIND)) != (SM_LK_HUMAN | SM_LK_ARMED)
            || (tab[1].kind & (SM_LK_HUMAN | SM_LK_ARMED | SM_LK_KIND)) != (SM_LK_HUMAN | SM_LK_ARMED | SM_LOAN_OBLIG_COND)
            || SM_LN_COND(&tab[1]) != SM_LC_PLACE || SM_LN_ARG(&tab[1]) != 63 || SM_LN_PRICE(&tab[1]) != q2[1]
            || tab[0].parent != (uint16_t)f1 || tab[1].borrower != (uint16_t)h)
            die("hloan test: the deals' records / clubs");
        if (c->cash != hcash - (q1[0] - 1) - q2[0] || s1->cash != c1 + q1[0] - 1 || s2->cash != c2 + q2[0]
            || s1->sold_starters != ss1 || s2->sold_starters != ss2 || c->arrivals != nb + 2u)
            die("hloan test: the deals' money / counters");
        if ((r = sm_loan(w, w->pl[x[0]].pid, h, (int32_t)h, 0, 0, 0, 0, 0, mn, 0, 0)) != 3)
            { fprintf(stderr, "sm_run: hloan test: on loan, asked again: %d (3)\n", r); exit(1); }
        sm_hash(w, &hp, &hc);
        if ((r = sm_note_move(w, w->pl[x[0]].pid, f2, 1000, (int32_t)h, 0)) != SM_E_STATE
            || (r = sm_note_move(w, w->pl[x[0]].pid, SM_FA, 0, (int32_t)h, 0)) != SM_E_STATE)
            { fprintf(stderr, "sm_run: hloan test: sm_note_move of a human loan: %d (SM_E_STATE)\n", r); exit(1); }
        sm_hash(w, &hp2, &hc2);
        if (hp2 != hp || hc2 != hc || w->nln != 2) die("hloan test: a refused move changed the world");
    }
    {   /* (2b) RIGHT, ABI 16 */
        int32_t f3 = w->pl[x[2]].club, f4 = w->pl[x[3]].club;
        SmLoan keep[4];
        check(sm_loan(w, w->pl[x[2]].pid, h, f3, SM_LOAN_RIGHT, 0, 0, 0, 0, q3, 0, 0), "hloan test: quote 3");
        check(sm_loan(w, w->pl[x[3]].pid, h, f4, SM_LOAN_RIGHT, 0, 0, 0, 0, q4, 0, 0), "hloan test: quote 4");
        if ((q3[1] & 3) || (q4[1] & 3) || q3[1] <= 0 || q4[1] <= 0) die("hloan test: a RIGHT price not a positive multiple of 4");
        if ((r = sm_loan(w, w->pl[x[2]].pid, h, f3, SM_LOAN_RIGHT, 0, 0, q3[0], q3[1] - 4, 0, 0, 0)) != 4)
            { fprintf(stderr, "sm_run: hloan test: a RIGHT price under the minimum: %d (4)\n", r); exit(1); }
        if (w->nln != 2) die("hloan test: an under-minimum RIGHT made a record");
        check(sm_loan(w, w->pl[x[2]].pid, h, f3, SM_LOAN_RIGHT, 0, 0, q3[0], q3[1], 0, 0, 0), "hloan test: the RIGHT deal 3");
        check(sm_loan(w, w->pl[x[3]].pid, h, f4, SM_LOAN_RIGHT, 0, 0, q4[0], q4[1], 0, 0, 0), "hloan test: the RIGHT deal 4");
        for (i = 2; i < 4; i++)
            if (w->nln != 4 || w->pl[x[i]].club != (int16_t)h || w->pl[x[i]].fa_since != SM_FA_LOAN
                || (tab[i].kind & (SM_LK_HUMAN | SM_LK_ARMED | SM_LK_KIND)) != (SM_LK_HUMAN | SM_LK_ARMED | SM_LOAN_RIGHT)
                || SM_LN_COND(&tab[i]) || SM_LN_ARG(&tab[i]) || SM_LN_PRICE(&tab[i]) != (i == 2 ? q3[1] : q4[1])
                || SM_LN_PID(&tab[i]) != w->pl[x[i]].pid)
                die("hloan test: the RIGHT deals' records / clubs");
        sm_loan_pack(&tab[w->nln++], 900200u, (uint32_t)f3, (uint32_t)f4, SM_LOAN_RIGHT | SM_LK_ARMED, 0, 0, 0, 400);
        memcpy(keep, tab, sizeof keep);
        {
            struct { uint32_t pid, yes; const char *what; } bad[] = {
                { w->pl[x[2]].pid, 2, "yes 2" }, { w->pl[x[0]].pid, 1, "a STRAIGHT loan" },
                { w->pl[x[1]].pid, 1, "an OBLIG_COND loan" }, { w->pl[w->cl[h].players[0]].pid, 1, "no loan" },
                { 900200u, 1, "a CPU deal's RIGHT" } };
            for (i = 0; i < sizeof bad / sizeof bad[0]; i++)
                if ((r = sm_loan_right(w, bad[i].pid, bad[i].yes)) != SM_E_ARG)
                    { fprintf(stderr, "sm_run: hloan test: sm_loan_right %s: %d (SM_E_ARG)\n", bad[i].what, r); exit(1); }
        }
        if (memcmp(keep, tab, sizeof keep) || w->nln != 5) die("hloan test: a refused sm_loan_right changed the table");
        w->nln--;                                /* (the CPU record out again) */
        check(sm_loan_right(w, w->pl[x[2]].pid, 1), "hloan test: RIGHT 3 yes");
        check(sm_loan_right(w, w->pl[x[3]].pid, 1), "hloan test: RIGHT 4 yes");
        check(sm_loan_right(w, w->pl[x[3]].pid, 0), "hloan test: RIGHT 4 no");
        if (SM_LN_COND(&tab[2]) != 1u || SM_LN_COND(&tab[3]) != 0u || SM_LN_PRICE(&tab[2]) != q3[1])
            { fprintf(stderr, "sm_run: hloan test: the RIGHT choices not stored: cond %u %u (1 0)\n", SM_LN_COND(&tab[2]),
                      SM_LN_COND(&tab[3])); exit(1); }
        w->cl[h].cash = SM_LN_PRICE(&tab[1]) + q3[1] - 4;   /* (the CPU rule would not buy x3: cash < price at its turn) */
    }
    {   /* (3) */
        int32_t f1 = tab[0].parent, pr = SM_LN_PRICE(&tab[1]), f4 = tab[3].parent, pr3 = SM_LN_PRICE(&tab[2]);
        uint32_t m0 = mv.n, k0 = 0xFFFFFFFFu, k1 = 0xFFFFFFFFu, k2 = 0xFFFFFFFFu, k3 = 0xFFFFFFFFu, gone = 0, gone2 = 0,
                 gone4 = 0, nr = 0, ne4 = 0, pid2, pid3;
        nb = 0;
        pid0 = w->pl[x[0]].pid, pid1 = w->pl[x[1]].pid, pid2 = w->pl[x[2]].pid, pid3 = w->pl[x[3]].pid;
        e_cs = e->season, e_native = e->kind;
        memcpy(e_cset, e->cset, sizeof e_cset);
        check(sm_season_end(w, e->t, e->nt, e_cset, e_cs, e_native, 0, &mv, a), "hloan test: the season end");
        for (i = m0; i < mv.n; i++) {
            const SmMove *m = &mv.m[i];
            ne += m->kind == SM_K_LOAN_END && m->pid == pid0 && m->from == (int16_t)h && m->to == f1;
            nb += m->kind == SM_K_LOAN_BUY && m->pid == pid1 && m->to == (int16_t)h && m->price == pr;
            gone += nb && m->kind != SM_K_LOAN_BUY && m->pid == pid1 && m->from == (int16_t)h;   /* (bought, then retired
                                                    / released by the same end: from h) */
            nr += m->kind == SM_K_LOAN_BUY && m->reason == SM_R_RIGHT && m->pid == pid2 && m->to == (int16_t)h && m->price == pr3;
            gone2 += nr && m->kind != SM_K_LOAN_BUY && m->pid == pid2 && m->from == (int16_t)h;
            ne4 += m->kind == SM_K_LOAN_END && m->pid == pid3 && m->from == (int16_t)h && m->to == f4;
            gone4 += ne4 && m->kind != SM_K_LOAN_END && m->pid == pid3 && m->from == f4;   /* (back, then released by
                                                    his full lender in the same end) */
            if (m->pid == pid3 && m->kind == SM_K_LOAN_BUY) ne4 = 99;
        }
        for (i = 0; i < w->np; i++) {
            if (w->pl[i].pid == pid0) k0 = i;
            if (w->pl[i].pid == pid1) k1 = i;
            if (w->pl[i].pid == pid2) k2 = i;
            if (w->pl[i].pid == pid3) k3 = i;
        }
        if (nr != 1 || ne4 != 1 || k2 == 0xFFFFFFFFu || k3 == 0xFFFFFFFFu || w->pl[k3].club != (gone4 ? w->pl[k3].club : f4)
            || w->pl[k2].club != (gone2 ? w->pl[k2].club : (int16_t)h) || w->pl[k2].fa_since == SM_FA_LOAN
            || w->pl[k3].fa_since == SM_FA_LOAN) {
            fprintf(stderr, "sm_run: hloan test: the RIGHT season end: %u LOAN_BUY RIGHT (yes), %u LOAN_END (no); clubs %d %d"
                    " (%u %d)\n", nr, ne4, k2 < w->np ? w->pl[k2].club : -9, k3 < w->np ? w->pl[k3].club : -9, h, f4);
            exit(1);
        }
        if (ne != 1 || nb != 1 || k0 == 0xFFFFFFFFu || k1 == 0xFFFFFFFFu || w->pl[k0].club != f1
            || w->pl[k1].club != (gone ? w->pl[k1].club : (int16_t)h) || w->pl[k0].fa_since == SM_FA_LOAN || w->pl[k1].fa_since == SM_FA_LOAN
            || w->nln) {
            fprintf(stderr, "sm_run: hloan test: the season end: %u LOAN_END, %u LOAN_BUY, nln %u; clubs %d %d (%d %u)\n", ne, nb,
                    w->nln, k0 < w->np ? w->pl[k0].club : -9, k1 < w->np ? w->pl[k1].club : -9, f1, h);
            exit(1);
        }
        if (w->pl[k1].fa_since == SM_FA_LOAN && w->pl[k1].club >= 0) {
            fprintf(stderr, "sm_run: hloan test: bought but still marked on loan\n");
            exit(1);
        }
    }
    fprintf(stderr, "sm_run: hloan test: human club %u; refusals ARG x10 / 3 x3 / 1 / 2 x3 / 4 x3 unchanged; bonus worth"
            " ARG x8, STAY_UP / TOP / GOALS values, GK 0, 4 + ARG with a bonus; STAY UP bonus deal 1 under the minimum fee"
            " %d + OBLIG_COND PLACE 63 fee %d price %d + RIGHT x2 prices %d %d: records HUMAN | ARMED, money, no"
            " sold_starters; sm_note_move refused; sm_loan_right ARG x5 unchanged, yes / no stored; the season end:"
            " LOAN_END x2 + LOAN_BUY + LOAN_BUY RIGHT (cash short of the CPU rule): ok\n", h, q1[0], q2[0], q2[1], q3[1], q4[1]);
    exit(0);
}

/* SM_RUN_LOANREC_TEST=1 (loans 2b, MC 24/11 (b) + (c)): the 12-B loan record and the table.
   (1) sm_loan_pack at each limit value (pid SM_LN_PID_MAX, arg SM_LN_ARG_MAX, price SM_LN_P4_MAX << 2, apps 255) packs
       and reads back; one past it (and a price not a multiple of 4) is SM_E_ARG with the record untouched.
   (2) a full table: loans on, ln_cap 2 with a canary record behind it; a summer window makes no third loan, ln_full
       counts the refusals, the canary is intact. Red twin: sm_run built with -DSM_RED_LNROOM (no cap check) FAILs.
   (3) the open instance's VOID tombstones are live state: a group's instance, lender s with SM_LOAN_LEND_WIN - 1
       VOID records to c (both in the group) may lend (sm_loan_lend_open 1), one more -> 0; NAME.MKT saved there and
       read back (mkt_rt): still 0, the records all there. Red twin SM_RUN_LNTOMB_RED=1: the file without the
       tombstones (what a writer dropping them writes) -> the reloaded answer 1 -> FAIL. */
static void loanrec_test(SmWorld *w, SwcArena *a)
{
    static SmMoves mv;
    SmLoan l, z;
    uint8_t cs[SM_MKT_NCO / 8] = { 1 };          /* (the group: home 0) */
    uint32_t i, sc = 0xFFFFFFFFu, cc = 0xFFFFFFFFu, ws, nfull, n0;
    SmWorld w2;
    SmLoan *tab;
    int r;
    /* (1) the writer's limits */
    memset(&z, 0x5A, sizeof z);
    l = z;
    if (sm_loan_pack(&l, SM_LN_PID_MAX, 0xFFFF, 1, 255, 3, SM_LN_ARG_MAX, 255, (int32_t)(SM_LN_P4_MAX << 2))
        || SM_LN_PID(&l) != SM_LN_PID_MAX || SM_LN_APPS(&l) != 255 || l.parent != 0xFFFF || l.borrower != 1
        || l.kind != 255 || SM_LN_COND(&l) != 3 || SM_LN_ARG(&l) != SM_LN_ARG_MAX
        || SM_LN_PRICE(&l) != (int32_t)(SM_LN_P4_MAX << 2))
        die("loanrec test: the limit values do not pack / read back");
    {
        struct { uint32_t pid, arg, apps; int32_t price; const char *what; } bad[] = {
            { SM_LN_PID_MAX + 1u, 0, 0, 0, "pid SM_LN_PID_MAX + 1" }, { 1, SM_LN_ARG_MAX + 1u, 0, 0, "arg 64" },
            { 1, 0, 256, 0, "apps 256" }, { 1, 0, 0, (int32_t)((SM_LN_P4_MAX + 1u) << 2), "price (65535 + 1) << 2" },
            { 1, 0, 0, 6, "price 6 (not a multiple of 4)" }, { 1, 0, 0, -4, "price -4" } };
        for (i = 0; i < sizeof bad / sizeof bad[0]; i++) {
            l = z;
            if (sm_loan_pack(&l, bad[i].pid, 0, 1, 0, 0, bad[i].arg, bad[i].apps, bad[i].price) != SM_E_ARG
                || memcmp(&l, &z, sizeof l)) {
                fprintf(stderr, "sm_run: loanrec test: %s packed (or the record touched)\n", bad[i].what);
                exit(1);
            }
        }
    }
    /* (2) a full table */
    mv.max = 1u << 16; mv.m = malloc(mv.max * sizeof *mv.m); mv.n = 0;
    tab = malloc(sizeof(SmLoan) * 3u);
    if (!mv.m || !tab) die("memory");
    w2 = *w;
    if (!(w2.pl = malloc(sizeof(SmPlayer) * w->cap)) || !(w2.cl = malloc(sizeof(SmClub) * w->nc))) die("memory");
    memcpy(w2.pl, w->pl, sizeof(SmPlayer) * w->cap);
    memcpy(w2.cl, w->cl, sizeof(SmClub) * w->nc);
    w2.lst = 0, w2.lst_np = 0;                   /* (its own lists: rebuilt in the arena) */
    w2.loans = 1, w2.ln = tab, w2.nln = 0, w2.ln_cap = 2, w2.ln_full = 0;
    memset(&tab[2], 0xA5, sizeof tab[2]);
    {
        uint32_t mark = a->used;
        check(sm_window(&w2, SM_K_SUMMER, 2u * w2.season, &mv, a), "loanrec test: the full table's window");
        swc_reset(a, mark);
    }
    for (i = 0; i < sizeof tab[2]; i++) if (((uint8_t *)&tab[2])[i] != 0xA5) die("loanrec test: past ln_cap (the canary)");
    if (w2.nln != 2 || !w2.ln_full) {
        fprintf(stderr, "sm_run: loanrec test: full table: nln %u (cap 2), ln_full %u\n", w2.nln, w2.ln_full);
        exit(1);
    }
    nfull = w2.ln_full;
    /* (2b) deviation 3 (MC 24/11): the window's VOID tombstones count toward the cap until compacted - the instance's
       close drops them: a table full of them (cap 2) makes no loan in that window, and is empty after its close */
    free(w2.pl); free(w2.cl);
    w2 = *w;
    if (!(w2.pl = malloc(sizeof(SmPlayer) * w->cap)) || !(w2.cl = malloc(sizeof(SmClub) * w->nc))) die("memory");
    memcpy(w2.pl, w->pl, sizeof(SmPlayer) * w->cap);
    memcpy(w2.cl, w->cl, sizeof(SmClub) * w->nc);
    w2.lst = 0, w2.lst_np = 0;
    w2.loans = 1, w2.ln = tab, w2.nln = 2, w2.ln_cap = 2, w2.ln_full = 0;
    ws = ((2u * w2.season) >> 1) & 3u;
    if (sm_loan_pack(&tab[0], 1, 0, 1, SM_LOAN_STRAIGHT | ws << 2 | SM_LK_VOID, 0, 0, 0, 0)
        || sm_loan_pack(&tab[1], 2, 1, 0, SM_LOAN_STRAIGHT | ws << 2 | SM_LK_VOID, 0, 0, 0, 0))
        die("loanrec test: the tombstones");
    memset(&tab[2], 0xA5, sizeof tab[2]);
    mv.n = 0;
    {
        uint32_t mark = a->used;
        check(sm_window(&w2, SM_K_SUMMER, 2u * w2.season, &mv, a), "loanrec test: the tombstones' window");
        swc_reset(a, mark);
    }
    for (i = 0; i < sizeof tab[2]; i++) if (((uint8_t *)&tab[2])[i] != 0xA5) die("loanrec test: tombstones: past ln_cap");
    for (i = 0; i < mv.n; i++) if (mv.m[i].kind == SM_K_LOAN) die("loanrec test: a loan made into a table full of tombstones");
    if (w2.nln != 0 || !w2.ln_full) {
        fprintf(stderr, "sm_run: loanrec test: a full table of tombstones: nln %u after the close (0 wanted), ln_full %u\n",
                w2.nln, w2.ln_full);
        exit(1);
    }
    free(w2.pl); free(w2.cl); free(tab);
    mv.n = 0;
    /* (3) the open instance's tombstones through NAME.MKT */
    if (!(wk_order = malloc(2u * w->nc + 2)) || !(wk_key = malloc(4u * w->nc + 4))) die("memory");
    if (!lg.row && (!(lg.row = calloc(4u * w->nc + 1, 2)) || !(lg.str = calloc(w->nc + 1u, 2)))) die("memory");
    if (!se.smed && !(se.smed = malloc(4u * (w->nkeys ? w->nkeys : 1u)))) die("memory");
    w->loans = 1;
    memset(&wt[0], 0, sizeof wt[0]);
    wt[0].order = wk_order, wt[0].key = wk_key, wt[0].cap = win.cap, wt[0].need = win.need;
    check(sm_window_begin(w, &wt[0], 0, 2u * w->season, cs, 0, a), "loanrec test: the group's begin");
    wt_n = 1;
    for (i = 0; i < w->nc && cc == 0xFFFFFFFFu; i++) {
        if (w->cl[i].home != 0 || (w->human && i == w->human - 1u) || (w->human2 && i == w->human2 - 1u)) continue;
        if (sc == 0xFFFFFFFFu) sc = i; else cc = i;
    }
    if (cc == 0xFFFFFFFFu) die("loanrec test: no two CPU clubs in the group");
    ws = ((2u * w->season) >> 1) & 3u;
    n0 = w->nln;
    for (i = 0; i < SM_LOAN_LEND_WIN; i++) {
        if (i == SM_LOAN_LEND_WIN - 1u && (r = sm_loan_lend_open(w, &wt[0], sc, a)) != 1) {
            fprintf(stderr, "sm_run: loanrec test: %u tombstones: lend_open %d (1 wanted)\n", i, r);
            exit(1);
        }
        if (w->nln >= w->ln_cap || sm_loan_pack(&w->ln[w->nln], 1u + i, sc, cc, SM_LOAN_STRAIGHT | ws << 2 | SM_LK_VOID, 0, 0,
                                                0, 0))
            die("loanrec test: a tombstone");
        w->nln++;
    }
    if ((r = sm_loan_lend_open(w, &wt[0], sc, a)) != 0) {
        fprintf(stderr, "sm_run: loanrec test: %u tombstones: lend_open %d (0 wanted)\n", SM_LOAN_LEND_WIN, r);
        exit(1);
    }
    if (getenv("SM_RUN_LNTOMB_RED") && *getenv("SM_RUN_LNTOMB_RED") == '1') {
        uint32_t k = 0;                          /* (red twin: the tombstones dropped, as a writer leaving them out) */
        for (i = 0; i < w->nln; i++) if (!(w->ln[i].kind & SM_LK_VOID)) w->ln[k++] = w->ln[i];
        w->nln = k;
    }
    mkt_test = 1;
    mkt_rt(w, a, &mv, 1);                        /* (save, read into a fresh world, the same bytes: it goes on) */
    if ((r = sm_loan_lend_open(w, &wt[0], sc, a)) != 0 || w->nln != n0 + SM_LOAN_LEND_WIN) {
        fprintf(stderr, "sm_run: loanrec test: reloaded: lend_open %d (0 wanted), nln %u (%u wanted)\n", r, w->nln,
                n0 + SM_LOAN_LEND_WIN);
        exit(1);
    }
    {   /* (3b) MC 24/11 (deviation 3): the tombstones go at the instance's CLOSE, not at the roll - the instance spans a
           season end, NAME.MKT saved and read back after the roll: still there, the lender still closed; the close drops
           them all. Red twin SM_RUN_LNROLL_RED=1: the roll's compaction (the VOIDs dropped after the season end) FAILs */
        uint32_t s0 = w->season, mark = a->used;
        check(sm_season_end_begin(w, &se, 0, 0, 0, w->season, 1, 0, a), "loanrec test: the roll's begin");
        while ((r = sm_season_end_step(w, &se, 0, &mv, a)) == SM_MORE) {}
        check(r, "loanrec test: the roll");
        if (w->season != s0 + 1u || w->open != 1 || w->nwin != 1) {
            fprintf(stderr, "sm_run: loanrec test: after the roll: season %u (%u wanted), open %u, nwin %u (1, 1 wanted)\n",
                    w->season, s0 + 1u, w->open, w->nwin);
            exit(1);
        }
        if (getenv("SM_RUN_LNROLL_RED") && *getenv("SM_RUN_LNROLL_RED") == '1') {
            uint32_t k = 0;                      /* (red twin: compacted at the roll) */
            for (i = 0; i < w->nln; i++) if (!(w->ln[i].kind & SM_LK_VOID)) w->ln[k++] = w->ln[i];
            w->nln = k;
        }
        mkt_rt(w, a, &mv, 1);                    /* (save + reload across the roll: the same bytes) */
        if ((r = sm_loan_lend_open(w, &wt[0], sc, a)) != 0 || w->nln != n0 + SM_LOAN_LEND_WIN) {
            fprintf(stderr, "sm_run: loanrec test: after the roll + reload: lend_open %d (0 wanted), nln %u (%u wanted: "
                    "the tombstones kept till the close)\n", r, w->nln, n0 + SM_LOAN_LEND_WIN);
            exit(1);
        }
        check(sm_window_step(w, &wt[0], 0, &mv, a), "loanrec test: the instance's close");
        for (i = 0; i < w->nln; i++)
            if (w->ln[i].kind & SM_LK_VOID) die("loanrec test: a tombstone left after the instance's close");
        if (w->open || w->nwin) {                /* (the close ran the instance's other buyers: their new loans are
                                                    real records, armed; only the VOIDs must be gone) */
            fprintf(stderr, "sm_run: loanrec test: after the close: open %u, nwin %u\n", w->open, w->nwin);
            exit(1);
        }
        wt_n = 0;
        swc_reset(a, mark);
    }
    {   /* deviations 1 + 2 at the season end: cs past SM_SEASON_MAX - 1, a table of more than nc rows: refused, the world
           untouched; the same table of 1 row (control) begins */
        SmSeasonEnd s2;
        SmTable t1;
        uint16_t *rows = calloc(3u * (w->nc + 1u), 2);
        uint32_t hp, hc, hp2, hc2, mark = a->used;
        int e1, e2, e3;
        memset(&s2, 0, sizeof s2);
        if (!rows || !(s2.smed = malloc(4u * (w->nkeys ? w->nkeys : 1u)))) die("memory");
        for (i = 0; i <= w->nc; i++) rows[3 * i] = (uint16_t)(i % w->nc);
        t1.country = 0, t1.local = 0, t1.n = (uint16_t)(w->nc + 1u), t1.rows = rows;
        sm_hash(w, &hp, &hc);
        e1 = sm_season_end_begin(w, &s2, &t1, 1, 0, w->season, 1, 0, a);
        {   /* (the world at SM_SEASON_MAX: cs = its season, refused for the season after it only) */
            uint32_t s0 = w->season;
            w->season = SM_SEASON_MAX;
            e2 = sm_season_end_begin(w, &s2, 0, 0, 0, SM_SEASON_MAX, 1, 0, a);
            if (w->season != SM_SEASON_MAX) die("loanrec test: cs SM_SEASON_MAX changed the season");
            w->season = s0;
        }
        sm_hash(w, &hp2, &hc2);
        if (e1 != SM_E_ARG || e2 != SM_E_ARG || hp != hp2 || hc != hc2 || a->used != mark) {
            fprintf(stderr, "sm_run: loanrec test: a table of nc + 1 rows %d, cs SM_SEASON_MAX %d (SM_E_ARG wanted), or the "
                    "world changed\n", e1, e2);
            exit(1);
        }
        t1.n = 1;
        if ((e3 = sm_season_end_begin(w, &s2, &t1, 1, 0, w->season, 1, 0, a)) != SM_OK) {
            fprintf(stderr, "sm_run: loanrec test: the control (a table of 1 row): %d\n", e3);
            exit(1);
        }
    }
    fprintf(stderr, "sm_run: loanrec test (the 12-B record: the limit values pack and read back, one past each refused "
            "untouched; a full table of 2: no third loan, ln_full %u, the canary intact; a table full of tombstones: no "
            "loan, empty after the instance's close; %u VOID tombstones of the open instance close the lender - %u keep "
            "it open - and stay through NAME.MKT, through a season end + NAME.MKT, gone at the close; season ends past SM_SEASON_MAX / tables of nc + 1 rows refused): ok\n",
            nfull, SM_LOAN_LEND_WIN, SM_LOAN_LEND_WIN - 1u);
    exit(0);
}

/* item 3b (MC 15/11 (b)): a human move (or new player) while the buyer before its boundary is half done is refused
   with SM_E_OPEN and changes nothing; the runner then finishes the buyer (budget nn - kn) and notes it at the
   boundary, so the moves are the buyer-unit run's (the goldens) */
static uint32_t nlnhum;                          /* (human moves of players on loan: deviation 7) */
static uint32_t nhalf, nnmax, nhalftest, nevery10, fuzz, fuzz_rng, nfuzz, refused_at = 0xFFFFFFFFu, nfinish, nrefnoted;
static void half_test(SmWorld *w, const Human *h)
{
    uint32_t hp, hc, hp2, hc2, np = w->np, got = 0;
    int e;
    sm_hash(w, &hp, &hc);
    e = h->isnew ? sm_note_new(w, h->club, (uint16_t)h->nat, (uint16_t)h->born, (uint8_t)h->role, (uint16_t)h->q, &got)
                 : sm_note_move(w, h->pid, h->to, h->price, h->has_from ? h->from_seen : SM_FA, 0);
    sm_hash(w, &hp2, &hc2);
    if (e != SM_E_OPEN || hp != hp2 || hc != hc2 || w->np != np) {
        fprintf(stderr, "sm_run: a host move with a buyer half done: %d (SM_E_OPEN wanted), or the state changed\n", e);
        exit(1);
    }
    nhalftest++;
    refused_at = (uint32_t)(h - hum);            /* (this move must be noted once its buyer is finished) */
}

/* SM_RUN_FUZZ=SEED (MC 15/11 (c)): every window slice a random budget - 1 need .. 4096, or 0 (the rest at once) */
static uint32_t fuzz_budget(void)
{
    uint32_t r;
    fuzz_rng = fuzz_rng * 1103515245u + 12345u;
    r = fuzz_rng >> 8;
    nfuzz++;
    if ((r & 31u) == 0) return 0;
    return 1u + ((r >> 5) % (1u << ((r >> 17) % 13u)));
}

static int sliced(SmWorld *w, int what, uint32_t s, SmMoves *mv, SwcArena *a, int full)
{
    uint32_t wno = 2 * s + (uint32_t)what;
    int e;
    mv->n = 0;
    if (full) full_window(w, mv, a, 1, what, wno, 0);
    if ((e = sm_window_begin(w, &win, what, wno, 0, 0, a))) return e;
    while (ihum < nhum && hum[ihum].wno < wno) ihum++;
    for (;;) {
        uint32_t b = budget;
        while (ihum < nhum && hum[ihum].wno == wno && hum[ihum].at == win.next && w->open == 1) {
            if (refused_at == ihum) { nrefnoted++; refused_at = 0xFFFFFFFFu; }   /* (the refused move, noted now) */
            int32_t fs = hum[ihum].has_from ? hum[ihum].from_seen : w->pl[0].club;
            if (!hum[ihum].has_from) {           /* (5 columns: where he is now - no undo) */
                uint32_t k;
                for (k = 0; k < w->np && w->pl[k].pid != hum[ihum].pid; k++) {}
                if (k < w->np) fs = w->pl[k].club;
            }
            if (hum[ihum].isnew) {
                uint32_t got = 0;
                const Human *n = &hum[ihum];
                if (full_test) {                 /* one record short (cap = np): SM_E_FULL, nothing changed */
                    uint32_t cap = w->cap, hp, hc, hp2, hc2, np = w->np, nx = w->next_pid, cn = w->cl[n->club].n;
                    sm_hash(w, &hp, &hc);
                    w->cap = w->np;
                    e = sm_note_new(w, n->club, (uint16_t)n->nat, (uint16_t)n->born, (uint8_t)n->role, (uint16_t)n->q,
                                    &got);
                    sm_hash(w, &hp2, &hc2);
                    w->cap = cap;
                    if (e != SM_E_FULL || hp2 != hp || hc2 != hc || w->np != np || w->next_pid != nx ||
                        w->cl[n->club].n != cn) {
                        fprintf(stderr, "sm_run: window %u, new player %u at cap: %d (SM_E_FULL wanted), or the state "
                                "changed\n", wno, ihum, e);
                        exit(1);
                    }
                    nfullnew++;
                }
                if ((e = sm_note_new(w, n->club, (uint16_t)n->nat, (uint16_t)n->born, (uint8_t)n->role, (uint16_t)n->q,
                                     &got)) || got != n->pid) {
                    fprintf(stderr, "sm_run: window %u, new player %u: %d, pid %u (oracle %u)\n", wno, ihum, e, got,
                            n->pid);
                    exit(1);
                }
                ihum++; nhuman++; nnew++;
                continue;
            }
            {   /* (loans 2b deviation 7: a human move of a player on loan ends his loan - PROVISIONAL until step 3;
                   the runs that hit it are the ln-human goldens, tests/market/sample/LN-HUMAN) */
                uint32_t k;
                for (k = 0; k < w->np && w->pl[k].pid != hum[ihum].pid; k++) {}
                if (k < w->np && w->pl[k].club >= 0 && w->pl[k].fa_since == SM_FA_LOAN) nlnhum++;
            }
            if ((e = sm_note_move(w, hum[ihum].pid, hum[ihum].to, hum[ihum].price, fs, mv))) {
                uint32_t k;
                for (k = 0; k < w->np && w->pl[k].pid != hum[ihum].pid; k++) {}
                fprintf(stderr, "sm_run: window %u, human move %u: %d (pid %u at club %d, from_seen %d, to %d with %u)\n",
                        wno, ihum, e, hum[ihum].pid, k < w->np ? w->pl[k].club : -9, fs, hum[ihum].to,
                        hum[ihum].to >= 0 ? (unsigned)w->cl[hum[ihum].to].n : 0u);
                exit(1);
            }
            ihum++; nhuman++;
        }
        if (ihum < nhum && hum[ihum].wno == wno) {   /* (to the next human move's buyer boundary: one need, then the
                                                        rest of the buyer - the host's key press, item 3b) */
            if (hum[ihum].at < win.next || hum[ihum].at > win.nbuy) die("human move out of order");
            if (w->open == 3) {
                if (win.next + 1u == hum[ihum].at) half_test(w, &hum[ihum]);
                b = (uint32_t)(win.nn - win.kn);     /* (the key press: finish him, then stop) */
                if (refused_at == ihum) nfinish++;
            } else b = 1;
        } else if (fuzz) b = fuzz_budget();
        if (!b || win.nbuy - win.next < b) {     /* the slice that ends the window: its room */
            if (full) full_window(w, mv, a, 0, what, wno, b);
            win_room = sm_room(w, what);
        }
        nslices++;
        {
            uint32_t n0 = win.next, m0 = mv->n;
            clock_t t0 = clock();
            e = win_step(w, &win, b, mv, a);
            if (prof) fprintf(stderr, "prof w%u buyers %u..%u/%u moves %u %.3f ms\n", wno, n0, win.next, win.nbuy,
                              mv->n - m0, (double)(clock() - t0) * 1000.0 / CLOCKS_PER_SEC);
        }
        if (refused_at == ihum && (w->open != 1 || win.next != hum[ihum].at)) die("the key press did not end at the boundary");
        if (e != SM_MORE) { if (!e && w->open) die("window done, w->open set"); return e; }
        if (w->open == 3) { nhalf++; if (win.nn > nnmax) nnmax = win.nn; }
        if (mkt_test) {
            if (w->open == 3 && win.nn >= 10 && budget == 1 && mkt_every == 1 && win.kn + 1u == win.nn) nevery10++;
            mkt_rt(w, a, mv, 0);
        }
        if (win.next == 1 || win.next == win.nbuy) open_test(w, a);
    }
}

static void step(SmWorld *w, int what, uint32_t s, const SmTable *t, uint32_t nt, SmMoves *mv, SwcArena *a)
{
    static const char *const name[3] = { "summer window", "winter window", "season end" };
    clock_t t0;
    double ms;
    uint32_t room = sm_room(w, what), np0 = w->np;
    nnew = 0;
    if (room > roommax[what == 2]) roommax[what == 2] = room;
    if (what == 2 && se_budget) {                /* in slices */
        t0 = clock();
        check(sliced_se(w, t, nt, mv, a, full_test), name[what]);
        if (full_test) nfull++;
        goto done;
    }
    if (what < 2 && (budget || hum || fuzz)) {   /* in slices */
        t0 = clock();
        check(sliced(w, what, s, mv, a, full_test), name[what]);
        room = win_room;
        if (full_test) nfull++;
        goto done;
    }
    if (full_test && room) {
        uint32_t cap = w->cap, hp, hc, hp2, hc2, np = w->np, season = w->season, used = a->used, nx = w->next_pid;
        uint32_t lnp = w->lst_np;
        int e;
        sm_hash(w, &hp, &hc);
        w->cap = w->np + room - 1;
        e = call(w, what, s, t, nt, mv, a);
        sm_hash(w, &hp2, &hc2);
        if (e != SM_E_FULL || hp2 != hp || hc2 != hc || w->np != np || w->season != season || mv->n || a->used != used ||
            w->next_pid != nx || w->lst_np != lnp) {
            fprintf(stderr, "sm_run: %s, season %u, cap one short: %d (SM_E_FULL wanted), or the state changed\n",
                    name[what], s, e);
            exit(1);
        }
        w->cap = cap;
        nfull++;
    }
    t0 = clock();
    check(call(w, what, s, t, nt, mv, a), name[what]);
done:
    ms = (double)(clock() - t0) * 1000.0 / CLOCKS_PER_SEC;
    if (ms > tmax[what]) tmax[what] = ms;
    if (getenv("SM_RUN_TIMES")) fprintf(stderr, "time %s %u %.1f ms np %u moves %u\n", name[what], s, ms, w->np, mv->n);
    if (w->np - np0 - nnew > room) {             /* sm_room's promise: never more new records than it said (the
                                                    host's own sm_note_new records apart) */
        fprintf(stderr, "sm_run: %s, season %u: %u new records, sm_room said %u\n", name[what], s, w->np - np0 - nnew, room);
        exit(1);
    }
    if (expect && s == dump_s) {
        uint32_t hp, hc;
        static const char *const tag[3] = { "summer", "winter", "season-end" };
        sm_hash(w, &hp, &hc);
        fprintf(expect, "%s %u %08x %08x\n", tag[what], mv->n, hp, hc);
        if (what == 2) {                         /* the league driver on every division, after this season end */
            SmLeague L;
            SmTable *t = calloc(w->ndv ? w->ndv : 1, sizeof *t);
            uint16_t *rows = calloc(3u * w->nc, 2);
            uint32_t nt = 0, i, h = 2166136261u, nm = 0;
            memset(&L, 0, sizeof L);
            L.played = calloc(w->ndv ? w->ndv : 1, 1); L.row = calloc(4u * w->nc, 2); L.str = calloc(w->nc, 2);
            if (!t || !rows || !L.played || !L.row || !L.str) die("memory");
            check(sm_league_begin(w, &L, 0, 0), "sm_league_begin"); check(sm_league_step(w, &L, 0, a), "sm_league_step");
            check(sm_league_begin(w, &L, 1, 0), "sm_league_begin"); check(sm_league_step(w, &L, 0, a), "sm_league_step");
            check(sm_league_tables(w, &L, 0, t, rows, &nt, a), "sm_league_tables");
            for (i = 0; i < nt; i++) { h = swc_fnv1a_more(h, t[i].rows, 6u * t[i].n); nm += (uint32_t)t[i].n * (t[i].n - 1u); }
            fprintf(expect, "league %u %08x %08x\n", nm, h, nt);
            free(t); free(rows); free((void *)L.played); free(L.row); free(L.str);
            fclose(expect); expect = 0;
        }
    }
    if (hum) squads_check(w, name[what], s);
    if (w->np > npmax) npmax = w->np;
    if (what == 2 && !plain) { uint32_t d; keep(w); check(sm_compact(w, &d), "sm_compact"); dropped += d; }
}

/* SM_RUN_LEAGUE="C..." (country indices, or "none"): the league driver plays every division of the other countries
   (sm_league_*: each H event a leg of its countries, each E event their tables: C6 per-country legs), the file's tables give the host's (those
   countries'); the merged tables (global division order) go to sm_season_end and to SM_RUN_TABLES_OUT (SMT2, for
   check.sh to compare with the file: the oracle's SeasonI). SM_RUN_LG_BUDGET=N (default: SM_RUN_BUDGET): the legs
   in slices of N matches;
   between two slices the season end's begin must say SM_E_OPEN. */
static uint8_t *lg_played;
static uint32_t lg_budget, lg_slices, lg_matches;
static SmTable *lg_t, *lg_all;
static uint16_t *lg_rows;
static double lg_ms;
static FILE *lg_out;

static void leg(SmWorld *w, int l, const uint8_t *cset, SwcArena *a)
{
    clock_t t0 = clock();
    int e = sm_league_begin(w, &lg, l, cset);
    check(e, "sm_league_begin");
    do {
        e = sm_league_step(w, &lg, lg_budget, a);
        lg_slices++;
        if (e == SM_MORE) {
            uint32_t hp, hc, hp2, hc2;
            sm_hash(w, &hp, &hc);
            if (sm_season_end_begin(w, &se, 0, 0, 0, w->season, 1, 0, a) != SM_E_OPEN) die("season end begin in a leg: SM_E_OPEN wanted");
            sm_hash(w, &hp2, &hc2);
            if (hp != hp2 || hc != hc2) die("season end begin in a leg changed the state");
            nopen++;
            if (mkt_test) { SmMoves none = { 0, 0, 0 }; mkt_rt(w, a, &none, 0); free(none.m); }
        }
    } while (e == SM_MORE);
    check(e, "sm_league_step");
    lg_ms += 1000.0 * (double)(clock() - t0) / CLOCKS_PER_SEC;
}

static uint32_t lg_tables(SmWorld *w, const uint8_t *cset, const SmTable *ft, uint32_t fn, SwcArena *a)
{   /* the driver's tables + the host's from the file, in global division order (the ending countries') */
    uint32_t nt = 0, i, g, k, na = 0;
    check(sm_league_tables(w, &lg, cset, lg_t, lg_rows, &nt, a), "sm_league_tables");
    for (g = 0; g < w->ndv; g++) {
        const SmDiv *d = &w->dv[g];
        if (!((cset[d->country >> 3] >> (d->country & 7u)) & 1u)) continue;
        if (lg_played[g]) {
            for (i = 0; i < fn; i++) if (ft[i].country == d->country && ft[i].local == d->local) lg_all[na++] = ft[i];
        } else {
            for (k = 0; k < nt; k++) if (lg_t[k].country == d->country && lg_t[k].local == d->local) lg_all[na++] = lg_t[k];
        }
    }
    for (i = 0; i < nt; i++) lg_matches += (uint32_t)lg_t[i].n * (lg_t[i].n - 1u);
    return na;                                   /* (main writes them into SM_RUN_TABLES_OUT's E event) */
}

/* SM_RUN_SKILLS=TMPL (SM_TMPL_SIZE B, the exe's tables) [SM_RUN_SKILLS_OLD=RECS: n x 6 B = pos, skills[4], value]:
   SM_RUN_SKILLS_OUT=FILE:
   writes sm_q_skills' 5 B to FILE for every q 0..SM_Q_MAX16 x pos 0..7 (old = 0), then for every old record x every
   price 0..49 (q = price x 16); then sm_gen_pos for every role x pid 0..63 x cnt (the role's positions 0..2 each,
   the others 0) as 1 B. The Mod compares it with its oracle_i.q_skills / gen_pos (MC 13/11). */
static void skills_dump(const char *tp, const char *op, const char *outp)
{
    FILE *f = outp ? fopen(outp, "wb") : 0;
    unsigned char gb;
    size_t tn, on = 0, i;
    unsigned char *t = slurp(tp, &tn), *o = op && *op ? slurp(op, &on) : 0, r[5];
    uint8_t cnt[8];
    uint32_t q, p, role, pid, c;
    int g;
    if (!f || tn != SM_TMPL_SIZE || on % 6) die("skills: sizes / out");
    for (q = 0; q <= 784; q++)
        for (p = 0; p < 8; p++) {
            if (sm_q_skills((uint16_t)q, (uint8_t)p, t, 0, r)) die("skills: refused");
            fwrite(r, 1, 5, f);
        }
    for (i = 0; i < on; i += 6)
        for (q = 0; q < 50; q++) {
            if (sm_q_skills((uint16_t)(q * 16), o[i], t, o + i + 1, r)) die("skills: refused (old)");
            fwrite(r, 1, 5, f);
        }
    for (role = 0; role < 4; role++)
        for (c = 0; c < 27; c++)
            for (pid = 0; pid < 64; pid++) {
                memset(cnt, 0, sizeof cnt);
                cnt[role == 0 ? 0 : role == 1 ? 1 : role == 2 ? 4 : 7] = (uint8_t)(c % 3);
                if (role == 1 || role == 2) cnt[role == 1 ? 2 : 5] = (uint8_t)(c / 3 % 3), cnt[role == 1 ? 3 : 6] = (uint8_t)(c / 9);
                if ((g = sm_gen_pos((uint8_t)role, pid * 2654435761u, cnt)) < 0) die("gen_pos: refused");
                gb = (unsigned char)g;
                fwrite(&gb, 1, 1, f);
            }
    if (sm_q_skills(785, 1, t, 0, r) != SM_E_ARG || sm_q_skills(0, 8, t, 0, r) != SM_E_ARG
        || sm_q_skills(0, 1, 0, 0, r) != SM_E_ARG || sm_gen_pos(4, 0, cnt) != SM_E_ARG) die("skills: a bad call accepted");
    fclose(f);
    exit(0);
}

static void divs_read(SmWorld *w, uint32_t s, const SmTable *st, uint32_t snt, SwcArena *a)
{
    unsigned se, nc, i;
    int d;
    if (fscanf(divs_f, " E %u %u", &se, &nc) != 2 || se != s || nc != w->nc) die("SM_RUN_DIVS: a line's season / nc");
    for (i = 0; i < nc; i++) {
        if (fscanf(divs_f, "%d", &d) != 1 || d < -1 || d > 0xFFFE) die("SM_RUN_DIVS: a division");
        divs_buf[i] = (uint16_t)d;
        divs_moved += divs_buf[i] != (uint16_t)w->cl[i].div;
    }
    divs_n++;
    e_divs = getenv("SM_RUN_DIVS_RED") && *getenv("SM_RUN_DIVS_RED") == '1' ? 0 : divs_buf;   /* (red twin: the divisions
                                                    read and dropped - the promotions run; dv- must then differ) */
    if (divs_test && divs_n == 1) {             /* the refusals: SM_E_DIVS, the state as it was */
        uint32_t hp, hc, hp2, hc2, k, np = w->np, open = w->open, used = a->used, bad = 0;
        uint16_t keep;
        sm_hash(w, &hp, &hc);
        for (k = 0; k < 2; k++) {
            uint32_t c;
            for (c = 0; c < w->nc && (k ? w->cl[c].lcountry < w->nco : w->cl[c].lcountry >= w->nco); c++) {}
            if (c == w->nc) continue;            /* (k 1: a club with no league - the sample's pool) */
            keep = divs_buf[c];
            divs_buf[c] = k ? 0 : w->co[w->cl[c].lcountry].nd;   /* (a division past the country's / one for a
                                                                       club with no league) */
            if (sm_season_end_begin(w, &se_t, st, snt, e_cset, e_cs, e_native, divs_buf, a) != SM_E_DIVS) bad = 1;
            divs_buf[c] = keep;
            sm_hash(w, &hp2, &hc2);
            if (bad || hp2 != hp || hc2 != hc || w->np != np || w->open != open || a->used != used)
                die("divs test: a refused division changed the state, or was taken");
            divs_tests++;
        }
        if (divs_tests < 2) die("divs test: no club with no league to try");
    }
}

/* SM_RUN_P1=WINH:S (driver 5.0 S2, ABI 14; the Mod's smw.py --weeks CO --p1): the run by sm_week as the exe's W / N
   hooks - every career week T = 96 x s + t (t in [S, S + 96)) to SM_OK, then the native end with the 'E' event's
   tables (and SM_RUN_DIVS's divisions), nothing replayed: the engine's own schedule. Its begins / closes (d->ev) must
   be the file's 'G' / 'X' events in order (kind, g, wno; the 'S' steps are the engine's shares); a close's trace
   line counts the moves since its begin, as the --weeks runs. At every week boundary SmDrv is rebuilt from WINH, S
   and the cursor alone (the exe's load), after the NAME.MKT round trip when SM_RUN_MKT_TEST=1. */
static SmDrv drv;
static unsigned char *p1_winh;
static uint32_t p1_nh, p1_S, p1_calls, p1_g, p1_x, p1_rebuilt;
static int p1_inse;                              /* (the last call ran a season-end slice) */

static int p1_call(SmWorld *w, uint32_t T, int native, const SmTable *t, uint32_t nt, SmMoves *mv, SwcArena *a)
{
    SmMoves sl;
    int nat = drv.nat == 1;
    uint32_t b = nat ? (se_budget ? se_budget : SM_SE_BUDGET) : budget;   /* (sm_week: a season-end slice is always sliced) */
    p1_calls++;
    p1_inse = nat;
    if (!drain) return sm_week(w, &drv, wt, &se, T, native, t, nt, e_divs, b, mv, a);
    drain_in(mv, &sl);
    return drain_out(mv, &sl, nat ? &pk_se : &pk_win, sm_week(w, &drv, wt, &se, T, native, t, nt, e_divs, b, &sl, a));
}

static void p1_run(SmWorld *w, SwcArena *a, SmMoves *mv, Ev *ev, uint32_t nev, uint32_t start, uint32_t seasons,
                   FILE *fm, FILE *ft)
{
    uint32_t s, t, iev = 0, k;
    int r;
    if (!wk_order && !(wk_order = malloc(2u * w->nc + 2))) die("memory");
    if (!wk_key && !(wk_key = malloc(4u * w->nc + 4))) die("memory");
    memset(wt, 0, sizeof wt);
    wt[0].order = wk_order, wt[0].key = wk_key, wt[0].cap = win.cap, wt[0].need = win.need;
    if (getenv("SM_RUN_P1_TEST") && *getenv("SM_RUN_P1_TEST") == '1') {   /* the refusals: SM_E_ARG, nothing changed */
        unsigned char *bad = malloc(4u * p1_nh + 4u);
        SmDrv d0;
        uint32_t hp, hc, hp2, hc2, n = 0, used = a->used;
        if (!bad) die("memory");
        mv->n = 0;
        sm_hash(w, &hp, &hc);
        memcpy(bad, p1_winh, 4u * p1_nh);
        n += sm_drv_plan(&drv, w, p1_winh, p1_nh, 96, 0) == SM_E_ARG;          /* S past 95 */
        n += sm_drv_plan(&drv, w, p1_winh, p1_nh, p1_S, 98) == SM_E_ARG;       /* a cursor past 97 */
        n += sm_drv_plan(&drv, w, p1_winh, p1_nh - 1u, p1_S, 0) == SM_E_ARG;   /* a club's home without WINH bytes */
        bad[0] = SM_WINH_NONE;
        n += sm_drv_plan(&drv, w, bad, p1_nh, p1_S, 0) == SM_E_ARG;            /* half a pair absent */
        bad[0] = 96;
        n += sm_drv_plan(&drv, w, bad, p1_nh, p1_S, 0) == SM_E_ARG;            /* a week past 95 */
        check(sm_drv_plan(&drv, w, p1_winh, p1_nh, p1_S, 0), "sm_drv_plan");
        d0 = drv;
        n += sm_week(w, &drv, wt, &se, 96u * w->season + p1_S - 1u, 0, 0, 0, 0, 0, mv, a) == SM_E_ARG;   /* before the frame */
        n += sm_week(w, &drv, wt, &se, 96u * w->season + p1_S + 96u, 0, 0, 0, 0, 0, mv, a) == SM_E_ARG;  /* past it */
        n += sm_week(w, &drv, wt, 0, 96u * w->season + p1_S, 1, 0, 0, 0, 0, mv, a) == SM_E_ARG;         /* N, no se */
        n += sm_week(w, &drv, wt, &se, 96u * w->season + p1_S, 2, 0, 0, 0, 0, mv, a) == SM_E_ARG;        /* native 2 */
        drv.nat = 2;
        n += sm_week(w, &drv, wt, &se, 96u * w->season + p1_S, 0, 0, 0, 0, 0, mv, a) == SM_E_ARG;        /* W inside N */
        drv.nat = 1;                                                                                      /* (MC 30/11) */
        n += sm_week(w, &drv, wt, &se, 96u * w->season + p1_S, 1, 0, 0, 0, SM_MOVES_MAX - SM_SE_FILL_MAX + 1u, mv, a) == SM_E_ARG;
        n += sm_week(w, &drv, wt, &se, 96u * w->season + p1_S, 1, 0, 0, 0, 0, mv, a) == SM_E_ARG;      /* unsliced */
        drv = d0;
        sm_hash(w, &hp2, &hc2);
        if (n != 12 || hp != hp2 || hc != hc2 || mv->n || w->nwin || a->used != used || memcmp(&drv, &d0, sizeof drv))
            die("P1 refusals: a refusal accepted or the state changed");
        fprintf(stderr, "sm_run: P1 refusals (sm_drv_plan: S 96, cursor 98, a home without WINH, half a pair, week 96; "
                "sm_week: before / past the frame, N without se, native 2, W inside N, a season-end slice of 13185 units or 0 "
                "(MC 30/11: + SM_SE_FILL_MAX past SM_MOVES_MAX)): 12 SM_E_ARG, nothing changed\n");
        free(bad);
        exit(0);
    }
    if (getenv("SM_RUN_P1_TEST") && *getenv("SM_RUN_P1_TEST") == '2') {   /* MC 119: a cursor set back past an open
                                                                              instance's begin: SM_E_STATE, nothing changed */
        SmDrv d0;
        uint32_t hp, hc, hp2, hc2, used, nw, T = 0;
        check(sm_drv_plan(&drv, w, p1_winh, p1_nh, p1_S, 0), "sm_drv_plan");
        for (t = p1_S; t < p1_S + 95u && !w->nwin; t++) {       /* (season 1: weeks until a window is open - its
                                                                   begin past S, none at fb = S in a career's first) */
            T = 96u * w->season + t;
            mv->n = 0;
            while ((r = p1_call(w, T, 0, 0, 0, mv, a)) == SM_MORE) mv->n = 0;
            check(r, "sm_week");
        }
        if (!w->nwin || drv.st) die("P1 rewind: no window open");
        check(sm_drv_plan(&drv, w, p1_winh, p1_nh, p1_S, 1), "sm_drv_plan");   /* (the cursor back to week S) */
        d0 = drv, nw = w->nwin, used = a->used, mv->n = 0;
        sm_hash(w, &hp, &hc);
        r = p1_call(w, 96u * w->season + p1_S, 0, 0, 0, mv, a);
        sm_hash(w, &hp2, &hc2);
        if (r != SM_E_STATE || hp != hp2 || hc != hc2 || mv->n || w->nwin != nw || a->used != used
            || memcmp(&drv, &d0, sizeof drv))
            die("P1 rewind: a cursor set back past an open window's begin accepted or the state changed");
        fprintf(stderr, "sm_run: P1 rewind (MC 119: the cursor back to week %u, %u window(s) begun at week %u's end): "
                "SM_E_STATE, nothing changed\n", p1_S, nw, T - 96u * w->season);
        exit(0);
    }
    check(sm_drv_plan(&drv, w, p1_winh, p1_nh, p1_S, 0), "sm_drv_plan");
    for (s = start; s < start + seasons; s++) {
        Ev *en;
        uint32_t se_mv = 0;
        for (t = p1_S; t <= p1_S + 96u; t++) {   /* (t = S + 96: the native end) */
            int native = t == p1_S + 96u;
            const SmTable *st = 0;
            uint32_t snt = 0, T = 96u * s + t;
            if (native) {                        /* (the season's native 'E' event: its tables, its countries = all) */
                for (; iev < nev && ev[iev].type != 'E'; iev++) {}
                if (iev == nev || !ev[iev].kind || ev[iev].season != s) die("P1: no native end for the season");
                en = &ev[iev++];
                for (k = 0; k < w->nco; k++) if (!((en->cset[k >> 3] >> (k & 7u)) & 1u)) die("P1: a native end without a country");
                st = en->t, snt = en->nt;
                if (divs_f) divs_read(w, s, st, snt, a);
                T = 96u * s + p1_S + 95u;
            }
            mv->n = 0;
            while ((r = p1_call(w, T, native, st, snt, mv, a)) == SM_MORE || !r) {
                if (p1_inse) se_mv += mv->n;
                moves(fm, mv); wk_tot += mv->n; mv->n = 0;
                wt_n = w->nwin;
                if (drv.ev && !(s == start + seasons - 1u && native)) {   /* (after the last native end: the next season's
                                                                             begins, past the oracle's run) */
                    for (; iev < nev && ev[iev].type != 'G' && ev[iev].type != 'X'; iev++)
                        if (ev[iev].type == 'E') die("P1: a season end before the engine's next begin / close");
                    if (iev == nev || ev[iev].type != drv.ev || ev[iev].g != drv.ev_g
                        || (drv.ev == 'G' && (ev[iev].kind != drv.ev_kind || ev[iev].wno != drv.ev_wno))) {
                        fprintf(stderr, "sm_run: P1: the engine's %c kind %u g %u wno %u at season %u week %u, the oracle's %c g %u\n",
                                drv.ev, drv.ev_kind, drv.ev_g, drv.ev_wno, s, t, iev < nev ? ev[iev].type : '-',
                                iev < nev ? ev[iev].g : 0);
                        exit(1);
                    }
                    if (drv.ev == 'G') {
                        if (memcmp(ev[iev].cset, wt[w->nwin - 1u].cset, sizeof ev[iev].cset)) die("P1: a begin's homes");
                        wt_mv0[w->nwin - 1u] = wk_tot, p1_g++;
                    } else {
                        trace(ft, drv.ev_kind ? "winter" : "summer", w->season, wk_tot - wt_mv0[drv.k], w);
                        memmove(&wt_mv0[drv.k], &wt_mv0[drv.k + 1u], (SM_WIN_OPEN_MAX - 1u - drv.k) * sizeof wt_mv0[0]);
                        p1_x++;
                    }
                    iev++;
                }
                if (!r) break;
            }
            if (r) { fprintf(stderr, "sm_run: P1: sm_week season %u week %u%s: %d\n", s, t, native ? " (native)" : "", r); exit(1); }
            if (native) trace(ft, "season-end", s, se_mv, w);
            if (mkt_test) {                      /* (the exe's save / load between two weeks) */
                mkt_rt(w, a, mv, 0);
                if (!w->nwin) wt[0].order = wk_order, wt[0].key = wk_key, wt[0].cap = win.cap, wt[0].need = win.need;
            }
            {                                    /* (the exe's load: SmDrv from WINH, S and the cursor only) */
                uint32_t wk = drv.wk;
                check(sm_drv_plan(&drv, w, p1_winh, p1_nh, p1_S, wk), "sm_drv_plan (rebuilt)");
                p1_rebuilt++;
            }
        }
    }
    for (; iev < nev; iev++) if (ev[iev].type == 'G' || ev[iev].type == 'X' || ev[iev].type == 'E') die("P1: oracle events left");
    fprintf(stderr, "sm_run: P1: %u sm_week calls, %u begins and %u closes = the oracle's, SmDrv rebuilt %u times\n",
            p1_calls, p1_g, p1_x, p1_rebuilt);
}

int main(int argc, char **argv)
{
    SmWorld w;
    SwcArena a;
    SmMoves mv;
    FILE *fm, *ft;
    uint32_t np, nc, nco, ndv, i, j, s, seasons, nseas, nhome;
    /* SM_RUN_START=S: a fresh market from season S (sm_init's season, ABI 5; the tables file's seasons are S, S + 1..) */
    uint32_t start = getenv("SM_RUN_START") && *getenv("SM_RUN_START") ? (uint32_t)atoi(getenv("SM_RUN_START")) : 1u;
    Ev *ev;
    uint32_t nev, iev;
    uint16_t *rows;
    size_t nrows = 0, tlen;
    unsigned char *tb;
    int profile;
    uint64_t seed;
    if (getenv("SM_RUN_SKILLS")) skills_dump(getenv("SM_RUN_SKILLS"), getenv("SM_RUN_SKILLS_OLD"), getenv("SM_RUN_SKILLS_OUT"));
    {   /* sm_asr = oracle_i.asr (Python's >>, a floor): host vectors, negatives included (expected from Python) */
        static const int32_t v[][3] = { {0, 8, 0}, {1, 8, 0}, {255, 8, 0}, {256, 8, 1}, {-1, 8, -1}, {-255, 8, -1}, {-256, 8, -1}, {-257, 8, -2}, {-9728, 8, -38}, {-9729, 8, -39}, {2147483647, 8, 8388607}, {-2147483647, 8, -8388608}, {-7, 1, -4}, {-8, 1, -4}, {-1, 0, -1}, {12345, 0, 12345}, {-12345, 4, -772}, {-2147483647 - 1, 0, -2147483647 - 1}, {-2147483647 - 1, 8, -8388608}, {-2147483647 - 1, 31, -1}, {-2147483647 - 1, 1, -1073741824} };
        for (i = 0; i < sizeof v / sizeof v[0]; i++)
            if (sm_asr(v[i][0], (unsigned)v[i][1]) != v[i][2]) die("sm_asr: a vector differs from Python's floor shift");
    }
    if (argc < 7) die("usage: sm_run WORLD.smw TABLES.smt realistic|calm SEED MOVES.tsv TRACE.tsv [SEASONS]");
    profile = !strcmp(argv[3], "realistic") ? 0 : !strcmp(argv[3], "calm") ? 1 : -1;
    if (profile < 0) die("profile");
    seed = strtoull(argv[4], 0, 10);
    memset(&w, 0, sizeof w);

    buf = slurp(argv[1], &blen); bpos = 0;
    if (blen < 20 || memcmp(buf, "SMW1", 4)) die("not SMW1");
    if (getenv("SM_RUN_SMW_TEST") && *getenv("SM_RUN_SMW_TEST") == '1')
        smw_test(buf, blen, (uint32_t)(buf[8] | buf[9] << 8 | buf[10] << 16) + 4096u, seed, profile);
    {   /* the stream reader (sm_smw.c, the exe's too), in chunks of SM_RUN_SMW_CHUNK bytes (default: the whole file) */
        SmSmw sw;
        size_t chunk = getenv("SM_RUN_SMW_CHUNK") && *getenv("SM_RUN_SMW_CHUNK") ? (size_t)atoi(getenv("SM_RUN_SMW_CHUNK")) : blen, at, msize;
        uint32_t used;
        unsigned char *mem;
        np = (uint32_t)(buf[8] | buf[9] << 8 | buf[10] << 16 | (uint32_t)buf[11] << 24);
        nc = (uint32_t)(buf[12] | buf[13] << 8 | buf[14] << 16 | (uint32_t)buf[15] << 24);
        nco = (uint32_t)(buf[16] | buf[17] << 8), ndv = (uint32_t)(buf[18] | buf[19] << 8);
    nhome = (uint32_t)(buf[22] | buf[23] << 8);  /* (SMW1 +22: the interned homes - row 13's G events) */
        nseas = argc > 7 ? (uint32_t)atoi(argv[7]) : 0;
        w.cap = np + 4096u + 8u * nc * (nseas ? nseas : 40u);     /* (youngsters <= 3 a club a season + fillers) */
        msize = (size_t)w.cap * sizeof(SmPlayer) + nc * sizeof(SmClub) + nco * sizeof(SmCountry)
              + ndv * (sizeof(SmDiv) + sizeof(SmLevel)) + 5u * 16u;              /* (sm_smw's 5 arrays, 16-aligned) */
        if (!chunk) die("SM_RUN_SMW_CHUNK");
        if (!(mem = malloc(msize + 15))) die("memory");
        mem += (16u - ((uintptr_t)mem & 15u)) & 15u;
        if (sm_smw_begin(&sw, &w, mem, (uint32_t)msize, w.cap)) die("smw begin");
        for (at = 0; at < blen; at += chunk)
            if (sm_smw_feed(&sw, buf + at, (uint32_t)(blen - at < chunk ? blen - at : chunk))) die("not a valid SMW1");
        if (sm_smw_end(&sw, &used)) die("a truncated SMW1");
        if (w.nco != nco || w.ndv != ndv || w.np != np || w.nc != nc) die("SMW1 header");
    }

    w.game_cap = (uint16_t)SM_GAME_MAX;          /* (ABI 8: the game-origin store, as the exe's) */
    if (!(w.game = malloc(SM_GAME_REC * SM_GAME_MAX))) die("memory");
    w.ln_cap = SM_LOAN_MAX;                      /* (4.3: the loans table, as the exe's; SM_RUN_LOANS=1 switches them on) */
    if (!(w.ln = malloc(sizeof(SmLoan) * SM_LOAN_MAX))) die("memory");
    smw_buf = buf, smw_len = blen, smw_cap = w.cap;
    smw_msize = (size_t)w.cap * sizeof(SmPlayer) + nc * sizeof(SmClub) + nco * sizeof(SmCountry)
              + ndv * (sizeof(SmDiv) + sizeof(SmLevel)) + 5u * 16u;
    mkt_test = getenv("SM_RUN_MKT_TEST") && *getenv("SM_RUN_MKT_TEST") == '1';
    if (getenv("SM_RUN_MKT_EVERY")) mkt_every = (uint32_t)atoi(getenv("SM_RUN_MKT_EVERY")) | 1u;   /* (odd: positions move) */
    tb = slurp(argv[2], &tlen); buf = tb; blen = tlen; bpos = 0;
    if (blen < 12 || memcmp(buf, "SMT2", 4)) die("not SMT2");
    bpos = 4;
    if (u16() != 2) die("SMT2 version");
    seasons = u16();
    nev = u16(); nev |= u16() << 16;
    ev = calloc(nev ? nev : 1, sizeof *ev);
    rows = malloc(tlen);
    if (!ev || !rows) die("memory");
    for (iev = 0; iev < nev; iev++) {           /* (the events: smw.py's head comment) */
        Ev *e = &ev[iev];
        uint32_t n;
        e->type = buf[bpos++];
        e->kind = buf[bpos++];
        e->season = u16();
        if (e->type == 'W') { e->wno = u16(); e->wno |= u16() << 16; continue; }
        if (e->type == 'S' || e->type == 'X') { e->g = (uint16_t)u16(); if (e->type == 'S') e->upto = (uint16_t)u16(); continue; }
        if (e->type == 'G') {                    /* (row 13: the group's homes - SmWin.cset's bits) */
            e->wno = u16(); e->wno |= u16() << 16; e->g = (uint16_t)u16();
            n = u16();
            for (i = 0; i < n; i++) {
                uint32_t h = u16();
                if (h >= SM_MKT_NCO || h >= nhome) die("SMT2: a home");
                e->cset[h >> 3] |= (uint8_t)(1u << (h & 7u));
            }
            continue;
        }
        if (e->type != 'H' && e->type != 'E') die("SMT2: an event type");
        n = u16();
        for (i = 0; i < n; i++) {
            uint32_t co = u16();
            if (co >= nco) die("SMT2: a country");
            e->cset[co >> 3] |= (uint8_t)(1u << (co & 7u));
            e->nco++;
        }
        if (e->type == 'H') continue;
        e->nt = u16();
        e->t = calloc(e->nt ? e->nt : 1, sizeof *e->t);
        if (!e->t) die("memory");
        for (i = 0; i < e->nt; i++) {
            SmTable *t = &e->t[i];
            t->country = (uint16_t)u16(); t->local = (uint16_t)u16(); t->n = (uint16_t)u16();
            t->rows = rows + nrows;
            for (j = 0; j < 3u * t->n; j++) rows[nrows++] = (uint16_t)u16();
        }
    }
    if (bpos != blen) die("SMT2: trailing bytes");
    if (nseas && nseas < seasons) seasons = nseas;

    arena_cap = getenv("SM_RUN_ARENA") ? (uint32_t)strtoul(getenv("SM_RUN_ARENA"), 0, 10) : 0;
    a.size = arena_cap ? arena_cap : 64u << 20;
    a.base = malloc(a.size ? a.size : 1);
    if (!a.base || swc_init(&a, a.base, a.size)) die("arena");
    mv.max = 1u << 20;
    mv.m = malloc(mv.max * sizeof *mv.m);
    fm = fopen(argv[5], "w"); ft = fopen(argv[6], "w");
    if (!mv.m || !fm || !ft) die("output");

    full_test = getenv("SM_RUN_FULLTEST") && *getenv("SM_RUN_FULLTEST") == '1';
    plain = getenv("SM_RUN_PLAIN") && *getenv("SM_RUN_PLAIN") == '1';
    if (getenv("SM_RUN_DUMP")) {
        dump_s = (uint32_t)atoi(getenv("SM_RUN_DUMP"));
        if (!strchr(getenv("SM_RUN_DUMP"), ':') || dump_s < 2) die("SM_RUN_DUMP=S:DIR (S >= 2)");
    }
    if (getenv("SM_RUN_BUDGET")) budget = (uint32_t)atoi(getenv("SM_RUN_BUDGET"));
    if (getenv("SM_RUN_FUZZ")) fuzz_rng = fuzz = (uint32_t)atoi(getenv("SM_RUN_FUZZ"));
    if (getenv("SM_RUN_HUMAN") && *getenv("SM_RUN_HUMAN")) {
        FILE *f = fopen(getenv("SM_RUN_HUMAN"), "r");
        Human h;
        uint32_t mh = 0;
        if (!f) die(getenv("SM_RUN_HUMAN"));
        char line[256];
        while (fgets(line, sizeof line, f)) {
            unsigned hc;
            int k;
            memset(&h, 0, sizeof h);
            if (sscanf(line, "job %u %u", &job_s, &job_c) == 2) {   /* a job change (SM_CF_HUMAN moves) */
                if (job_c >= nc || job_s < 2) die("job");
                continue;
            }
            if (sscanf(line, "human2 %u", &hc) == 1) {   /* its B team (SmWorld.human2) */
                if (hc >= nc) die("human2 club");
                w.human2 = (uint16_t)(hc + 1u);
                continue;
            }
            if (sscanf(line, "new %u %u %u %u %u %u %u %u", &h.wno, &h.at, &h.club, &h.nat, &h.born, &h.role, &h.q,
                       &h.pid) == 8) {
                h.isnew = 1;
                if (nhum == mh) { mh = mh ? 2 * mh : 64; hum = realloc(hum, mh * sizeof *hum); if (!hum) die("memory"); }
                hum[nhum++] = h;
                continue;
            }
            if (sscanf(line, "human %u", &hc) == 1) {    /* the human's club (SM_CF_HUMAN) */
                if (hc >= nc) die("human club");
                w.human = (uint16_t)(hc + 1u);
                continue;
            }
            k = sscanf(line, "%u %u %u %d %d %d", &h.wno, &h.at, &h.pid, &h.to, &h.price, &h.from_seen);
            if (k < 5) continue;
            h.has_from = k == 6;
            if (nhum == mh) { mh = mh ? 2 * mh : 64; hum = realloc(hum, mh * sizeof *hum); if (!hum) die("memory"); }
            hum[nhum++] = h;
        }
        fclose(f);
        if (!hum) hum = malloc(sizeof *hum);
    }
    if (getenv("SM_RUN_DIVS") && *getenv("SM_RUN_DIVS")) {
        if (!(divs_f = fopen(getenv("SM_RUN_DIVS"), "r")) || !(divs_buf = malloc(2u * nc + 2u))) die(getenv("SM_RUN_DIVS"));
        divs_test = getenv("SM_RUN_DIVS_TEST") && *getenv("SM_RUN_DIVS_TEST") == '1';
        se_t.smed = malloc(4u * (w.nkeys ? w.nkeys : 1u));
    }
    drain = getenv("SM_RUN_DRAIN") && *getenv("SM_RUN_DRAIN") == '1';
    drain_red = drain && getenv("SM_RUN_DRAIN_RED") && *getenv("SM_RUN_DRAIN_RED") == '1';
    drain_max = getenv("SM_RUN_DRAIN_MAX") ? (uint32_t)atoi(getenv("SM_RUN_DRAIN_MAX")) : 0u;
    se_budget = getenv("SM_RUN_SE_BUDGET") ? (uint32_t)atoi(getenv("SM_RUN_SE_BUDGET")) : budget;
    se.smed = malloc(4u * (w.nkeys ? w.nkeys : 1u));
    win.order = malloc(2u * nc);
    win.cap = malloc(4u * (w.nkeys ? w.nkeys : 1u));
    win.need = malloc(4u * SM_NEED_MAX);
    win.key = malloc(4u * nc + 4u);              /* (item 68: the host keeps the buyers' keys - NAME.MKT format 7) */
    if (!win.order || !win.cap || !win.need || !win.key) die("memory");
    w.next_pid = w.np;
    if (!plain && !(w.lst = calloc(w.cap, sizeof *w.lst))) die("memory");
    if ((mkt_test || getenv("SM_RUN_MKT_OUT")) && !lg.row && (!(lg.row = calloc(4u * nc + 1, 2)) || !(lg.str = calloc(nc + 1u, 2)))) die("memory");
    w.ageing = getenv("SM_RUN_FROZEN") && *getenv("SM_RUN_FROZEN") == '1' ? SM_AGEING_NO : SM_AGEING_SI;   /* (--frozen) */
    w.loans = getenv("SM_RUN_LOANS") && *getenv("SM_RUN_LOANS") == '1';   /* (4.3: the oracle's CPUM_LOANS=1, ln-) */
    prof = getenv("SM_RUN_PROF") && *getenv("SM_RUN_PROF") == '1';
    if (getenv("SM_RUN_PIDMAP") && *getenv("SM_RUN_PIDMAP")) pidmap_test(&w, getenv("SM_RUN_PIDMAP"));
    {                                           /* the budget table's limits: refused before anything changes */
        SmWorld t = w;
        uint32_t used = a.used;
        t.nkeys = SM_NKEYS_MAX + 1;
        if (sm_init(&t, seed, (uint8_t)profile, start, &a) != SM_E_NOMEM) die("sm_init: nkeys past SM_NKEYS_MAX accepted");
        t = w; t.nc = SM_NC_MAX + 1;
        if (sm_init(&t, seed, (uint8_t)profile, start, &a) != SM_E_NOMEM) die("sm_init: nc past SM_NC_MAX accepted");
        t = w; t.np = SM_NP_INIT_MAX + 1;
        if (sm_init(&t, seed, (uint8_t)profile, start, &a) != SM_E_NOMEM) die("sm_init: np past SM_NP_INIT_MAX accepted");
        t = w;
        if (sm_init(&t, seed, (uint8_t)profile, 0, &a) != SM_E_ARG) die("sm_init: season 0 accepted");
        t = w;
        if (sm_init(&t, seed, (uint8_t)profile, SM_SEASON_MAX + 1u, &a) != SM_E_ARG) die("sm_init: season past SM_SEASON_MAX accepted");
        if (a.used != used) die("sm_init: a refusal took arena");
    }
    w.c6 = c6buf;                               /* (C6: per league country its last season end) */
    check(sm_init(&w, seed, (uint8_t)profile, start, &a), "sm_init");
    if (getenv("SM_RUN_UNDO_TEST") && *getenv("SM_RUN_UNDO_TEST") == '1') undo_test(&w, &a);
    if (getenv("SM_RUN_FAPICK_TEST") && *getenv("SM_RUN_FAPICK_TEST") == '1') fapick_test(&w, &a);
    if (getenv("SM_RUN_NNEW_TEST") && *getenv("SM_RUN_NNEW_TEST") == '1') nnew_test(&w, &a);
    if (getenv("SM_RUN_GAME_TEST") && *getenv("SM_RUN_GAME_TEST") == '1') game_test(&w, &a);
    if (getenv("SM_RUN_LOANREC_TEST") && *getenv("SM_RUN_LOANREC_TEST") == '1') loanrec_test(&w, &a);
    if (getenv("SM_RUN_LOANFIFA_TEST") && *getenv("SM_RUN_LOANFIFA_TEST") == '1') loanfifa_test(&w, &a);
    if (getenv("SM_RUN_SEOPEN_TEST") && *getenv("SM_RUN_SEOPEN_TEST") == '1') {
        for (iev = 0; iev < nev && !(ev[iev].type == 'E' && ev[iev].kind); iev++) {}
        if (iev == nev) die("seopen test: no native season end");
        seopen_test(&w, &a, &ev[iev]);
    }
    if (getenv("SM_RUN_HLOAN_TEST") && *getenv("SM_RUN_HLOAN_TEST") == '1') {
        for (iev = 0; iev < nev && !(ev[iev].type == 'E' && ev[iev].kind); iev++) {}
        if (iev == nev) die("hloan test: no native season end");
        hloan_test(&w, &a, &ev[iev]);
    }
    if (getenv("SM_RUN_AGEING_TEST") && *getenv("SM_RUN_AGEING_TEST") == '1') ageing_test(seed);
    if (getenv("SM_RUN_LEAGUE") && *getenv("SM_RUN_LEAGUE")) {
        const char *q = getenv("SM_RUN_LEAGUE");
        league = 1;
        lg_played = calloc(ndv ? ndv : 1, 1);
        lg.row = calloc(4u * nc, 2); lg.str = calloc(nc, 2);
        lg_t = calloc(ndv ? ndv : 1, sizeof *lg_t); lg_all = calloc(ndv ? ndv : 1, sizeof *lg_all);
        lg_rows = calloc(3u * nc, 2);
        if (!lg_played || !lg.row || !lg.str || !lg_t || !lg_all || !lg_rows) die("memory");
        if (strcmp(q, "none")) while (*q) {
            char *e;
            unsigned long c = strtoul(q, &e, 10);
            if (e == q) break;
            for (i = 0; i < ndv; i++) if (w.dv[i].country == c) lg_played[i] = 1;
            q = e;
        }
        lg.played = lg_played;
        lg_budget = getenv("SM_RUN_LG_BUDGET") ? (uint32_t)atoi(getenv("SM_RUN_LG_BUDGET")) : budget;
        if (getenv("SM_RUN_TABLES_OUT")) {   /* (the input file again, the E events' tables the driver's + the host's) */
            if (!(lg_out = fopen(getenv("SM_RUN_TABLES_OUT"), "wb"))) die("SM_RUN_TABLES_OUT");
            fwrite(tb, 1, 12, lg_out);
        }
    }
    trace(ft, "init", start, 0, &w);
    if (getenv("SM_RUN_P1") && *getenv("SM_RUN_P1")) {   /* (driver 5.0 S2: the engine's own schedule, sm_week) */
        char fn[512], *c;
        size_t n;
        if (strlen(getenv("SM_RUN_P1")) >= sizeof fn) die("SM_RUN_P1=WINH:S");
        if (!(c = strrchr(strcpy(fn, getenv("SM_RUN_P1")), ':'))) die("SM_RUN_P1=WINH:S");
        *c++ = 0;
        p1_S = (uint32_t)atoi(c);
        p1_winh = slurp(fn, &n);
        if (n % 4u) die("SM_RUN_P1: WINH not 4 B a home");
        p1_nh = (uint32_t)(n / 4u);
        if (hum || league) die("P1: no test humans, no league driver");
        p1_run(&w, &a, &mv, ev, nev, start, seasons, fm, ft);
        nev = 0;
    }
    for (iev = 0; iev < nev; iev++) {           /* oracle_i.run()'s order, as the SMT2 file gives it (C6) */
        Ev *e = &ev[iev];
        const SmTable *st = e->t;
        uint32_t snt = e->nt;
        s = e->season;
        if (s >= start + seasons) break;
        if (e->type == 'G' || e->type == 'S' || e->type == 'X') {
            if (!wk_order && (!(wk_order = malloc(2u * w.nc + 2)) || !(wk_key = malloc(4u * w.nc + 4)))) die("memory");
            if (hum || league) die("weeks: no test humans, no league driver (the oracle's float legs)");
            wk_event(&w, e, &mv, &a, fm, ft);   /* (budget / fuzz: the old windows' slices - S steps by one unit) */
            if (mkt_test) mkt_rt(&w, &a, &mv, 1);   /* (NAME.MKT after every event: inside every overlap) */
            continue;
        }
        if (e->type == 'W') {
            if (e->kind == 0 && s == dump_s) {   /* (SM_RUN_DUMP: this season's native end's tables) */
                for (j = iev; j < nev && !(ev[j].type == 'E' && ev[j].kind && ev[j].season == s); j++) {}
                if (j == nev) die("SM_RUN_DUMP: no native end");
                dump(&w, strchr(getenv("SM_RUN_DUMP"), ':') + 1, s, ev[j].t, ev[j].nt);
            }
            if (e->kind == 0 && job_s && s == job_s) { w.human = (uint16_t)(job_c + 1u); w.human2 = 0; }   /* (the host: CT synced before) */
            if (e->wno != 2u * s + e->kind) die("SMT2: a window number");
            step(&w, e->kind, s, 0, 0, &mv, &a);
            moves(fm, &mv); trace(ft, e->kind ? "winter" : "summer", s, mv.n, &w);
            if (mkt_test) mkt_rt(&w, &a, &mv, 1);
        } else if (e->type == 'H') {
            if (league) leg(&w, e->kind, e->cset, &a);   /* (C6: the countries of this half) */
        } else {
            if (league) { snt = lg_tables(&w, e->cset, st, snt, &a); st = lg_all; }
            if (lg_out) {                        /* (the event as read, its tables the merged ones) */
                uint16_t x[3] = { (uint16_t)e->nco, 0, 0 };
                uint8_t h2[2] = { 'E', (uint8_t)e->kind };
                uint32_t k;
                fwrite(h2, 1, 2, lg_out); fwrite(&e->season, 2, 1, lg_out); fwrite(x, 2, 1, lg_out);
                for (k = 0; k < nco; k++) if ((e->cset[k >> 3] >> (k & 7u)) & 1u) { x[0] = (uint16_t)k; fwrite(x, 2, 1, lg_out); }
                x[0] = (uint16_t)snt; fwrite(x, 2, 1, lg_out);
                for (k = 0; k < snt; k++) {
                    x[0] = st[k].country; x[1] = st[k].local; x[2] = st[k].n;
                    fwrite(x, 2, 3, lg_out);
                    fwrite(st[k].rows, 2, 3u * st[k].n, lg_out);
                }
            }
            memcpy(e_cset, e->cset, sizeof e_cset);
            e_cs = s;
            e_native = e->kind;
            if (divs_f) divs_read(&w, s, st, snt, &a);
            step(&w, 2, s, st, snt, &mv, &a);
            wk_tot += mv.n;                      /* (row 13: a window's trace counts every move since its begin) */
            moves(fm, &mv); trace(ft, e->kind ? "season-end" : "country-end", s, mv.n, &w);
            if (mkt_test) mkt_rt(&w, &a, &mv, 1);
        }
        if (lg_out && e->type != 'E') {         /* (W / H as read) */
            uint8_t h2[2] = { e->type, e->kind };
            fwrite(h2, 1, 2, lg_out); fwrite(&e->season, 2, 1, lg_out);
            if (e->type == 'W') fwrite(&e->wno, 4, 1, lg_out);
            else {
                uint16_t x = (uint16_t)e->nco;
                uint32_t k;
                fwrite(&x, 2, 1, lg_out);
                for (k = 0; k < nco; k++) if ((e->cset[k >> 3] >> (k & 7u)) & 1u) { x = (uint16_t)k; fwrite(&x, 2, 1, lg_out); }
            }
        }
    }
    fclose(fm); fclose(ft);
    if (lg_out) fclose(lg_out);
    if (league) fprintf(stderr, "sm_run: league driver %u matches in %u slices (budget %u), %.0f ms\n", lg_matches,
                        lg_slices, lg_budget, lg_ms);
    if (getenv("SM_RUN_MKT_OUT")) {             /* the final world's NAME.MKT (the blob's = the host build's bytes) */
        MBuf m = { 0, 0, 0, -1 };
        SmMktHost h;
        FILE *f = fopen(getenv("SM_RUN_MKT_OUT"), "wb");
        mkt_host(&h, 0);
        memcpy(h.c6_season, w.c6, w.nco);        /* (C6: the exe's c6 is this block's) */
        check(sm_mkt_save(&w, &win, &se, &lg, &mv, &h, mput, &m), "sm_mkt_save");
        if (!f || fwrite(m.b, 1, m.n, f) != m.n || fclose(f)) die("SM_RUN_MKT_OUT");
        free(m.b);
    }
    if (mkt_test && mkt_n > 1 && seasons > 1 && !mkt_fa_ref) die("mkt test: no save with a free agent (deviation 1's refusals)");
    if (mkt_test) fprintf(stderr, "sm_run: mkt round trips %u (save = load = save again; the largest %zu B, %u loan records; "
                          "slowest save %.2f ms, load %.2f ms; format-3 twins %u, format-4 twins %u; host tail: format-5 "
                          "twins %u, malformed / long tails ignored %u)\n", mkt_n, mkt_max,
                          mkt_nln, mkt_tsave, mkt_tload, mkt_f3, mkt_f4, mkt_t5, mkt_tbad);
    if (mkt_test && mkt_n > 3 && (!mkt_t5 || !mkt_tbad)) die("mkt test: no host-tail twin ran");
    if (mkt_test && nevery10) fprintf(stderr, "sm_run: needs: %u buyers of >= 10 needs saved and loaded at every need cursor\n",
                                      nevery10);
    if (nhalf) fprintf(stderr, "sm_run: needs: %u slices ended with a buyer half done (needs up to %u), %u host moves then "
                       "refused (SM_E_OPEN, nothing changed), the buyer finished by budget nn - kn %u times, %u of the refused "
                       "noted at the boundary\n", nhalf, nnmax, nhalftest, nfinish, nrefnoted);
    if (nrefnoted != nhalftest || refused_at != 0xFFFFFFFFu) die("a refused host move was not noted");
    if (fuzz) fprintf(stderr, "sm_run: fuzz: %u window slices of random budgets (seed %u)\n", nfuzz, fuzz);
    fprintf(stderr, "sm_run: %u seasons, %u ids, np max %u%s, arena peak %u B, summer window max %.1f ms", seasons,
            w.next_pid, npmax, plain ? " (plain)" : "", a.peak, tmax[0]);
    if (budget || hum) fprintf(stderr, ", %u slices (budget %u), %u human moves", nslices, budget, nhuman);
    if (se_budget) fprintf(stderr, ", season ends in %u slices (budget %u)", se_slices, se_budget);
    if (nopen) fprintf(stderr, ", %u SM_E_OPEN checks", nopen);
    if (w.loans) fprintf(stderr, ", loans peak %u p99 %u (table full %u)", ln_peak, ln_p99(), w.ln_full);
    if (w.loans && nlnhum) fprintf(stderr, ", ln-human %u (human moves of players on loan: PROVISIONAL)", nlnhum);
    if (hum && nhuman != nhum) { fprintf(stderr, "\nsm_run: %u of %u human moves applied\n", nhuman, nhum); return 1; }
    if (full_test) fprintf(stderr, ", %u SM_E_FULL calls kept the state (room max: window %u, season end %u)", nfull,
                           roommax[0], roommax[1]);
    if (full_test && nfullnew) fprintf(stderr, ", %u sm_note_new at cap kept it", nfullnew);
    if (divs_f) fprintf(stderr, ", host divisions at %u season ends (%u clubs moved by them)%s", divs_n, divs_moved,
                        divs_test ? ", 2 refusals (SM_E_DIVS) kept the state" : "");
    if (drain) fprintf(stderr, ", drain: %u slices (%u empty), peak per slice window %u / season end %u moves (SM_MOVES_MAX "
                       "%u%s)%s", dr_slices, dr_empty, pk_win, pk_se, SM_MOVES_MAX, drain_max ? ", out capped" : "",
                       drain_red ? (drain_lost ? ", RED: one move lost" : ", RED: nothing to lose") : "");
    fprintf(stderr, "\n");
    return 0;
}
