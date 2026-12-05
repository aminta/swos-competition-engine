/* Format reference tests: PCG32 against the PCG reference vectors, FNV-1a, arena, BE accessors, record layouts,
   the reader on the sample pack (aligned, at an odd address, byte-swapped = refused). */
#include "../format/swc_format.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails;
#define CHECK(x) do { if (!(x)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); fails++; } } while (0)

static void nations(const char *path)       /* a compiled nations spec: opens, slots checked against the registry size */
{
    static uint8_t mem2[8192];
    static uint8_t buf[8192];
    SwcArena a2;
    SwcSpec s;
    FILE *f = fopen(path, "rb");
    size_t n = f ? fread(buf, 1, sizeof buf, f) : 0;
    if (f) fclose(f);
    CHECK(n > 32);
    swc_init(&a2, mem2, sizeof mem2);
    CHECK(swc_spec_open(&s, buf, (uint32_t)n, &a2) == SWC_OK);
    CHECK(s.h.engine_min == SWC_VERSION_NT && s.ncomps == 1 && (s.comps[0].flags & SWC_CF_NATIONS) && s.nnatn >= 6 && s.nntcp == 1);
    CHECK(swc_spec_check_nations(&s, 6) == SWC_OK);
    CHECK(swc_spec_check_nations(&s, 5) == SWC_E_NTREG);              /* a slot past the registry: refused */
    buf[n - 1] ^= 0;                                                  /* (hash covers the body: a flip is E_HASH) */
    {
        uint8_t save = buf[n - 5];
        buf[n - 5] ^= 1;
        swc_init(&a2, mem2, sizeof mem2);
        CHECK(swc_spec_open(&s, buf, (uint32_t)n, &a2) != SWC_OK);
        buf[n - 5] = save;
    }
}


/* a compiled nations knockout spec: the KOEN / KODR / NRNK sections (MC's layout) open, and every refusal class holds */
static uint8_t kobuf[16384], kotmp[16384];
static uint32_t dir_find(const uint8_t *b, uint32_t tag, uint32_t *off, uint32_t *len, uint32_t *at)
{
    uint32_t i, nsect = SWC_BE_READ_U16(b + 14);
    for (i = 0; i < nsect; i++) {
        const uint8_t *e = b + 32 + i * 12;
        if (SWC_BE_READ_U32(e) == tag) { *off = SWC_BE_READ_U32(e + 4); *len = SWC_BE_READ_U32(e + 8); *at = 32 + i * 12; return 1; }
    }
    return 0;
}
static void rehash(uint8_t *b, uint32_t n)
{
    uint32_t body = 32u + SWC_BE_READ_U16(b + 14) * 12u;
    SWC_BE_WRITE_U32(b + 16, swc_fnv1a(b + body, n - body));
}
static SwcStatus open_ko(const uint8_t *b, uint32_t n)
{
    static uint8_t mem3[65536];
    SwcArena a3; SwcSpec s;
    swc_init(&a3, mem3, sizeof mem3);
    return swc_spec_open(&s, b, n, &a3);
}
static void ko(const char *path)
{
    static uint8_t mem3[65536];
    SwcArena a3; SwcSpec s;
    uint32_t n, off, len, at, i;
    FILE *f = fopen(path, "rb");
    n = f ? (uint32_t)fread(kobuf, 1, sizeof kobuf, f) : 0;
    if (f) fclose(f);
    CHECK(n > 32);
    swc_init(&a3, mem3, sizeof mem3);
    CHECK(swc_spec_open(&s, kobuf, n, &a3) == SWC_OK);
    CHECK(s.h.engine_min == SWC_VERSION_NT3 && s.nkoen == 3 && s.nkodr > 0 && s.nnrnk > 0);
    CHECK(s.nnded == 1 && s.nded[0].points == 3 && s.nrnk[0].c == 4);           /* the deduction + vs_position (append-only 22/11) */
    CHECK(swc_spec_check_nations(&s, 32) == SWC_OK && swc_spec_check_nations(&s, 1) == SWC_E_NTREG);
    for (i = 0; i < s.nkoen; i++) CHECK(s.koen[i].sel < 8);
    CHECK(s.koen[0].sel == 0 && s.koen[1].sel == 0 && s.koen[2].sel == 1);       /* sel = the selector's index in its stage */
    /* engine_min 2 with the sections: refused */
    memcpy(kotmp, kobuf, n); SWC_BE_WRITE_U16(kotmp + 6, SWC_VERSION_NT);
    CHECK(open_ko(kotmp, n) == SWC_E_RESERVED);
    /* a truncated row (length not a multiple of 12): refused */
    memcpy(kotmp, kobuf, n);
    CHECK(dir_find(kotmp, SWC_S_KODR, &off, &len, &at));
    SWC_BE_WRITE_U32(kotmp + at + 8, len - 1);
    CHECK(open_ko(kotmp, n) == SWC_E_TRUNC);
    /* every undefined bit must be 0: KOEN pad, KODR d, DRAW flag bit 2, NRNK CRIT b; NRNK HEAD c / NDED in range */
#define TWIN(TAG, ROW, OFFSET, VAL, WANT) do { memcpy(kotmp, kobuf, n); CHECK(dir_find(kotmp, TAG, &off, &len, &at)); \
        SWC_BE_WRITE_U16(kotmp + off + (ROW) * 12 + (OFFSET), VAL); rehash(kotmp, n); CHECK(open_ko(kotmp, n) == WANT); } while (0)
    TWIN(SWC_S_KOEN, 0, 6, 0x0001, SWC_E_RESERVED);                /* POS row: league must be 0xFFFF */
    TWIN(SWC_S_KODR, 0, 10, 1, SWC_E_RESERVED);                     /* d */
    TWIN(SWC_S_KODR, 0, 4, 4, SWC_E_RESERVED);                      /* DRAW flags bit 2 */
    TWIN(SWC_S_NRNK, 0, 8, 9, SWC_E_RANGE);                         /* HEAD c = vs_position: 1..8 with F_EXCL (MC 22/11) */
    TWIN(SWC_S_NRNK, 0, 8, 0, SWC_E_RANGE);                         /* ... never 0 with F_EXCL */
    TWIN(SWC_S_NDED, 0, 4, 0, SWC_E_RANGE);                         /* NDED points 0 */
    TWIN(SWC_S_NDED, 0, 6, 1, SWC_E_RESERVED);                      /* NDED pad */
    TWIN(SWC_S_NDED, 0, 0, 0x7FFF, SWC_E_RANGE);                    /* NDED comp */
    TWIN(SWC_S_NRNK, 1, 6, 1, SWC_E_RESERVED);                      /* CRIT b */
    /* an index out of range */
    TWIN(SWC_S_KOEN, 0, 0, 0x7FFF, SWC_E_RANGE);                    /* stage */
    TWIN(SWC_S_KODR, 0, 0, 0x7FFF, SWC_E_RANGE);                    /* round */
    TWIN(SWC_S_NRNK, 0, 0, 0, SWC_OK);                              /* (sanity: ranking 0 is the real one) */
