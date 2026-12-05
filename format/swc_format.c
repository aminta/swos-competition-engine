/* swc_format: arena, PCG32, FNV-1a, the reference reader of the compiled spec (big-endian, docs/format.md).
   Freestanding: no library calls, no 64-bit division, no floats. */
#include "swc_format.h"

static void zero(uint8_t *p, uint32_t n) { while (n--) *p++ = 0; }

uint32_t swc_version(void) { return SWC_VERSION; }

/* ---- arena ------------------------------------------------------------------------------------------------------ */
SwcStatus swc_init(SwcArena *a, void *mem, uint32_t size)
{
    if (!a || !mem || size < 16) return SWC_E_ARG;
    a->base = (uint8_t *)mem;
    a->size = size;
    a->used = a->peak = 0;
    zero(a->base, size);
    return SWC_OK;
}

void *swc_alloc(SwcArena *a, uint32_t n)
{
    uint32_t at = (a->used + 3u) & ~3u;
    if (n > a->size || at > a->size - n) return 0;
    a->used = at + n;
    if (a->used > a->peak) a->peak = a->used;
    zero(a->base + at, n);
    return a->base + at;
}

void swc_reset(SwcArena *a, uint32_t mark) { if (mark <= a->used) a->used = mark; }

/* ---- PCG32 (pcg32_srandom_r / pcg32_random_r of the PCG reference, minimal C version) ---------------------------- */
#define PCG_MULT 6364136223846793005ull

uint32_t swc_rng_next(SwcRng *r)
{
    uint64_t old = r->state;
    uint32_t xorshifted, rot;
    r->state = old * PCG_MULT + r->inc;
    xorshifted = (uint32_t)(((old >> 18u) ^ old) >> 27u);
    rot = (uint32_t)(old >> 59u);
    return (xorshifted >> rot) | (xorshifted << ((32u - rot) & 31u));
}

void swc_rng_seed(SwcRng *r, uint64_t initstate, uint64_t initseq)
{
    r->state = 0;
    r->inc = (initseq << 1u) | 1u;
    swc_rng_next(r);
    r->state += initstate;
    swc_rng_next(r);
}

uint32_t swc_rng_below(SwcRng *r, uint32_t n)
{
    uint32_t mask = n - 1, x;
    if (n <= 1) return 0;
    mask |= mask >> 1; mask |= mask >> 2; mask |= mask >> 4; mask |= mask >> 8; mask |= mask >> 16;
    do x = swc_rng_next(r) & mask; while (x >= n);       /* rejection: exact, no modulo bias, no division */
    return x;
}

void swc_rng_stream(SwcRng *r, uint64_t seed, uint32_t season, uint32_t purpose)
{
    uint8_t b[8];
    uint32_t h;
    b[0] = (uint8_t)season; b[1] = (uint8_t)(season >> 8); b[2] = (uint8_t)(season >> 16); b[3] = (uint8_t)(season >> 24);
    b[4] = (uint8_t)purpose; b[5] = (uint8_t)(purpose >> 8); b[6] = (uint8_t)(purpose >> 16); b[7] = (uint8_t)(purpose >> 24);
    h = swc_fnv1a(b, 8);
    swc_rng_seed(r, seed, (uint64_t)h << 32 | purpose);
}

/* ---- FNV-1a 32 -------------------------------------------------------------------------------------------------- */
uint32_t swc_fnv1a_more(uint32_t h, const void *p, uint32_t n)
{
    const uint8_t *b = (const uint8_t *)p;
    while (n--) { h ^= *b++; h *= 16777619u; }
    return h;
}

uint32_t swc_fnv1a(const void *p, uint32_t n) { return swc_fnv1a_more(2166136261u, p, n); }

/* ---- spec reader ------------------------------------------------------------------------------------------------ */
const char *swc_layout(uint32_t tag)
{
    switch (tag) {
    case SWC_S_NAME: return "444444444";
    case SWC_S_CLUB: return "442222";
    case SWC_S_COMP: return "421142222221111";
    case SWC_S_STAG: return "44211222222";
    case SWC_S_ENTR: return "2";
    case SWC_S_ROUN: return "211211";
    case SWC_S_OUTC: return "21111211";
    case SWC_S_REG:  return "22";
    case SWC_S_META: return "44";
    case SWC_S_FIXT: return "222";
    case SWC_S_GRPS: return "22";
    case SWC_S_SRCE: return "22";
    case SWC_S_NATN: return "2";
    case SWC_S_NTCP: return "222222";
    case SWC_S_KOEN: return "211221111";
    case SWC_S_KODR: return "2112222";
    case SWC_S_NRNK: return "2112222";
    case SWC_S_NDED: return "2222";
    case SWC_S_ORNK: return "21122";
    case SWC_S_NPOT: return "211112";
    case SWC_S_NGDR: return "2111122";
    default:         return 0;
    }
}

uint32_t swc_layout_size(const char *l)
{
    uint32_t n = 0;
    while (*l) n += (uint32_t)(*l++ - '0');
    return n;
}