#undef TWIN
    /* ORNK (append-only 23/11): 8-byte rows; bounds the reader keeps (overlaps are swcc's) */
    CHECK(s.nornk == 2 && s.ornk[0].rank_lo == 1 && s.ornk[0].rank_hi == 1 && s.ornk[1].rank_lo == 2 && s.ornk[1].rank_hi == 2);
    CHECK(s.ornk[1].outc == s.ornk[0].outc + 1 && s.outc[s.ornk[0].outc].from == 2 && s.stages[s.outc[s.ornk[0].outc].stage].type == SWC_ST_GROUPS);
#define TWIN8(ROW, OFFSET, VAL, WANT) do { memcpy(kotmp, kobuf, n); CHECK(dir_find(kotmp, SWC_S_ORNK, &off, &len, &at)); \
        SWC_BE_WRITE_U16(kotmp + off + (ROW) * 8 + (OFFSET), VAL); rehash(kotmp, n); CHECK(open_ko(kotmp, n) == WANT); } while (0)
    TWIN8(0, 6, 1, SWC_E_RESERVED);                                 /* pad */
    TWIN8(0, 4, 0x7FFF, SWC_E_RANGE);                               /* ranking */
    TWIN8(0, 0, 0x7FFF, SWC_E_RANGE);                               /* outc */
    TWIN8(1, 0, s.ornk[0].outc, SWC_E_RANGE);                       /* two rows of one outcome / not ascending */
    TWIN8(0, 2, 0x0201, SWC_E_RANGE);                               /* rank_lo > rank_hi */
    TWIN8(0, 2, 0x0003, SWC_E_RANGE);                               /* rank_lo 0 */
    TWIN8(0, 2, 0x0105, SWC_E_RANGE);                               /* rank_hi 5 > the stage's 4 groups */
    TWIN8(0, 0, 0, SWC_OK);                                         /* (sanity: OUTC 0 = nt.l.a position 1, also a groups row) */
    TWIN8(1, 0, s.noutc - 2, SWC_E_RANGE);                          /* nt.po's OUTC row (the one before nt.eq's): a knockout, not GROUPS */
#undef TWIN8
    /* NPOT (append-only 23/11): 8-byte rows {stage, pot, size, flags, pad, ref}; a PIN (Gold Cup 2027: FRA into pot 1) first, then
       PRE (ref = a knock-out stage) + TIER + rest */
    CHECK(s.nnpot == 4 && s.npot[0].flags == SWC_POT_PIN && s.npot[0].pot == 1 && s.npot[0].size == 1 && s.npot[0].ref < 0x400);
    CHECK(s.npot[1].flags == SWC_POT_PRE && s.npot[2].flags == SWC_POT_TIER && s.npot[2].size == 4 && s.npot[3].pot == 1 && !s.npot[3].size);
    CHECK(s.stages[s.npot[1].ref].type == SWC_ST_PLAYOFF && s.npot[3].ref == 0 && s.stages[s.npot[3].stage].type == SWC_ST_GROUPS);
#define TWINP(ROW, OFFSET, VAL, WANT) do { memcpy(kotmp, kobuf, n); CHECK(dir_find(kotmp, SWC_S_NPOT, &off, &len, &at)); \
        SWC_BE_WRITE_U16(kotmp + off + (ROW) * 8 + (OFFSET), VAL); rehash(kotmp, n); CHECK(open_ko(kotmp, n) == WANT); } while (0)
    TWINP(1, 4, 0x0101, SWC_E_RESERVED);                            /* pad */
    TWINP(3, 4, 0x1000, SWC_E_RESERVED);                            /* flags bit 4 (STORED) under engine_min 5 */
    TWINP(3, 4, 0x2000, SWC_E_RESERVED);                            /* flags bit 5 */