/* Decodes n big-endian records of layout l from src into native records at dst (aligned, same offsets). */
static void decode(uint8_t *dst, const uint8_t *src, uint32_t n, const char *l)
{
    uint32_t rec = swc_layout_size(l), i;
    for (i = 0; i < n; i++) {
        const char *f = l;
        uint32_t off = 0;
        for (; *f; f++) {
            uint8_t *d = dst + i * rec + off;
            const uint8_t *p = src + i * rec + off;
            if (*f == '1') *d = *p;
            else if (*f == '2') *(uint16_t *)(void *)d = SWC_BE_READ_U16(p);
            else *(uint32_t *)(void *)d = SWC_BE_READ_U32(p);
            off += (uint32_t)(*f - '0');
        }
    }
}

static SwcStatus section(SwcSpec *s, SwcArena *a, uint32_t tag, uint32_t rec, const void **out, uint32_t *n, int required)
{
    const uint8_t *dir = s->bin + 32;
    const char *l = swc_layout(tag);
    uint32_t i;
    if (l && swc_layout_size(l) != rec) return SWC_E_FORMAT;       /* this compiler pads the struct: refuse */
    for (i = 0; i < s->h.nsect; i++) {
        const uint8_t *e = dir + i * 12u;
        uint32_t off = SWC_BE_READ_U32(e + 4), len = SWC_BE_READ_U32(e + 8);
        void *native;
        if (SWC_BE_READ_U32(e) != tag) continue;
        if (off > s->len || len > s->len - off || len % rec) return SWC_E_TRUNC;
        *n = len / rec;
        if (!l) { *out = s->bin + off; return SWC_OK; }             /* bytes: in place */
        native = swc_alloc(a, len ? len : 4);
        if (!native) return SWC_E_NOMEM;
        decode((uint8_t *)native, s->bin + off, *n, l);
        *out = native;
        return SWC_OK;
    }
    *out = 0;
    *n = 0;
    return required ? SWC_E_MISSING : SWC_OK;
}

/* the PATHS position of ROUN r: 0 / 1 = round 0 / 1 of its stage with pairing PATHS (1 only after a PATHS round 0), else -1 */
/* CI-C: the stage of ROUN row r (or -1) */
static int round_stage(const SwcSpec *s, uint32_t r)
{
    uint32_t i;
    for (i = 0; i < s->nstages; i++)
        if (s->stages[i].nrounds && r >= s->stages[i].first_round && r - s->stages[i].first_round < s->stages[i].nrounds) return (int)i;
    return -1;
}

static int paths_k(const SwcSpec *s, uint32_t r)
{
    uint32_t i;
    for (i = 0; i < s->nstages; i++) {
        const SwcStage *g = &s->stages[i];
        uint32_t k = r - g->first_round;
        if (g->nrounds && r >= g->first_round && k < g->nrounds && (g->type == SWC_ST_KNOCKOUT || g->type == SWC_ST_PLAYOFF)) {
            if (s->rounds[r].pairing != SWC_PAIR_PATHS || k > 1 || (k && s->rounds[r - 1].pairing != SWC_PAIR_PATHS)) return -1;
            return (int)k;
        }
    }
    return -1;
}

/* GAP-7 (engine_min 6): the KODR RBYE row of round r, or 0 */
static const SwcKodr *rbye_of(const SwcSpec *s, uint32_t r)
{
    uint32_t i;
    for (i = 0; i < s->nkodr; i++) if (s->kodr[i].kind == SWC_KODR_RBYE && s->kodr[i].round == r) return &s->kodr[i];
    return 0;
}

/* row 55 / POF: league = 0x8000 | the offset of a string "<spec>/<comp>" (exactly one '/') and add (pos_mask) < 0: 1 ok */
static int xspec_ok(const SwcSpec *s, uint32_t league, uint8_t add)
{
    uint32_t o = league & 0x7FFFu, sl = 0;
    if (o >= s->nstrs || (o && s->strs[o - 1]) || (int8_t)add >= 0) return 0;
    for (; s->strs[o]; o++) sl += s->strs[o] == '/';           /* (freestanding: no strchr; the table ends with a NUL) */
    return sl == 1;
}

/* QFPH (engine_min 9): league = 0x8000 | the string "<spec>/<comp>:<stage>", one '/' then one ':' after it */
static int qfph_ok(const SwcSpec *s, uint32_t league)
{
    uint32_t o = league & 0x7FFFu, sl = 0, co = 0;
    if (league == 0xFFFF || !(league & 0x8000u) || o >= s->nstrs || (o && s->strs[o - 1])) return 0;
    for (; s->strs[o]; o++) { sl += s->strs[o] == '/'; co += s->strs[o] == ':' && sl == 1; }
    return sl == 1 && co == 1;
}