#define TWINP5(ROW, OFFSET, VAL, REF, WANT) do { memcpy(kotmp, kobuf, n); CHECK(dir_find(kotmp, SWC_S_NPOT, &off, &len, &at)); \
        SWC_BE_WRITE_U16(kotmp + off + (ROW) * 8 + (OFFSET), VAL); SWC_BE_WRITE_U16(kotmp + off + (ROW) * 8 + 6, REF); \
        SWC_BE_WRITE_U16(kotmp + 6, SWC_VERSION_NT5); rehash(kotmp, n); CHECK(open_ko(kotmp, n) == WANT); } while (0)
    TWINP5(3, 4, 0x1000, 1, SWC_OK);                                /* STORED (GAP-10, engine_min 5): ref = stored kind 1 */
    TWINP5(3, 4, 0x1000, 2, SWC_E_RANGE);                           /* STORED: kind 2 not in the registry */
    TWINP5(3, 4, 0x1000, 0, SWC_E_RANGE);                           /* STORED: kind 0 */
    TWINP5(3, 4, 0x1400, 1, SWC_E_RANGE);                           /* STORED + FIFA */
    TWINP(3, 0, 0x7FFF, SWC_E_RANGE);                               /* stage */
    TWINP(3, 0, 0, SWC_E_RANGE);                                    /* stage 0 = nt.l.a's: rows not ascending */
    TWINP(3, 6, 0x7FFF, SWC_E_RANGE);                               /* ranking */
    memcpy(kotmp, kobuf, n); CHECK(dir_find(kotmp, SWC_S_NPOT, &off, &len, &at));   /* FIFA with ref != 0 */
    SWC_BE_WRITE_U16(kotmp + off + 3 * 8 + 4, 0x0400); SWC_BE_WRITE_U16(kotmp + off + 3 * 8 + 6, 1); rehash(kotmp, n); CHECK(open_ko(kotmp, n) == SWC_E_RANGE);
    TWINP(1, 6, s.npot[3].stage, SWC_E_RANGE);                      /* PRE ref = a groups stage, not knock-out */
    TWINP(2, 4, 0x0000, SWC_E_RANGE);                               /* PRE not followed by TIER */
    TWINP(1, 4, 0x0300, SWC_E_RANGE);                               /* PRE + TIER together */
    TWINP(2, 2, 0x0000, SWC_E_RANGE);                               /* TIER size 0 */
    TWINP(2, 2, 0x0204, SWC_E_RANGE);                               /* TIER pot 2, then the rest's pot 1: pots go down */
    TWINP(3, 4, 0x0400, SWC_OK);                                    /* (sanity: FIFA with ref 0 = the game's FIFA ranking) */
    TWINP(3, 4, 0x0800, SWC_E_RANGE);                               /* PIN after the stage's other rows */
    TWINP(0, 4, 0x0900, SWC_E_RANGE);                               /* PIN + PRE together */
    TWINP(0, 4, 0x0C00, SWC_E_RANGE);                               /* PIN + FIFA together */
    TWINP(0, 2, 0x0102, SWC_E_RANGE);                               /* PIN size 2 */
    TWINP(0, 2, 0x0001, SWC_OK);                                    /* (sanity: a PIN's pot may be any, before the rows' pot 0) */
    TWINP(0, 2, 0x0201, SWC_E_RANGE);                               /* a PIN into pot 2, past the stage's last row (pot 1) */
    memcpy(kotmp, kobuf, n); CHECK(dir_find(kotmp, SWC_S_NPOT, &off, &len, &at));   /* PRE -> a FIFA row: the TIER after it follows no PRE */
    SWC_BE_WRITE_U16(kotmp + off + 8 + 4, 0x0400); SWC_BE_WRITE_U16(kotmp + off + 8 + 6, 0); rehash(kotmp, n); CHECK(open_ko(kotmp, n) == SWC_E_RANGE);
    memcpy(kotmp, kobuf, n); CHECK(dir_find(kotmp, SWC_S_NPOT, &off, &len, &at));   /* a stage of PIN rows only (rows 1-3 = PINs) */
    { int j; for (j = 1; j < 4; j++) { SWC_BE_WRITE_U16(kotmp + off + j * 8 + 2, 0x0101); SWC_BE_WRITE_U16(kotmp + off + j * 8 + 4, 0x0800); SWC_BE_WRITE_U16(kotmp + off + j * 8 + 6, (uint16_t)(10 + j)); } }
    rehash(kotmp, n); CHECK(open_ko(kotmp, n) == SWC_E_RANGE);
    memcpy(kotmp, kobuf, n); CHECK(dir_find(kotmp, SWC_S_NPOT, &off, &len, &at));   /* PIN ref = a nation slot past the registry */
    SWC_BE_WRITE_U16(kotmp + off + 6, 0x7FFF); rehash(kotmp, n); CHECK(open_ko(kotmp, n) == SWC_OK);   /* (bounds are the registry's: */
    { static uint8_t m4[65536]; SwcArena a4; SwcSpec t; swc_init(&a4, m4, sizeof m4);
      CHECK(swc_spec_open(&t, kotmp, n, &a4) == SWC_OK && swc_spec_check_nations(&t, 0x400) == SWC_E_NTREG); }   /* check_nations) */
#undef TWINP
    /* NGDR (append-only 23/11): 10-byte rows {stage, kind, a, lo, hi, x, y}; nt.eq's group_draw = CAP 0 (range A for qf_winner -> never B),
       CAP 1 on B, PAIR clash, 2 PAIR travel, 2 TAG (winter), CAP winter */
    CHECK(s.nngdr == 8 && s.ngdr[0].kind == SWC_GDR_CAP && !s.ngdr[0].a && s.ngdr[0].lo == 1 && s.ngdr[0].hi == 1 && s.ngdr[0].x == 1);
    CHECK(s.ngdr[1].a == 1 && s.ngdr[1].x == 6 && s.ngdr[2].kind == SWC_GDR_PAIR && !s.ngdr[2].a && s.ngdr[3].a == 1 && s.ngdr[4].a == 1);
    CHECK(s.ngdr[5].kind == SWC_GDR_TAG && s.ngdr[5].a == 3 && s.ngdr[7].kind == SWC_GDR_CAP && s.ngdr[7].x == 8 && s.ngdr[7].hi == 1);
    CHECK(s.ngdr[0].stage == s.npot[1].stage && s.ngdr[7].stage == s.npot[1].stage);
#define TWING(ROW, OFFSET, VAL, WANT) do { memcpy(kotmp, kobuf, n); CHECK(dir_find(kotmp, SWC_S_NGDR, &off, &len, &at)); \
        SWC_BE_WRITE_U16(kotmp + off + (ROW) * 10 + (OFFSET), VAL); rehash(kotmp, n); CHECK(open_ko(kotmp, n) == WANT); } while (0)
    TWING(0, 0, 0x7FFF, SWC_E_RANGE);                               /* stage */
    TWING(7, 0, 0, SWC_E_RANGE);                                    /* stage 0 = nt.l.a's: rows not ascending */
    TWING(0, 2, 0x0400, SWC_E_RANGE);                               /* kind 4 */
    TWING(0, 2, 0x0000, SWC_E_RANGE);                               /* kind 0 */
    TWING(0, 4, 0x0102, SWC_E_RANGE);                               /* CAP hi 2 >= the stage's 2 groups */
    TWING(0, 4, 0x0100, SWC_E_RANGE);                               /* CAP lo 1 > hi 0 */
    TWING(0, 6, 0x0000, SWC_E_RANGE);                               /* CAP x 0 (no class) */
    TWING(0, 8, 0x0001, SWC_E_RANGE);                               /* CAP y != 0 */
    TWING(2, 8, s.ngdr[2].x, SWC_E_RANGE);                          /* PAIR x == y */
    TWING(2, 4, 0x0001, SWC_E_RANGE);                               /* PAIR hi != 0 */
    TWING(5, 2, 0x0302, SWC_E_RANGE);                               /* TAG bit 2 (the engine's) */
    TWING(5, 2, 0x0308, SWC_E_RANGE);                               /* TAG bit 8 */
    TWING(5, 8, 0x0001, SWC_E_RANGE);                               /* TAG y != 0 */
    TWING(0, 4, 0x0000, SWC_OK);                                    /* (sanity: CAP over group A only) */
#undef TWING
}

/* WC26 European play-offs (engine_min 4, MC GO 23/11): nt-po.json = nt-ko.json + nt.wpo (stage 5, rounds 3-4): KOEN RANK sel EXCL 1-2 + FILL
   with from = nt.eq:groups (stage 4), KODR RPOT x 4 on round 3, ROUN pairing PATHS on rounds 3 / 4, an NGDR clash on stage 5 */