SwcStatus swc_spec_open(SwcSpec *s, const void *bin, uint32_t len, SwcArena *a)
{
    const uint8_t *b = (const uint8_t *)bin;
    uint32_t body, i;
    SwcStatus st;
    if (!s || !bin || !a) return SWC_E_ARG;
    zero((uint8_t *)s, sizeof *s);
    if (len < 32) return SWC_E_TRUNC;
    s->bin = b;
    s->len = len;
    s->h.magic = SWC_BE_READ_U32(b);
    s->h.format = SWC_BE_READ_U16(b + 4);
    s->h.engine_min = SWC_BE_READ_U16(b + 6);
    s->h.flags = SWC_BE_READ_U32(b + 8);
    s->h.world = SWC_BE_READ_U16(b + 12);
    s->h.nsect = SWC_BE_READ_U16(b + 14);
    s->h.hash = SWC_BE_READ_U32(b + 16);
    s->h.arena = SWC_BE_READ_U32(b + 20);
    s->h.length = SWC_BE_READ_U32(b + 24);
    s->h.reserved = SWC_BE_READ_U32(b + 28);
    if (s->h.magic != SWC_MAGIC) return SWC_E_MAGIC;
    if (s->h.format != SWC_FORMAT) return SWC_E_FORMAT;
    if (s->h.engine_min > SWC_VERSION) return SWC_E_ENGINE;
    if (s->h.length != len) return SWC_E_TRUNC;
    body = 32u + s->h.nsect * 12u;
    if (body > len) return SWC_E_TRUNC;
    if (swc_fnv1a(b + body, len - body) != s->h.hash) return SWC_E_HASH;
#define SEC(tag, T, ptr, cnt, req) \
    if ((st = section(s, a, tag, sizeof(T), (const void **)&s->ptr, &s->cnt, req)) != SWC_OK) return st;
    SEC(SWC_S_STRS, char, strs, nstrs, 1)
    SEC(SWC_S_NAME, SwcName, names, nnames, 1)
    SEC(SWC_S_CLUB, SwcClub, clubs, nclubs, 1)
    SEC(SWC_S_COMP, SwcComp, comps, ncomps, 1)
    SEC(SWC_S_STAG, SwcStage, stages, nstages, 1)
    SEC(SWC_S_ENTR, uint16_t, entr, nentr, 0)
    SEC(SWC_S_TIEB, uint8_t, tieb, ntieb, 0)
    SEC(SWC_S_DECI, uint8_t, deci, ndeci, 0)
    SEC(SWC_S_ROUN, SwcRound, rounds, nrounds, 0)
    SEC(SWC_S_OUTC, SwcOutcome, outc, noutc, 0)
    SEC(SWC_S_REG,  SwcReg, reg, nreg, 0)
    SEC(SWC_S_META, SwcMeta, meta, nmeta, 0)
    SEC(SWC_S_FIXT, SwcFixed, fixt, nfixt, 0)
    SEC(SWC_S_GRPS, SwcGroup, grps, ngrps, 0)
    SEC(SWC_S_SRCE, SwcSource, srce, nsrce, 0)
    SEC(SWC_S_NATN, uint16_t, natn, nnatn, 0)
    SEC(SWC_S_NTCP, SwcNatComp, ntcp, nntcp, 0)
    SEC(SWC_S_KOEN, SwcKoen, koen, nkoen, 0)
    SEC(SWC_S_KODR, SwcKodr, kodr, nkodr, 0)
    SEC(SWC_S_NRNK, SwcNrnk, nrnk, nnrnk, 0)
    SEC(SWC_S_NDED, SwcNded, nded, nnded, 0)
    SEC(SWC_S_ORNK, SwcOutRank, ornk, nornk, 0)
    SEC(SWC_S_NPOT, SwcPot, npot, nnpot, 0)
    SEC(SWC_S_NGDR, SwcGdr, ngdr, nngdr, 0)
#undef SEC
    if (!s->nstrs || s->strs[s->nstrs - 1]) return SWC_E_TRUNC;       /* the string table ends with a NUL */
    for (i = 0; i < s->ncomps; i++) {                                  /* cross-references in range */
        const SwcComp *c = &s->comps[i];
        if (c->name >= s->nnames || (uint32_t)c->first_stage + c->nstages > s->nstages ||
            (uint32_t)c->entr + c->nentr > ((c->flags & SWC_CF_NATIONS) ? s->nnatn : s->nentr) ||
            (uint32_t)c->first_outc + c->noutc > s->noutc)
            return SWC_E_TRUNC;
    }
    for (i = 0; i < s->ncomps; i++)                                    /* SEATS (CI-C, engine_min 6): a club cup of entry seats, no ENTR / NATN */
        if (s->comps[i].flags & SWC_CF_SEATS) {
            if (s->h.engine_min < SWC_VERSION_CI) return SWC_E_RESERVED;
            if ((s->comps[i].flags & SWC_CF_NATIONS) || s->comps[i].nentr) return SWC_E_RANGE;
        }
    for (i = 0; i < s->nrounds; i++) {                                 /* ROUN home LOWEST / LOWEST2 (CI-C): a SEATS cup's rounds only */
        int k = round_stage(s, i);
        if (s->rounds[i].home > SWC_HOME_LOWEST2) return SWC_E_RANGE;
        if (s->rounds[i].home >= SWC_HOME_LOWEST) {
            if (s->h.engine_min < SWC_VERSION_CI) return SWC_E_RESERVED;
            if (k < 0 || s->stages[k].comp >= s->ncomps || !(s->comps[s->stages[k].comp].flags & SWC_CF_SEATS) ||
                s->rounds[i].legs != (s->rounds[i].home == SWC_HOME_LOWEST ? 1 : 2)) return SWC_E_RANGE;
        }
    }
    for (i = 0; i < s->nstages; i++)
        if (s->stages[i].comp >= s->ncomps || s->stages[i].tieb > s->ntieb ||
            (uint32_t)s->stages[i].first_round + s->stages[i].nrounds > s->nrounds)
            return SWC_E_TRUNC;
    for (i = 0; i < s->nentr; i++)
        if (s->entr[i] >= s->nclubs) return SWC_E_TRUNC;
    for (i = 0; i < s->nfixt; i++)
        if (s->fixt[i].round >= s->nrounds || s->fixt[i].home >= s->nclubs || s->fixt[i].away >= s->nclubs)
            return SWC_E_TRUNC;
    for (i = 0; i < s->nreg; i++)
        if (s->reg[i].comp >= s->ncomps) return SWC_E_TRUNC;
    for (i = 0; i < s->ncomps; i++) {                                  /* a nations competition has entrants or a link */
        const SwcComp *cc = &s->comps[i];
        uint32_t k;
        int linked = 0;
        if (!(cc->flags & SWC_CF_NATIONS) || cc->nentr) continue;
        for (k = 0; k < s->nsrce; k++) linked |= s->srce[k].comp == i;
        for (k = 0; k < s->nkoen; k++)                                 /* GAP-1: a confederation's own nations: a KOEN WIN window on one of its stages; GAP-10: a KOEN BAND */
            linked |= (s->koen[k].kind == SWC_KOEN_WIN || s->koen[k].kind == SWC_KOEN_BAND) && s->koen[k].stage >= cc->first_stage && s->koen[k].stage < (uint32_t)cc->first_stage + cc->nstages;
        if (!linked) return SWC_E_TRUNC;
    }
    for (i = 0; i < s->nntcp; i++) {
        const SwcNatComp *n = &s->ntcp[i];
        if (n->comp >= s->ncomps || !(s->comps[n->comp].flags & SWC_CF_NATIONS) ||
            (uint32_t)n->host_first + n->nhost > s->nnatn || (uint32_t)n->guest_first + n->nguest > s->nnatn)
            return SWC_E_TRUNC;
    }
    if ((s->nkoen || s->nkodr || s->nnrnk || s->nnded || s->nornk || s->nnpot || s->nngdr) && s->h.engine_min < SWC_VERSION_NT3) return SWC_E_RESERVED;
    for (i = 0; i < s->nstages; i++)                                    /* POTPAIRS (GAP-10, engine_min 5): a nations groups stage, legs 1 */
        if (s->stages[i].flags & SWC_SF_POTPAIRS) {
            if (s->h.engine_min < SWC_VERSION_NT5) return SWC_E_RESERVED;
            if (s->stages[i].type != SWC_ST_GROUPS || s->stages[i].legs != 1 || !(s->comps[s->stages[i].comp].flags & SWC_CF_NATIONS)) return SWC_E_RANGE;
        }   /* the sections need engine_min 3 */
    {
        uint32_t nrk = 0, nstg = s->nstages, v4 = s->h.engine_min >= SWC_VERSION_NT4, v7 = s->h.engine_min >= SWC_VERSION_BSKIP;
        for (i = 0; i < s->nnrnk; i++) if (s->nrnk[i].kind == SWC_NRNK_HEAD) nrk++;
        for (i = 0; i < s->nrounds; i++) {                             /* PATHS (engine_min 4): single legs, round 1 = half of round 0 */
            const SwcRound *r = &s->rounds[i];
            int k;
            if (r->pairing != SWC_PAIR_PATHS) continue;
            if (!v4) return SWC_E_RESERVED;
            k = round_stage(s, i);
            if (k >= 0 && (s->comps[s->stages[k].comp].flags & SWC_CF_SEATS)) {   /* CI-C (engine_min 6): the final's drawn nominal home */
                if (s->h.engine_min < SWC_VERSION_CI) return SWC_E_RESERVED;
                if (i == 0 || r->legs != 1 || r->ties != 1 || s->rounds[i - 1].ties != 2 || s->rounds[i - 1].pairing == SWC_PAIR_PATHS ||
                    r->home != 3) return SWC_E_RANGE;
                continue;
            }
            if (rbye_of(s, i)) continue;                               /* GAP-7: the IC pathways draw, checked with its RBYE row */
            k = paths_k(s, i);
            if (k < 0 || r->legs != 1 || !r->ties || (k ? s->rounds[i - 1].ties != 2u * r->ties : r->ties & 1)) return SWC_E_RANGE;
        }
        for (i = 0; i < s->nkoen; i++) {
            const SwcKoen *k = &s->koen[i];
            if (k->stage >= nstg || k->kind > SWC_KOEN_QFREAL) return SWC_E_RANGE;
            if (k->kind == SWC_KOEN_QFPH) {                            /* MC 388 (engine_min 9): a fixed-groups member = a QF tie's winner / loser */
                uint32_t j;
                if (s->h.engine_min < SWC_VERSION_QFPH) return SWC_E_RESERVED;
                if (k->from || k->pos_mask || k->sel) return SWC_E_RESERVED;
                if (s->stages[k->stage].type != SWC_ST_GROUPS || !qfph_ok(s, k->league) || k->rank_lo < 1 || k->rank_lo > 8 ||
                    k->rank_hi < 1 || k->rank_hi > 2 || k->count != 1) return SWC_E_RANGE;
                for (j = 0; j < s->nkoen; j++) {                       /* every member of the stage a FIXED / QFPH row; (tie, take) once */
                    const SwcKoen *o = &s->koen[j];
                    if (o->stage != k->stage) continue;
                    if (o->kind != SWC_KOEN_FIXED && o->kind != SWC_KOEN_QFPH && o->kind != SWC_KOEN_QFREAL) return SWC_E_RANGE;
                    if (j < i && o->kind == SWC_KOEN_QFPH && o->rank_lo == k->rank_lo && o->rank_hi == k->rank_hi) return SWC_E_RANGE;
                }
                for (j = 0; j < s->nnpot; j++) if (s->npot[j].stage == k->stage) return SWC_E_RANGE;   /* (the real draw: no pots) */
                continue;
            }
            if (k->kind == SWC_KOEN_QFREAL) {                          /* MC 439 (A) / 440 (engine_min 10): a real QF side behind the stage's slots */
                uint32_t j, nq = 0, ntie = 0, seen = 0;
                if (s->h.engine_min < SWC_VERSION_QFREAL) return SWC_E_RESERVED;
                if (k->pos_mask || k->sel) return SWC_E_RESERVED;
                if (s->stages[k->stage].type != SWC_ST_GROUPS || !qfph_ok(s, k->league) || k->rank_lo < 1 || k->rank_lo > 8 ||
                    k->rank_hi < 1 || k->rank_hi > 2 || k->count != 1) return SWC_E_RANGE;
                for (j = 0; j < s->nkoen; j++) {
                    const SwcKoen *o = &s->koen[j];
                    if (o->stage != k->stage) continue;
                    if (o->kind == SWC_KOEN_QFPH && o->league == k->league) { nq++; if (o->rank_lo > ntie) ntie = o->rank_lo; }
                    if (j > i && o->kind != SWC_KOEN_QFREAL) return SWC_E_RANGE;                 /* trailing: after every member row */
                    if (o->kind == SWC_KOEN_FIXED && o->from == k->from) return SWC_E_RANGE;      /* the real draw excluded R */
                    if (o->kind == SWC_KOEN_QFREAL) {
                        if (o->league != k->league) return SWC_E_RANGE;
                        if (j != i && (o->from == k->from || (o->rank_lo == k->rank_lo && o->rank_hi == k->rank_hi))) return SWC_E_RANGE;
                        seen |= 1u << ((o->rank_lo - 1u) * 2u + o->rank_hi - 1u);
                    }
                }
                if (!nq || k->rank_lo > ntie || seen != (1u << (2u * ntie)) - 1u) return SWC_E_RANGE;   /* ties 1..n, both sides each */
                continue;
            }
            if (k->sel > 7) {                                          /* EXCL / FILL (engine_min 4): RANK, `from` = a GROUPS stage */
                if (!v4 || k->kind != SWC_KOEN_RANK || !SWC_KOEN_EXCL(k->sel)) return SWC_E_RESERVED;
                if (k->league != 0xFFFF && k->league & 0x8000u) {      /* POF (engine_min 8): another spec's stored final_overall, winners only */
                    if (s->h.engine_min < SWC_VERSION_POF || k->sel & SWC_KOEN_F_FILL) return SWC_E_RESERVED;
                    if (k->from >= nstg || s->stages[k->from].type != SWC_ST_GROUPS || !xspec_ok(s, k->league, k->pos_mask) || k->rank_lo < 1 ||
                        k->rank_hi < k->rank_lo || k->rank_hi > SWC_STORED_FINAL_OVERALL_N || k->count < 1 || k->count > k->rank_hi - k->rank_lo + 1)
                        return SWC_E_RANGE;
                    continue;
                }
                if (k->from >= nstg || s->stages[k->from].type != SWC_ST_GROUPS || k->league >= s->ncomps || k->rank_lo < 1 ||
                    k->rank_hi < k->rank_lo || k->count < 1) return SWC_E_RANGE;
            } else if (k->kind == SWC_KOEN_POS) {
                if (k->from >= nstg) return SWC_E_RANGE;
                if (k->league != 0xFFFF || k->rank_lo || k->rank_hi || !k->pos_mask) return SWC_E_RESERVED;
            } else if (k->kind == SWC_KOEN_RANK) {
                if (k->from >= nrk || k->league >= s->ncomps || k->rank_lo < 1 || k->rank_hi < k->rank_lo) return SWC_E_RANGE;
            } else if (k->kind == SWC_KOEN_BEST) {
                if (k->from >= nstg || k->league >= nrk || k->rank_lo < 1 || k->rank_lo > 2 || !k->pos_mask || k->count < 1) return SWC_E_RANGE;
                if (k->rank_hi && !v7) return SWC_E_RESERVED;          /* BSKIP (engine_min 7): rank_hi = the s skipped */
                if (k->rank_hi + k->count > 64) return SWC_E_RANGE;
            } else if (k->kind == SWC_KOEN_WIN) {                      /* GAP-1 (engine_min 4) */
                if (!v4) return SWC_E_RESERVED;
                if (k->from > 5 || k->rank_lo < 1 || k->rank_hi < k->rank_lo || k->count != k->rank_hi - k->rank_lo + 1) return SWC_E_RANGE;
                if (k->league != 0xFFFF || k->pos_mask) return SWC_E_RESERVED;
            } else if (k->kind == SWC_KOEN_SKIP) {
                uint32_t w = 0, j;
                if (!v4) return SWC_E_RESERVED;
                if (k->rank_lo != 1 || k->count != 1) return SWC_E_RANGE;
                if (k->league != 0xFFFF || k->pos_mask || k->rank_hi) return SWC_E_RESERVED;
                for (j = 0; j < s->nkoen; j++) w += s->koen[j].stage == k->stage && s->koen[j].kind == SWC_KOEN_WIN && s->koen[j].sel == k->sel;
                if (w != 1) return SWC_E_RANGE;                       /* a SKIP names exactly one WIN selector of its stage */
            } else if (k->kind == SWC_KOEN_BAND) {                     /* GAP-10 (engine_min 5): places of a stored ranking of the previous edition */
                if (s->h.engine_min < SWC_VERSION_NT5) return SWC_E_RESERVED;
                if (k->from < 1 || k->from > SWC_STORED_MAX || k->rank_lo < 1 || k->rank_hi < k->rank_lo || k->rank_hi > SWC_STORED_FINAL_OVERALL_N ||
                    k->count != k->rank_hi - k->rank_lo + 1) return SWC_E_RANGE;
                if (k->league != 0xFFFF && k->league & 0x8000u) {        /* row 55: another spec's comp, the string "<spec>/<comp>" (swcc), an
                                                                    EARLIER edition only (add < 0) */
                    if (!xspec_ok(s, k->league, k->pos_mask)) return SWC_E_RANGE;
                } else if ((k->league != 0xFFFF && k->league >= s->ncomps) || !k->pos_mask) return SWC_E_RANGE;   /* (GAP-10 (a), MC 30/11: the source comp
                                                                    0xFFFF = this one, else a comp of the spec; pos_mask = the add, signed seasons, never 0) */
            } else if (k->kind == SWC_KOEN_FIXED) {
                if (k->rank_lo < 1 || k->count != 1) return SWC_E_RANGE;
                if (k->league != 0xFFFF || k->pos_mask || k->rank_hi) return SWC_E_RESERVED;
            } else {
                /* RESULT: league = the ranking that orders the winners / losers; 0xFFFF (engine_min 4, GAP-1b: the order is the draw's / the ranking's at build time, E2 reads none) */
                if (k->rank_lo == 3) {                                 /* GAP-7 (engine_min 6): the ranked byes of stage from (its round 0's RBYE), in rank order */
                    const SwcKodr *rb;
                    if (s->h.engine_min < SWC_VERSION_CI || k->league != 0xFFFF || k->pos_mask || k->rank_hi) return SWC_E_RESERVED;
                    if (k->from >= nstg || !(rb = rbye_of(s, s->stages[k->from].first_round)) || k->count != rb->b) return SWC_E_RANGE;
                    continue;
                }
                if (k->from >= nstg || (k->league >= nrk && !(v4 && k->league == 0xFFFF)) || k->rank_lo < 1 || k->rank_lo > 2 || k->count < 1) return SWC_E_RANGE;
                if (k->rank_hi) return SWC_E_RESERVED;
                /* pos_mask (engine_min 4, GAP-1b): the source stage's competition + 1 when it is NOT this stage's competition (the engine finds the source by (comp, stage)) */
                if (k->pos_mask && (!v4 || k->pos_mask > s->ncomps || k->from >= nstg || s->stages[k->from].comp != (uint32_t)k->pos_mask - 1u ||
                                    s->stages[k->stage].comp == s->stages[k->from].comp)) return SWC_E_RESERVED;
            }
        }
        for (i = 0; i < s->nkodr; i++) {
            const SwcKodr *d = &s->kodr[i];
            if (d->round >= s->nrounds || d->kind > SWC_KODR_RBYE) return SWC_E_RANGE;
            if (d->d) return SWC_E_RESERVED;
            if (d->kind == SWC_KODR_RBYE) {                            /* GAP-7 (engine_min 6): ranked byes on a knockout stage's round 0 */
                const SwcRound *r = &s->rounds[d->round];
                int k = round_stage(s, d->round);
                if (s->h.engine_min < SWC_VERSION_CI || d->idx & ~(uint32_t)SWC_RBYE_F_PATHS || d->a >> 8) return SWC_E_RESERVED;
                if (k < 0 || s->stages[k].first_round != d->round || rbye_of(s, d->round) != d || !d->a || !d->b || d->c > 1 ||
                    2u * r->ties + d->b != s->stages[k].teams || r->legs != 1 ||
                    ((d->idx & SWC_RBYE_F_PATHS) ? r->pairing != SWC_PAIR_PATHS || r->home != 3 : r->pairing != 3)) return SWC_E_RANGE;
            } else if (d->kind == SWC_KODR_RPOT) {                            /* engine_min 4, on a PATHS round 0 only */
                if (!v4) return SWC_E_RESERVED;
                if (d->idx > 3 || d->a > 7 || !d->b || d->c > 1 || paths_k(s, d->round) != 0) return SWC_E_RANGE;
            } else if (d->kind == SWC_KODR_DRAW) {
                if (d->a & ~(uint32_t)(SWC_KODR_F_DIFFGROUP | SWC_KODR_F_LEG1POT) || d->idx) return SWC_E_RESERVED;
                if ((d->a & SWC_KODR_F_LEG1POT) ? d->b >= d->c : d->b != 0xFFFF) return SWC_E_RANGE;
            } else if (d->kind == SWC_KODR_POT) {
                if (d->c || d->a >> 8 || d->b >> 8) return SWC_E_RESERVED;
            } else if (d->kind == SWC_KODR_THIRD) {
                if (d->idx || d->b || d->c) return SWC_E_RESERVED;
                if (d->a >= s->ndeci || !s->deci[d->a] || s->rounds[d->round].ties != 1) return SWC_E_RANGE;
            } else if (d->kind == SWC_KODR_TPAIR) {                  /* engine_min 4: a pair by group (WC 2030 R32) */
                if (!v4 || d->idx) return SWC_E_RESERVED;
                if ((d->a & 0xFF) > 7 || (d->a >> 8) > 11 || (d->b & 0xFF) > 7 || (d->c != 0xFF && d->c > 7)) return SWC_E_RANGE;
                if (d->c == 0xFF ? (d->b >> 8) > 11 : (d->b >> 8) != 0) return SWC_E_RANGE;
            } else if (d->kind == SWC_KODR_RPAIR) {
                if (d->c || (d->a & 0xFF) > 7 || (d->b & 0xFF) > 7 || !(d->a >> 8) || !(d->b >> 8)) return SWC_E_RESERVED;
            } else if (d->c) return SWC_E_RESERVED;
        }
        for (i = 0; i < s->nnrnk; i++) {
            const SwcNrnk *r = &s->nrnk[i];
            if (r->kind > SWC_NRNK_BSRC) return SWC_E_RANGE;
            if (r->kind == SWC_NRNK_HEAD) {
                if ((r->a & ~(uint32_t)(SWC_NRNK_F_EXCL | SWC_NRNK_F_ALWAYS)) || r->b >> 8 || r->d) return SWC_E_RESERVED;
                if ((r->a & SWC_NRNK_F_EXCL) ? r->c < 1 || r->c > 8 : r->c != 0) return SWC_E_RANGE;   /* vs_position */
            }
            else if (r->kind == SWC_NRNK_CRIT) { if (r->b || r->c || r->d) return SWC_E_RESERVED; }
            else if (r->kind == SWC_NRNK_LEAGUE) { if (r->a >= s->ncomps) return SWC_E_RANGE; if (r->b || r->c || r->d) return SWC_E_RESERVED; }
            else if (r->kind == SWC_NRNK_BAND) {
                if ((r->a & 0xFF) < 1 || (r->a >> 8) < (r->a & 0xFF)) return SWC_E_RANGE;
                if (r->c || r->d) return SWC_E_RESERVED;
            } else {
                if (r->a > SWC_BSRC_GROUP_POS) return SWC_E_RANGE;
                if (r->a == SWC_BSRC_GROUP_POS) { if (r->b >= s->ncomps) return SWC_E_RANGE; if (r->c >> 8 || !r->c || (r->d >> 8) > 2) return SWC_E_RESERVED; }
                else { if (r->b >= nstg) return SWC_E_RANGE; if (r->c || r->d) return SWC_E_RESERVED; }
            }
        }
    }
    for (i = 0; i < s->nnded; i++) {                                   /* deductions: a nations competition, 1..99 points */
        const SwcNded *d = &s->nded[i];
        if (d->comp >= s->ncomps || !(s->comps[d->comp].flags & SWC_CF_NATIONS) || d->points < 1 || d->points > 99) return SWC_E_RANGE;
        if (d->pad) return SWC_E_RESERVED;
    }
    for (i = 0; i < s->noutc; i++)
        if (s->outc[i].stage >= s->nstages || (s->outc[i].target < 0xFFFE && s->outc[i].target >= s->ncomps))
            return SWC_E_TRUNC;
    {                                                                  /* rank ranges (bounds only; overlaps are swcc's) */
        uint32_t nrk = 0;
        for (i = 0; i < s->nnrnk; i++) if (s->nrnk[i].kind == SWC_NRNK_HEAD) nrk++;
        for (i = 0; i < s->nornk; i++) {
            const SwcOutRank *r = &s->ornk[i];
            const SwcOutcome *o;
            if (r->outc >= s->noutc || (i && r->outc <= s->ornk[i - 1].outc) || r->ranking >= nrk || r->rank_lo < 1 || r->rank_hi < r->rank_lo) return SWC_E_RANGE;
            if (r->pad) return SWC_E_RESERVED;
            o = &s->outc[r->outc];
            if (s->stages[o->stage].type != SWC_ST_GROUPS || o->from != o->to || o->from < 1 || o->from > 127 || r->rank_hi > s->stages[o->stage].groups) return SWC_E_RANGE;
        }
        int pinmax = -1;                                               /* the highest pin pot of the current stage */
        for (i = 0; i < s->nnpot; i++) {                               /* draw pots (bounds only; sizes and order are swcc's) */
            const SwcPot *q = &s->npot[i];
            int same = i && s->npot[i - 1].stage == q->stage, ty;
            if (q->pad || (q->flags & ~31u)) return SWC_E_RESERVED;
            if (q->flags & SWC_POT_STORED) {                           /* GAP-10 (engine_min 5): a stored kind of the previous edition, alone */
                if (s->h.engine_min < SWC_VERSION_NT5) return SWC_E_RESERVED;
                if (q->flags != SWC_POT_STORED || q->ref < 1 || q->ref > SWC_STORED_MAX) return SWC_E_RANGE;
            }
            if (q->stage >= s->nstages || (i && q->stage < s->npot[i - 1].stage)) return SWC_E_RANGE;
            if (!same) pinmax = -1;
            if (q->flags & SWC_POT_PIN) {                              /* a pin: alone, size 1, before the stage's other rows */
                if (q->flags != SWC_POT_PIN || q->size != 1 || (same && !(s->npot[i - 1].flags & SWC_POT_PIN))) return SWC_E_RANGE;
                if (q->pot > pinmax) pinmax = q->pot;
                if (i + 1 >= s->nnpot || s->npot[i + 1].stage != q->stage) return SWC_E_RANGE;   /* pins alone: no row cuts the stage */
            } else {
                if (same && !(s->npot[i - 1].flags & SWC_POT_PIN) && q->pot < s->npot[i - 1].pot) return SWC_E_RANGE;
                if ((i + 1 >= s->nnpot || s->npot[i + 1].stage != q->stage) && pinmax > (int)q->pot) return SWC_E_RANGE;   /* a pin past the last row's pot */
            }
            ty = s->stages[q->stage].type;
            if (ty != SWC_ST_GROUPS && ty != SWC_ST_LEAGUE_PHASE) return SWC_E_RANGE;
            if (q->flags & SWC_POT_PRE) {
                if ((q->flags & ~(unsigned)SWC_POT_PRE) || q->ref >= s->nstages || (s->stages[q->ref].type != SWC_ST_KNOCKOUT && s->stages[q->ref].type != SWC_ST_PLAYOFF)) return SWC_E_RANGE;
                if (i + 1 >= s->nnpot || s->npot[i + 1].stage != q->stage || !(s->npot[i + 1].flags & SWC_POT_TIER)) return SWC_E_RANGE;
            } else if (!(q->flags & (SWC_POT_PIN | SWC_POT_STORED)) && ((q->flags & SWC_POT_FIFA) ? q->ref != 0 : q->ref >= nrk)) return SWC_E_RANGE;
            if ((q->flags & SWC_POT_TIER) && (!same || !q->size || !(s->npot[i - 1].flags & SWC_POT_PRE))) return SWC_E_RANGE;   /* TIER completes a PRE */
        }
        for (i = 0; i < s->nngdr; i++) {                               /* group draw rules (bounds; the rules' sense is swcc's) */
            const SwcGdr *q = &s->ngdr[i];
            if (q->stage >= s->nstages || (i && q->stage < s->ngdr[i - 1].stage)) return SWC_E_RANGE;
            if (s->stages[q->stage].type != SWC_ST_GROUPS) {           /* the clashes of a PATHS draw (engine_min 4) */
                if (s->h.engine_min < SWC_VERSION_NT4) return SWC_E_RESERVED;
                if (q->kind != SWC_GDR_PAIR || q->a || !s->stages[q->stage].nrounds || paths_k(s, s->stages[q->stage].first_round) != 0) return SWC_E_RANGE;
            }
            if (q->kind == SWC_GDR_CAP) {
                if (!q->x || q->y || q->lo > q->hi || q->hi >= s->stages[q->stage].groups) return SWC_E_RANGE;
            } else if (q->kind == SWC_GDR_PAIR) {
                if (q->x == q->y || q->lo || q->hi) return SWC_E_RANGE;
            } else if (q->kind == SWC_GDR_TAG) {
                if (q->a < 3 || q->a > 7 || q->y || q->lo || q->hi) return SWC_E_RANGE;
            } else if (q->kind == SWC_GDR_HOME || q->kind == SWC_GDR_SKIP || q->kind == SWC_GDR_FIRST) {   /* home_nations / qualify_skip (bounds; their sense: swcc / the adapter) */
                if (q->a || q->y || q->lo || q->hi) return SWC_E_RANGE;
            } else return SWC_E_RANGE;
        }
    }
    return SWC_OK;
}

const char *swc_str(const SwcSpec *s, uint32_t off) { return off < s->nstrs ? s->strs + off : ""; }

/* The slots of every nations competition must exist in the host's NT registry (nslots entries). */
SwcStatus swc_spec_check_nations(const SwcSpec *s, uint32_t nslots)
{
    uint32_t i;
    if (!s) return SWC_E_ARG;
    for (i = 0; i < s->nnatn; i++) if (s->natn[i] >= nslots) return SWC_E_NTREG;
    for (i = 0; i < s->nkodr; i++)
        if (s->kodr[i].kind == SWC_KODR_PAIR && (s->kodr[i].a >= nslots || s->kodr[i].b >= nslots)) return SWC_E_NTREG;
    for (i = 0; i < s->nkoen; i++) if ((s->koen[i].kind == SWC_KOEN_FIXED || s->koen[i].kind == SWC_KOEN_SKIP || s->koen[i].kind == SWC_KOEN_QFREAL) && s->koen[i].from >= nslots) return SWC_E_NTREG;
    for (i = 0; i < s->nnpot; i++) if ((s->npot[i].flags & SWC_POT_PIN) && s->npot[i].ref >= nslots) return SWC_E_NTREG;
    return SWC_OK;
}