static void po(const char *path)
{
    static uint8_t mem3[65536];
    SwcArena a3; SwcSpec s;
    uint32_t n, off, len, at, i, nr = 0;
    FILE *f = fopen(path, "rb");
    n = f ? (uint32_t)fread(kobuf, 1, sizeof kobuf, f) : 0;
    if (f) fclose(f);
    CHECK(n > 32);
    swc_init(&a3, mem3, sizeof mem3);
    CHECK(swc_spec_open(&s, kobuf, n, &a3) == SWC_OK);
    CHECK(s.h.engine_min == SWC_VERSION_NT4 && SWC_VERSION >= SWC_VERSION_NT4 && s.nkoen == 5 && s.nngdr == 9 && s.nrounds == 6);
    CHECK(s.koen[4].kind == SWC_KOEN_RANK && s.koen[4].sel == (1 | SWC_KOEN_F_FILL | 3 << 4) && SWC_KOEN_EXCL(s.koen[4].sel) == 3);
    CHECK(s.koen[4].from == 4 && s.stages[4].type == SWC_ST_GROUPS && s.koen[4].league == 0 && s.koen[4].rank_hi == 16 && s.koen[4].count == 2);
    for (i = 0; i < s.nkodr; i++) if (s.kodr[i].kind == SWC_KODR_RPOT) { CHECK(s.kodr[i].round == 4 && s.kodr[i].idx == nr && s.kodr[i].b == 1 && s.kodr[i].c == (nr == 3)); nr++; }
    CHECK(nr == 4 && s.rounds[4].pairing == SWC_PAIR_PATHS && s.rounds[5].pairing == SWC_PAIR_PATHS && s.rounds[4].ties == 2 && s.rounds[5].ties == 1);
    CHECK(s.ngdr[8].stage == 5 && s.ngdr[8].kind == SWC_GDR_PAIR && !s.ngdr[8].a && s.stages[5].first_round == 4);
    /* engine_min 3: every new value refused (ROUN PATHS first; then, with the pairings back to 0, the KOEN bits; then RPOT; then NGDR) */
    memcpy(kotmp, kobuf, n); SWC_BE_WRITE_U16(kotmp + 6, SWC_VERSION_NT3); rehash(kotmp, n); CHECK(open_ko(kotmp, n) == SWC_E_RESERVED);
    CHECK(dir_find(kotmp, SWC_S_ROUN, &off, &len, &at));
    kotmp[off + 4 * 8 + 6] = 0; kotmp[off + 5 * 8 + 6] = 0; rehash(kotmp, n); CHECK(open_ko(kotmp, n) == SWC_E_RESERVED);   /* KOEN sel bits */
    CHECK(dir_find(kotmp, SWC_S_KOEN, &off, &len, &at));
    kotmp[off + 4 * 12 + 11] = 1; SWC_BE_WRITE_U16(kotmp + off + 4 * 12 + 4, 0); rehash(kotmp, n); CHECK(open_ko(kotmp, n) == SWC_E_RESERVED);   /* RPOT */
    { uint8_t v4[16384]; memcpy(v4, kotmp, n); SWC_BE_WRITE_U16(v4 + 6, SWC_VERSION_NT4); rehash(v4, n); CHECK(open_ko(v4, n) == SWC_E_RANGE); }   /* (RPOT off PATHS) */
#define TWIN(TAG, RS, ROW, OFFSET, VAL, WANT) do { memcpy(kotmp, kobuf, n); CHECK(dir_find(kotmp, TAG, &off, &len, &at)); \
        SWC_BE_WRITE_U16(kotmp + off + (ROW) * (RS) + (OFFSET), VAL); rehash(kotmp, n); CHECK(open_ko(kotmp, n) == WANT); } while (0)
    TWIN(SWC_S_KOEN, 12, 4, 10, 0x0208, SWC_E_RESERVED);            /* FILL without EXCL */
    TWIN(SWC_S_KOEN, 12, 4, 2, 0x0001, SWC_E_RESERVED);             /* EXCL on a POS row */
    TWIN(SWC_S_KOEN, 12, 4, 4, 2, SWC_E_RANGE);                     /* EXCL from = nt.ko:qf, not a GROUPS stage */
    TWIN(SWC_S_KOEN, 12, 4, 4, 0x7FFF, SWC_E_RANGE);                /* EXCL from out of range */
    TWIN(SWC_S_KOEN, 12, 4, 6, 0x7FFF, SWC_E_RANGE);                /* league */
    TWIN(SWC_S_KOEN, 12, 4, 8, 0x0201, SWC_E_RANGE);                /* rank_lo > rank_hi */
    TWIN(SWC_S_KOEN, 12, 4, 4, 0, SWC_OK);                          /* (sanity: nt.l.a:league is a GROUPS stage too) */
    TWIN(SWC_S_KODR, 12, 7, 2, 0x0504, SWC_E_RANGE);                /* RPOT idx 4 */
    TWIN(SWC_S_KODR, 12, 7, 4, 8, SWC_E_RANGE);                     /* RPOT selector 8 */
    TWIN(SWC_S_KODR, 12, 7, 6, 0, SWC_E_RANGE);                     /* RPOT size 0 */
    TWIN(SWC_S_KODR, 12, 7, 8, 2, SWC_E_RANGE);                     /* RPOT source 2 */
    TWIN(SWC_S_KODR, 12, 7, 10, 1, SWC_E_RESERVED);                 /* RPOT d */
    TWIN(SWC_S_KODR, 12, 7, 0, 5, SWC_E_RANGE);                     /* RPOT on round 1 of the paths */
    TWIN(SWC_S_KODR, 12, 7, 0, 2, SWC_E_RANGE);                     /* RPOT on a seeded round */
    TWIN(SWC_S_KODR, 12, 7, 2, 0x0700, SWC_E_RESERVED);             /* KODR kind 7 RBYE in a spec below engine_min 6 (GAP-7) */
    TWIN(SWC_S_KODR, 12, 7, 2, 0x0800, SWC_E_RANGE);                /* KODR kind 8 */
#define TPAIR_ROW(A, B, C, WANT, V3) do { memcpy(kotmp, kobuf, n); CHECK(dir_find(kotmp, SWC_S_KODR, &off, &len, &at)); \
        SWC_BE_WRITE_U16(kotmp + off + 7 * 12 + 2, 0x0600); SWC_BE_WRITE_U16(kotmp + off + 7 * 12 + 4, A); SWC_BE_WRITE_U16(kotmp + off + 7 * 12 + 6, B); \
        SWC_BE_WRITE_U16(kotmp + off + 7 * 12 + 8, C); SWC_BE_WRITE_U16(kotmp + off + 7 * 12 + 10, 0); \
        if (V3) SWC_BE_WRITE_U16(kotmp + 6, SWC_VERSION_NT3); rehash(kotmp, n); CHECK(open_ko(kotmp, n) == WANT); } while (0)
    /* KODR TPAIR (WC 2030 R32, engine_min 4): a / b = selector | group << 8, c = 0xFF both named / 0..7 the Annex C slot (b = the thirds' selector) */
    TPAIR_ROW(0x0300, 0x0001, 3, SWC_OK, 0);                          /* the winner of group D v the third of slot 3 */
    TPAIR_ROW(0x0300, 0x0101, 0x00FF, SWC_OK, 0);                     /* both sides named (selector 1, group 1) */
    TPAIR_ROW(0x0300, 0x0001, 8, SWC_E_RANGE, 0);                     /* slot 8 */
    TPAIR_ROW(0x0C00, 0x0001, 3, SWC_E_RANGE, 0);                     /* group index 12 */
    TPAIR_ROW(0x0300, 0x0201, 3, SWC_E_RANGE, 0);                     /* a third slot with b's group set */
    TPAIR_ROW(0x0300, 0x0C01, 0x00FF, SWC_E_RANGE, 0);                /* b group 12 */
    TPAIR_ROW(0x0300, 0x0001, 3, SWC_E_RESERVED, 1);                  /* engine_min 3 */
#define KROW(KIND, POS, FROM, LEAGUE, LO, HI, CNT, SEL, V3) do { memcpy(kotmp, kobuf, n); CHECK(dir_find(kotmp, SWC_S_KOEN, &off, &len, &at)); \
        kotmp[off + 4 * 12 + 2] = KIND; kotmp[off + 4 * 12 + 3] = POS; SWC_BE_WRITE_U16(kotmp + off + 4 * 12 + 4, FROM); SWC_BE_WRITE_U16(kotmp + off + 4 * 12 + 6, LEAGUE); \
        kotmp[off + 4 * 12 + 8] = LO; kotmp[off + 4 * 12 + 9] = HI; kotmp[off + 4 * 12 + 10] = CNT; kotmp[off + 4 * 12 + 11] = SEL; \
        if (V3) SWC_BE_WRITE_U16(kotmp + 6, SWC_VERSION_NT3); rehash(kotmp, n); } while (0)
    /* KOEN WIN (GAP-1, engine_min 4): the window lo..hi of a confederation's ranking, count = hi - lo + 1 (row 4 rewritten; SKIP needs a WIN row of its selector in its stage, so alone it is refused) */
    KROW(SWC_KOEN_WIN, 0, 3, 0xFFFF, 14, 35, 22, 0, 0); CHECK(open_ko(kotmp, n) == SWC_OK);
    KROW(SWC_KOEN_WIN, 0, 6, 0xFFFF, 14, 35, 22, 0, 0); CHECK(open_ko(kotmp, n) == SWC_E_RANGE);          /* confederation 6 */
    KROW(SWC_KOEN_WIN, 0, 3, 0xFFFF, 0, 35, 36, 0, 0); CHECK(open_ko(kotmp, n) == SWC_E_RANGE);           /* window from 0 */
    KROW(SWC_KOEN_WIN, 0, 3, 0xFFFF, 35, 14, 1, 0, 0); CHECK(open_ko(kotmp, n) == SWC_E_RANGE);           /* hi < lo */
    KROW(SWC_KOEN_WIN, 0, 3, 0xFFFF, 14, 35, 21, 0, 0); CHECK(open_ko(kotmp, n) == SWC_E_RANGE);          /* count off by one */
    KROW(SWC_KOEN_WIN, 1, 3, 0xFFFF, 14, 35, 22, 0, 0); CHECK(open_ko(kotmp, n) == SWC_E_RESERVED);       /* pos_mask */
    KROW(SWC_KOEN_WIN, 0, 3, 0, 14, 35, 22, 0, 0); CHECK(open_ko(kotmp, n) == SWC_E_RESERVED);            /* league */
    KROW(SWC_KOEN_WIN, 0, 3, 0xFFFF, 14, 35, 22, 0, 1); CHECK(open_ko(kotmp, n) == SWC_E_RESERVED);       /* engine_min 3 */
    KROW(SWC_KOEN_SKIP, 0, 5, 0xFFFF, 1, 0, 1, 0, 0); CHECK(open_ko(kotmp, n) == SWC_E_RANGE);            /* a SKIP with no WIN selector */
    KROW(SWC_KOEN_BAND, 0xFE, 1, 0xFFFF, 1, 18, 18, 0, 0); CHECK(open_ko(kotmp, n) == SWC_E_RESERVED);    /* BAND under engine_min 5 */
    KROW(10, 0, 5, 0xFFFF, 1, 0, 1, 0, 0); CHECK(open_ko(kotmp, n) == SWC_E_RANGE);                        /* KOEN kind 10 */
    KROW(SWC_KOEN_QFREAL, 0, 0, 0x8000, 1, 1, 1, 0, 0); CHECK(open_ko(kotmp, n) == SWC_E_RESERVED);     /* QFREAL under engine_min 10 (MC 440) */
    KROW(SWC_KOEN_QFPH, 0, 0, 0x8000, 1, 1, 1, 0, 0); CHECK(open_ko(kotmp, n) == SWC_E_RESERVED);       /* QFPH under engine_min 9 (MC 388) */
    /* KOEN BAND (GAP-10, engine_min 5): places lo..hi of a stored kind of a relative edition (pos_mask = signed add, never 0; league = source comp, 0xFFFF = this one), count = hi - lo + 1, hi <= 54 */
#define V5() do { SWC_BE_WRITE_U16(kotmp + 6, SWC_VERSION_NT5); rehash(kotmp, n); } while (0)
    KROW(SWC_KOEN_BAND, 0xFE, 1, 0xFFFF, 1, 18, 18, 0, 0); V5(); CHECK(open_ko(kotmp, n) == SWC_OK);
    KROW(SWC_KOEN_BAND, 0xFE, 1, 0xFFFF, 37, 54, 18, 0, 0); V5(); CHECK(open_ko(kotmp, n) == SWC_OK);         /* league D's band */
    KROW(SWC_KOEN_BAND, 0xFE, 2, 0xFFFF, 1, 18, 18, 0, 0); V5(); CHECK(open_ko(kotmp, n) == SWC_E_RANGE);     /* stored kind 2: not in the registry */
    KROW(SWC_KOEN_BAND, 0xFE, 0, 0xFFFF, 1, 18, 18, 0, 0); V5(); CHECK(open_ko(kotmp, n) == SWC_E_RANGE);     /* stored kind 0 */
    KROW(SWC_KOEN_BAND, 0xFE, 1, 0xFFFF, 38, 55, 18, 0, 0); V5(); CHECK(open_ko(kotmp, n) == SWC_E_RANGE);    /* past place 54 */
    KROW(SWC_KOEN_BAND, 0xFE, 1, 0xFFFF, 1, 18, 17, 0, 0); V5(); CHECK(open_ko(kotmp, n) == SWC_E_RANGE);     /* count off by one */
    KROW(SWC_KOEN_BAND, 0xFE, 1, 0xFFFF, 0, 18, 19, 0, 0); V5(); CHECK(open_ko(kotmp, n) == SWC_E_RANGE);     /* place 0 */
    KROW(SWC_KOEN_BAND, 0x02, 1, 0xFFFF, 1, 18, 18, 0, 0); V5(); CHECK(open_ko(kotmp, n) == SWC_OK);       /* add +2: a later edition (cross-comp) */
    KROW(SWC_KOEN_BAND, 0, 1, 0xFFFF, 1, 18, 18, 0, 0); V5(); CHECK(open_ko(kotmp, n) == SWC_E_RANGE);      /* add 0: its own running edition (MC 30/11) */
    KROW(SWC_KOEN_BAND, 0xFE, 1, 0, 1, 18, 18, 0, 0); V5(); CHECK(open_ko(kotmp, n) == SWC_OK);           /* source comp 0 (rank:<comp>@<add>) */
    KROW(SWC_KOEN_BAND, 0xFE, 1, 0xFFFE, 1, 18, 18, 0, 0); V5(); CHECK(open_ko(kotmp, n) == SWC_E_RANGE);    /* source comp past ncomps */
    KROW(SWC_KOEN_BAND, 0xFE, 1, 5, 1, 18, 18, 0, 0); V5(); CHECK(open_ko(kotmp, n) == SWC_OK);            /* source comp 5: the last of the KO sample's 6 */
    KROW(SWC_KOEN_BAND, 0xFE, 1, 6, 1, 18, 18, 0, 0); V5(); CHECK(open_ko(kotmp, n) == SWC_E_RANGE);       /* source comp 6 = ncomps: one past */
    TWIN(SWC_S_ROUN, 8, 4, 2, 0x0201, SWC_E_RANGE);                 /* PATHS legs 2 */
    TWIN(SWC_S_ROUN, 8, 4, 0, 3, SWC_E_RANGE);                      /* PATHS round 0 odd ties */
    TWIN(SWC_S_ROUN, 8, 5, 0, 2, SWC_E_RANGE);                      /* PATHS round 1 != half of round 0 */
    TWIN(SWC_S_ROUN, 8, 4, 6, 0x0100, SWC_E_RANGE);                 /* round 1 PATHS after a seeded round 0 */
    TWIN(SWC_S_ROUN, 8, 2, 6, 0x0500, SWC_E_RANGE);                 /* PATHS on a round 1 (nt.po) after a seeded round 0 */
    TWIN(SWC_S_NGDR, 10, 8, 2, 0x0201, SWC_E_RANGE);                /* a travel pair on the paths stage */
    TWIN(SWC_S_NGDR, 10, 8, 2, 0x0100, SWC_E_RANGE);                /* a CAP on the paths stage */
    TWIN(SWC_S_NGDR, 10, 8, 0, 6, SWC_E_RANGE);                     /* stage out of range */
    memcpy(kotmp, kobuf, n); CHECK(dir_find(kotmp, SWC_S_NGDR, &off, &len, &at));      /* a clash on nt.po (no PATHS round 0): rows ordered, still refused */
    { CHECK(dir_find(kotmp, SWC_S_ROUN, &off, &len, &at)); kotmp[off + 4 * 8 + 6] = 1; kotmp[off + 5 * 8 + 6] = 1; }
    CHECK(dir_find(kotmp, SWC_S_KODR, &off, &len, &at));
    for (i = 7; i < 11; i++) { kotmp[off + i * 12 + 2] = SWC_KODR_PAIR; kotmp[off + i * 12 + 3] = (uint8_t)i; SWC_BE_WRITE_U16(kotmp + off + i * 12 + 8, 0); }
    rehash(kotmp, n); CHECK(open_ko(kotmp, n) == SWC_E_RANGE);
#undef TWIN
}

static void sample(const char *path);

int main(int argc, char **argv)
{
    /* pcg32-demo (pcg-c-basic): seed 42, sequence 54 */
    static const uint32_t ref[6] = { 0xa15c02b7, 0x7b47f409, 0xba1d3330, 0x83d2f293, 0xbfa4784b, 0xcbed606e };
    SwcRng r, r2;
    SwcArena a;
    static uint8_t mem[1024];
    uint8_t *p, *q;
    int i, hist[7] = { 0 };
    swc_rng_seed(&r, 42u, 54u);
    for (i = 0; i < 6; i++) CHECK(swc_rng_next(&r) == ref[i]);
    for (i = 0; i < 7000; i++) { uint32_t x = swc_rng_below(&r, 7); CHECK(x < 7); hist[x]++; }
    for (i = 0; i < 7; i++) CHECK(hist[i] > 850 && hist[i] < 1150);
    swc_rng_stream(&r, 1997, 1, swc_fnv1a("eng.fa-cup:ko", 13));
    swc_rng_stream(&r2, 1997, 1, swc_fnv1a("eng.fa-cup:ko", 13));
    CHECK(swc_rng_next(&r) == swc_rng_next(&r2));
    swc_rng_stream(&r2, 1997, 2, swc_fnv1a("eng.fa-cup:ko", 13));
    CHECK(swc_rng_next(&r) != swc_rng_next(&r2));
    /* FNV-1a 32 reference values */
    CHECK(swc_fnv1a("", 0) == 0x811c9dc5u);
    CHECK(swc_fnv1a("a", 1) == 0xe40c292cu);
    CHECK(swc_fnv1a("foobar", 6) == 0xbf9cf968u);
    /* arena */
    CHECK(swc_init(&a, mem, sizeof mem) == SWC_OK);
    p = swc_alloc(&a, 3);
    q = swc_alloc(&a, 8);
    CHECK(p && q && q - p == 4 && ((uintptr_t)q & 3) == 0);
    CHECK(swc_alloc(&a, 2000) == NULL);
    swc_reset(&a, 4);
    CHECK(a.used == 4 && a.peak == 12);
    /* spec reader rejections (big-endian header written byte by byte) */
    {
        static uint8_t buf[64];
        SwcSpec s;
        swc_init(&a, mem, sizeof mem);
        CHECK(swc_spec_open(&s, buf, 8, &a) == SWC_E_TRUNC);
        CHECK(swc_spec_open(&s, buf, sizeof buf, &a) == SWC_E_MAGIC);
        buf[0] = 'B'; buf[1] = 'C'; buf[2] = 'W'; buf[3] = 'S';          /* the S0 little-endian magic */
        CHECK(swc_spec_open(&s, buf, sizeof buf, &a) == SWC_E_MAGIC);
        SWC_BE_WRITE_U32(buf, SWC_MAGIC);
        CHECK(buf[0] == 'S' && buf[1] == 'W' && buf[2] == 'C' && buf[3] == 'B');
        SWC_BE_WRITE_U16(buf + 4, 1);                                     /* format 1 (S0, little-endian) */
        CHECK(swc_spec_open(&s, buf, sizeof buf, &a) == SWC_E_FORMAT);
        SWC_BE_WRITE_U16(buf + 4, SWC_FORMAT);
        SWC_BE_WRITE_U16(buf + 6, 0x7FFF);
        CHECK(swc_spec_open(&s, buf, sizeof buf, &a) == SWC_E_ENGINE);
    }
    /* BE accessors: independent of the host's byte order and of alignment */
    {
        static const uint8_t be[7] = { 0x00, 0x12, 0x34, 0x56, 0x78, 0x9a, 0xbc };
        uint8_t w[6];
        CHECK(SWC_BE_READ_U16(be + 1) == 0x1234 && SWC_BE_READ_U32(be + 1) == 0x12345678u && SWC_BE_READ_U32(be + 3) == 0x56789abcu);
        SWC_BE_WRITE_U32(w + 1, 0xdeadbeefu);
        CHECK(w[1] == 0xde && w[2] == 0xad && w[3] == 0xbe && w[4] == 0xef);
        CHECK(swc_layout_size(swc_layout(SWC_S_COMP)) == sizeof(SwcComp) && swc_layout_size(swc_layout(SWC_S_STAG)) == sizeof(SwcStage) &&
              swc_layout_size(swc_layout(SWC_S_NAME)) == sizeof(SwcName) && swc_layout_size(swc_layout(SWC_S_CLUB)) == sizeof(SwcClub) &&
              swc_layout_size(swc_layout(SWC_S_ROUN)) == sizeof(SwcRound) && swc_layout_size(swc_layout(SWC_S_OUTC)) == sizeof(SwcOutcome) &&
              swc_layout_size(SWC_LAYOUT_HEADER) == sizeof(SwcHeader) && swc_layout_size(SWC_LAYOUT_SECTION) == sizeof(SwcSection));
    }
    CHECK(swc_version() == SWC_VERSION);
    if (argc > 1) sample(argv[1]);
    if (argc > 2) nations(argv[2]);
    if (argc > 3) ko(argv[3]);
    if (argc > 4) po(argv[4]);
    printf("test_format: %s\n", fails ? "FAILED" : "all passed");
    return fails != 0;
}

static void sample(const char *path)
{
    static uint8_t raw[8192], odd[8193], sw[8192], mem[65536];
    FILE *f = fopen(path, "rb");
    uint32_t len, k;
    SwcArena a;
    SwcSpec s, t;
    if (!f) { printf("FAIL: %s\n", path); fails++; return; }
    len = (uint32_t)fread(raw, 1, sizeof raw, f);
    fclose(f);
    swc_init(&a, mem, sizeof mem);
    CHECK(swc_spec_open(&s, raw, len, &a) == SWC_OK);
    CHECK(s.nclubs == 8 && s.ncomps == 2 && s.nfixt == 4 && s.nmeta == 1 && !strcmp(swc_str(&s, s.meta[0].id), "sample"));
    CHECK(!strcmp(swc_str(&s, s.clubs[7].name), "FENWICK TOWN") && s.clubs[7].host_file == 250 && s.clubs[7].host_ordinal == 7);
    CHECK(!strcmp(swc_str(&s, s.names[s.comps[1].name].str[3][0]), "BEISPIELPOKAL"));
    /* the same bytes at an odd address (a 68000 traps on an odd word access): the same records */
    memcpy(odd + 1, raw, len);
    CHECK(swc_spec_open(&t, odd + 1, len, &a) == SWC_OK && t.nclubs == s.nclubs &&
          !memcmp(t.clubs, s.clubs, s.nclubs * sizeof *s.clubs) && !memcmp(t.comps, s.comps, s.ncomps * sizeof *s.comps) &&
          !memcmp(t.stages, s.stages, s.nstages * sizeof *s.stages) && !memcmp(t.fixt, s.fixt, s.nfixt * sizeof *s.fixt));
    /* forced swap: header + directory words byte-swapped (a little-endian writer) are refused, never misread */
    memcpy(sw, raw, len);
    for (k = 0; k < 32 + 13 * 12; k += 4) { uint8_t x = sw[k]; sw[k] = sw[k + 3]; sw[k + 3] = x; x = sw[k + 1]; sw[k + 1] = sw[k + 2]; sw[k + 2] = x; }
    CHECK(swc_spec_open(&t, sw, len, &a) == SWC_E_MAGIC);
    /* one changed byte in a section: the hash refuses it */
    raw[len - 8] ^= 1;
    CHECK(swc_spec_open(&t, raw, len, &a) == SWC_E_HASH);
}
