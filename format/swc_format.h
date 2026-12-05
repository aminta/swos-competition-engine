/* swc_format: the SHARED reference of the SWOS Competition Engine project (C99, freestanding, no libc).

   What every implementation must agree on, byte for byte:
   - the compiled spec format (.SWC, big-endian, docs/format.md): record layouts, BE accessors, a reference reader
     that decodes a .SWC into native records (any alignment, any host byte order);
   - the determinism primitives: PCG32 (bit for bit the PCG reference), substreams hash(seed, season, purpose),
     FNV-1a 32 (spec hash, purpose hashes).
   The engine itself is being written inside OpenSWOS (then extracted as a library); this file is what swcc, the
   contract tests and any engine share. */
#ifndef SWC_FORMAT_H
#define SWC_FORMAT_H

#include <stdint.h>
#include <stddef.h>


#define SWC_VERSION        0x000A          /* reader version (engine_min in a spec header must be <= this) */
#define SWC_VERSION_QFREAL 0x000A          /* engine_min of a spec with KOEN QFREAL rows (the REAL quarter-finalists behind a stage's QF slots: the real draw excluded them; MC 439 (A) / 440) */
#define SWC_VERSION_QFPH   0x0009          /* engine_min of a spec with a KOEN QFPH row (a fixed-groups stage member = the winner / loser of a UNL QF tie of another spec: Euro 2028 qualifying, MC 388) */
#define SWC_VERSION_POF    0x0008          /* engine_min of a spec with a STORED KOEN RANK EXCL (WCQ 2034 UEFA play-off: the 4 best UNL group winners of the earlier UNL edition's final_overall outside the top 2; MC 236 / 240) */
#define SWC_VERSION_BSKIP  0x0007          /* engine_min of a spec with a KOEN BEST skip (rank_hi = s > 0: UNL 2028-29 QF, the 2nd-best 3rd of League A; MC 01/12 item 47) */
#define SWC_VERSION_CI     0x0006          /* engine_min of a spec with a SEATS club cup (CI-C, MC 27/11): SWC_CF_SEATS, KOEN FIXED from = a seat, ROUN home LOWEST 6 / LOWEST2 7, PATHS on a later 1-tie round (the drawn nominal home) */
#define SWC_VERSION_NT5    0x0005          /* engine_min of a spec that uses GAP-10 shapes: STAG SWC_SF_POTPAIRS, KOEN BAND, NPOT SWC_POT_STORED (UNL 2028-29) */
#define SWC_VERSION_NT4    0x0004          /* engine_min of a spec that uses KOEN sel bits 3..7, KODR RPOT, ROUN pairing PATHS or NGDR on a knockout stage (WC26 play-offs) */
#define SWC_VERSION_NT3    0x0003          /* engine_min of a spec that uses KOEN / KODR / NRNK (nations knockouts + rankings) */
#define SWC_VERSION_NT     0x0002          /* engine_min of a spec with a nations competition (older specs keep 1; final value set at merge) */
#define SWC_FORMAT         2               /* binary spec format (2: big-endian; 1 was little-endian, S0 only) */

/* ---- status (stable numbers) ------------------------------------------------------------------------------------ */
typedef enum {
    SWC_OK = 0,
    SWC_E_ARG = 1,          /* a NULL / out-of-range argument */
    SWC_E_NOMEM = 2,        /* the arena is full */
    SWC_E_MAGIC = 3,        /* not a .SWC file */
    SWC_E_FORMAT = 4,       /* format version not supported, or this compiler pads a record struct */
    SWC_E_ENGINE = 5,       /* the spec needs a newer reader */
    SWC_E_TRUNC = 6,        /* a section or record runs past the buffer, or a reference is out of range */
    SWC_E_HASH = 7,         /* the content hash does not match */
    SWC_E_MISSING = 8,      /* a required section is absent */
    SWC_E_NTREG = 9,        /* a nations competition names a registry slot the host's NT registry does not have */
    SWC_E_RESERVED = 10,    /* a reserved / pad / undefined flag bit is not 0, or a section needs a newer engine_min than the header says */
    SWC_E_RANGE = 11        /* an index (stage, round, league, comp, ranking, band source) or a place range is out of range */
} SwcStatus;

/* ---- arena ----------------------------------------------------------------------------------------------------- */
typedef struct {
    uint8_t *base;
    uint32_t size, used, peak;
} SwcArena;

SwcStatus swc_init(SwcArena *a, void *mem, uint32_t size);   /* zeroes the memory */
void     *swc_alloc(SwcArena *a, uint32_t n);                /* 4-byte aligned, zeroed; NULL when full */
void      swc_reset(SwcArena *a, uint32_t mark);             /* back to a mark (a = a->used taken earlier) */

/* ---- RNG: PCG32 (O'Neill, pcg32_random_r / pcg32_srandom_r), bit for bit ---------------------------------------- */
typedef struct { uint64_t state, inc; } SwcRng;

void     swc_rng_seed(SwcRng *r, uint64_t initstate, uint64_t initseq);
uint32_t swc_rng_next(SwcRng *r);
uint32_t swc_rng_below(SwcRng *r, uint32_t n);               /* uniform in [0, n), rejection, no division */
/* A substream: seed = the world seed, stream = hash(season, purpose). The purpose hash is the FNV-1a 32 of the
   purpose string, computed by swcc and stored in the spec, so the engine never hashes strings at run time. */
void     swc_rng_stream(SwcRng *r, uint64_t seed, uint32_t season, uint32_t purpose);

uint32_t swc_fnv1a(const void *p, uint32_t n);               /* FNV-1a 32 */
uint32_t swc_fnv1a_more(uint32_t h, const void *p, uint32_t n);

/* ---- binary spec format (written by swcc; docs/format.md) --------------------------------------------------------
   BIG-ENDIAN, as OpenSWOS's data (authored on the Amiga): one .SWC file runs on the 1996 DOS exe (i486), on SDL hosts
   and on the m68k Amiga. The reader never casts the buffer to a struct: every field is read through the BE
   accessors below (byte reads: any alignment, any host order) and DECODED into native records in the arena by the
   record layouts (swc_layout). Strings and byte lists stay in place. Offsets are from the file start. */
#define SWC_BE_READ_U16(p)  ((uint16_t)((uint16_t)((const uint8_t *)(p))[0] << 8 | ((const uint8_t *)(p))[1]))
#define SWC_BE_READ_U32(p)  ((uint32_t)((const uint8_t *)(p))[0] << 24 | (uint32_t)((const uint8_t *)(p))[1] << 16 | \
                             (uint32_t)((const uint8_t *)(p))[2] << 8 | (uint32_t)((const uint8_t *)(p))[3])
#define SWC_BE_WRITE_U16(p, v) do { uint8_t *q_ = (uint8_t *)(p); uint16_t v_ = (uint16_t)(v); \
                                    q_[0] = (uint8_t)(v_ >> 8); q_[1] = (uint8_t)v_; } while (0)
#define SWC_BE_WRITE_U32(p, v) do { uint8_t *q_ = (uint8_t *)(p); uint32_t v_ = (uint32_t)(v); \
                                    q_[0] = (uint8_t)(v_ >> 24); q_[1] = (uint8_t)(v_ >> 16); \
                                    q_[2] = (uint8_t)(v_ >> 8); q_[3] = (uint8_t)v_; } while (0)

#define SWC_MAGIC          0x53574342u     /* the bytes 'S' 'W' 'C' 'B' read big-endian */
#define SWC_TAG(a,b,c,d)   ((uint32_t)(a) << 24 | (uint32_t)(b) << 16 | (uint32_t)(c) << 8 | (uint32_t)(d))

/* Record layouts: the field sizes in order ('1', '2', '4'), the same in the file (big-endian, no padding) and in the
   native struct (natural alignment, no padding: checked at open against sizeof, so a host whose compiler lays a
   struct out differently is refused instead of misread). NULL = a byte section (STRS, TIEB, DECI). */
const char *swc_layout(uint32_t tag);
uint32_t    swc_layout_size(const char *layout);
#define SWC_LAYOUT_HEADER  "4224224444"    /* SwcHeader */
#define SWC_LAYOUT_SECTION "444"           /* SwcSection */

typedef struct {            /* 32 bytes at offset 0 */
    uint32_t magic;         /* SWC_MAGIC */
    uint16_t format;        /* SWC_FORMAT */
    uint16_t engine_min;    /* lowest engine version that runs it */
    uint32_t flags;
    uint16_t world;         /* the host's world number (SWOS 96/97 Mod: the world byte; 0 = 1996-97) */
    uint16_t nsect;         /* directory entries after the header */
    uint32_t hash;          /* FNV-1a 32 of every byte after the directory (sections) */
    uint32_t arena;         /* worst-case engine arena for this spec, bytes */
    uint32_t length;        /* file length */
    uint32_t reserved;
} SwcHeader;

typedef struct { uint32_t tag, off, len; } SwcSection;       /* directory entry, 12 bytes */

/* Sections. Records are fixed size; an index is a 16-bit dense number, 0xFFFF = none; a string is a 32-bit offset
   into STRS (NUL-terminated); a name is an index into NAME. */
#define SWC_S_STRS  SWC_TAG('S','T','R','S')   /* string table (ids, diagnostics) */
#define SWC_S_NAME  SWC_TAG('N','A','M','E')   /* SwcName records: per language long + short, in the host charset */
#define SWC_S_CLUB  SWC_TAG('C','L','U','B')   /* SwcClub records */
#define SWC_S_COMP  SWC_TAG('C','O','M','P')   /* SwcComp records */
#define SWC_S_STAG  SWC_TAG('S','T','A','G')   /* SwcStage records */
#define SWC_S_ENTR  SWC_TAG('E','N','T','R')   /* uint16 club indices: competitions' fixed participant lists */
#define SWC_S_TIEB  SWC_TAG('T','I','E','B')   /* uint8 lists: tie-breaker criteria, each list ends with 0 */
#define SWC_S_DECI  SWC_TAG('D','E','C','I')   /* uint8 lists: knockout deciders, each list ends with 0 */
#define SWC_S_ROUN  SWC_TAG('R','O','U','N')   /* SwcRound records (knockout rounds) */
#define SWC_S_OUTC  SWC_TAG('O','U','T','C')   /* SwcOutcome records */
#define SWC_S_REG   SWC_TAG('R','E','G',' ')   /* SwcReg records: which competitions each game mode offers */
#define SWC_S_META  SWC_TAG('M','E','T','A')   /* SwcMeta: the pack's id and version (saves record them) */
#define SWC_S_FIXT  SWC_TAG('F','I','X','T')   /* SwcFixed records: fixed draws (pairing "fixed") */
#define SWC_S_GRPS  SWC_TAG('G','R','P','S')   /* SwcGroup records: group sizes of a stage with unequal groups */
#define SWC_S_SRCE  SWC_TAG('S','R','C','E')   /* SwcSource records: a linked competition's source competitions */
#define SWC_S_NATN  SWC_TAG('N','A','T','N')   /* uint16 NT registry slots: a nations competition's fixed participant lists (hosts, guests included) */
#define SWC_S_NTCP  SWC_TAG('N','T','C','P')   /* SwcNatComp records: the hosts / guests ranges of a nations competition */
#define SWC_S_KOEN  SWC_TAG('K','O','E','N')   /* SwcKoen: entrant selectors of a nations knockout stage (engine_min 3) */
#define SWC_S_KODR  SWC_TAG('K','O','D','R')   /* SwcKodr: draw header / pots / real pairs of a nations round (engine_min 3) */
#define SWC_S_NRNK  SWC_TAG('N','R','N','K')   /* SwcNrnk: the ranking RULES (criteria, exclusion, leagues, bands; not STATE's NTRANK points) (engine_min 3) */
#define SWC_S_NDED  SWC_TAG('N','D','E','D')   /* SwcNded: points deductions of a nations competition, each cited (engine_min 3; append-only 22/11) */
#define SWC_S_ORNK  SWC_TAG('O','R','N','K')   /* SwcOutRank: rank range of a GROUPS outcome row (the best-N at a position; engine_min 3; append-only 23/11) */
#define SWC_S_NPOT  SWC_TAG('N','P','O','T')   /* SwcPot: draw pots of a nations groups / league_phase stage from a ranking (engine_min 3; append-only 23/11) */
#define SWC_S_NGDR  SWC_TAG('N','G','D','R')   /* SwcGdr: group-allocation draw rules of a nations groups stage, each cited (engine_min 3; append-only 23/11) */

#define SWC_LANGS   4                          /* it, en, fr, de: the order of SwcName.str */

typedef struct { uint32_t id; uint32_t str[SWC_LANGS][2]; } SwcName;          /* id, [lang][long, short] */
typedef struct {
    uint32_t id;            /* 'club:eng.arsenal' */
    uint32_t name;          /* STRS: the host name */
    uint16_t host_file;     /* SWOS: team file number */
    uint16_t host_ordinal;  /* SWOS: ordinal in the file */
    uint16_t country;       /* index of the country code in STRS order (dense, swcc) */
    uint16_t area;          /* geographic area for parallel groups, 0xFFFF = none */
} SwcClub;

typedef enum { SWC_K_LEAGUE = 1, SWC_K_CUP, SWC_K_LEAGUE_CUP, SWC_K_SUPERCUP, SWC_K_CONTINENTAL, SWC_K_PLAYOFF,
               SWC_K_TOURNAMENT } SwcKind;
typedef struct {
    uint32_t id;
    uint16_t name;          /* NAME index */
    uint8_t  kind, level;   /* SwcKind; pyramid level (leagues), 0 = none */
    uint32_t country;       /* STRS: country code */
    uint16_t first_stage, nstages;
    uint16_t entr, nentr;   /* fixed participants in ENTR; nentr = 0: from links */
    uint16_t first_outc, noutc;
    uint8_t  win, draw, loss, flags;
} SwcComp;

typedef enum { SWC_ST_ROUND_ROBIN = 1, SWC_ST_GROUPS, SWC_ST_LEAGUE_PHASE, SWC_ST_KNOCKOUT, SWC_ST_PLAYOFF,
               SWC_ST_SPLIT, SWC_ST_AGGREGATE, SWC_ST_AVERAGE, SWC_ST_SINGLE } SwcStageType;
typedef struct {
    uint32_t id;
    uint32_t purpose;       /* RNG purpose hash: FNV-1a of the stage id string */
    uint16_t comp;
    uint8_t  type, legs;    /* SwcStageType; meetings per pair (round robin) */
    uint16_t teams;
    uint16_t groups;        /* groups (1 = a single table) */
    uint16_t tieb;          /* offset into TIEB */
    uint16_t first_round, nrounds;  /* ROUN (knockout / playoff) */
    uint16_t flags;
} SwcStage;

typedef struct { uint16_t ties; uint8_t legs, home; uint16_t deci; uint8_t pairing, pad; } SwcRound;

typedef enum { SWC_TAG_NONE = 0, SWC_TAG_CHAMPION, SWC_TAG_PROMOTED, SWC_TAG_RELEGATED, SWC_TAG_PLAYOFF,
               SWC_TAG_PLAYOUT, SWC_TAG_CONTINENTAL, SWC_TAG_QUALIFIED } SwcTagKind;
typedef enum { SWC_Z_NONE = 0, SWC_Z_CL, SWC_Z_EL, SWC_Z_CONF, SWC_Z_PROM, SWC_Z_POFF, SWC_Z_POUT, SWC_Z_RETR } SwcZone;
typedef struct {
    uint16_t stage;         /* STAG index */
    uint8_t  from, to;      /* positions (1-based, inclusive) */
    uint8_t  tag, zone;
    uint16_t target;        /* COMP index, 0xFFFF = none */
    uint8_t  season, pad;   /* 0 = this season, 1 = next */
} SwcOutcome;

typedef enum { SWC_M_CAREER = 1, SWC_M_SEASON = 2, SWC_M_PRESET = 4, SWC_M_FRIENDLY = 8 } SwcMode;
typedef struct { uint16_t comp; uint16_t modes; } SwcReg;
typedef struct { uint32_t id, version; } SwcMeta;                 /* STRS offsets */
typedef struct { uint16_t round, home, away; } SwcFixed;           /* ROUN index; ENTR-style club indices */
typedef struct { uint16_t stage, size; } SwcGroup;                 /* one per group, in order */
typedef struct { uint16_t comp, source; } SwcSource;
/* NATIONS: SwcComp.flags bit 7 = SWC_CF_NATIONS; then SwcComp.entr / nentr index NATN (registry slots), not ENTR, and
   SwcComp.country is the confederation code. SwcNatComp: the hosts and guests of one such competition, as ranges of NATN. */
#define SWC_CF_NATIONS 0x80
/* SEATS (CI-C, engine_min 6, MC 27/11): SwcComp.flags bit 6 = a club cup whose entrants are ENTRY SEATS 1..N (the exe maps seat -> club from
   last season's tables); entr / nentr 0; its knockout stages use KOEN FIXED (from = the seat) + RESULT (league 0xFFFF: tie order) and the
   nations knockout rows (RPAIR, bracket). ROUN home SWC_HOME_LOWEST 6 (single match: the lower seat hosts) / SWC_HOME_LOWEST2 7 (two legs:
   the lower seat hosts leg 2) on its rounds only; pairing PATHS on a later round of one single match after a 2-tie round = the final's
   drawn nominal home (home NEUTRAL). */
#define SWC_CF_SEATS 0x40
/* PROVISIONAL (WCQ 2030 row 55, MC 169 / 171): SwcComp.flags bit 5 = the competition's format is provisional (no regulations published
   for it: the previous cycle's format stands in); spec "provisional": true. DATA for the host's format pages only: no reader acts on it, the
   reader and the mod's adapters ignore the bit (twin test in the mod: flipping it changes no adapted byte). Any competition kind. */
#define SWC_CF_PROVISIONAL 0x20
enum { SWC_HOME_LOWEST = 6, SWC_HOME_LOWEST2 = 7 };
typedef struct { uint16_t comp, host_first, nhost, guest_first, nguest, pad; } SwcNatComp;

/* Nations knockouts and rankings (layout: internal/handoff/nt-ko-sections-layout-20261119.h, MC-reviewed). 12-byte rows,
   indices only, every reserved / pad / undefined bit 0 (swc_spec_open refuses others with SWC_E_RESERVED). */
enum { SWC_KOEN_POS = 0, SWC_KOEN_RANK = 1, SWC_KOEN_BEST = 2, SWC_KOEN_FIXED = 3, SWC_KOEN_RESULT = 4, SWC_KOEN_WIN = 5, SWC_KOEN_SKIP = 6 };
/* BAND (GAP-10, UNL 2028-29, engine_min 5, MC 26/11): the nations at places rank_lo..rank_hi (1-based, count = hi - lo + 1) of a STORED
   ranking of a competition's edition RELATIVE to the reader's (the spec never names an edition); from = the stored kind (SWC_STORED_*),
   league = the source competition (0xFFFF = this one; else a comp index of the spec), pos_mask = add: the source edition's season
   offset from the reader's, a SIGNED byte in seasons, never 0 (0 = a comp reading its own running edition: SWC_E_RANGE; GAP-10 (a), MC
   30/11). swcc: "prev.<kind>" = (0xFFFF, -template period), "rank:<comp>@<add>.<kind>" = (<comp>, add); "rank:<spec>/<comp>@<add>.<kind>" = (0x8000 | the string
   "<spec>/<comp>", add < 0: another spec of the build, row 55). The engine keys stored rankings (comp, edition, kind) in a versioned save section; one missing after the
   previous edition's season end is refused (never a default). */
enum { SWC_KOEN_BAND = 7 };
/* QFPH (engine_min 9, MC 386 / 388 O2; Reg. EURO 2026-28 art. 13.02(3)/(4): the UNL 2026-27 QF winners / losers drawn as placeholders into the
   qualifying groups): ONE row per member of a fixed-groups stage (group_nations with a slot object) whose place is "the winner (rank_hi 1) / loser (2)
   of tie rank_lo (1..8, the source round-0 tie order) of knockout stage <comp>:<stage> of another spec of the build". league = 0x8000 | the string
   "<spec>/<comp>:<stage>" (one '/', one ':'); from 0, pos_mask 0, sel 0, count 1. A stage with a QFPH row lists EVERY member as a KOEN row, in group
   order (QFPH for a slot, FIXED from = NT registry slot rank_lo = order for a nation), and a draw-source row (NPOT) is not written: its membership
   is the real draw. (rank_lo, rank_hi) unique per stage. The host builds the stage provisionally (W = the tie's first side, L = its second) and
   swaps them at the tie's result. */
enum { SWC_KOEN_QFPH = 8 };
/* QFREAL (engine_min 10, MC 439 (A) / 440): the REAL quarter-finalists R of the knockout a stage's QF slots name. The real draw put the nations of
   that knockout's QF into the groups as slots and the other nations as FIXED rows, so R is in no FIXED row; a career whose QF sides C differ
   from R reconciles at build (the host: a FIXED row holding a c of C \ R takes an r of R \ C). ONE row per real QF side, AFTER every member
   row of the stage (FIXED / QFPH), in tie order, home first: from = NT registry slot, league = the QFPH rows' string (0x8000 | offset, the same
   "<spec>/<comp>:<stage>"), rank_lo = the tie (1..8), rank_hi = 1 home / 2 away, count 1, pos_mask 0, sel 0. Every tie 1..n (n = the stage's
   highest QFPH tie of that string) has both sides; the 2n nations are distinct and none is a FIXED member of the stage. */
enum { SWC_KOEN_QFREAL = 9 };
/* Stored ranking kinds: APPEND-ONLY registry (never renumber). swcc names them "prev.<name>". */
enum { SWC_STORED_FINAL_OVERALL = 1 };          /* "final_overall": the UNL final overall ranking (UNL regulations; 54 nations) */
#define SWC_STORED_MAX           1
#define SWC_STORED_FINAL_OVERALL_N 54           /* places of a FINAL_OVERALL ranking */
/* BEST: the n best (rank_lo 1) / worst (2) teams at group position(s) pos_mask of stage `from`, ordered by ranking number `league`;
   rank_hi = s (engine_min 7, BSKIP; 0 = none, every older spec): the first s of that ordered list skipped, the next n taken (s + n <= the teams at
   those positions: refused at build when not);
   FIXED: ONE row per nation, from = NT registry slot, rank_lo = its order (1-based), league 0xFFFF;
   RESULT: the winners (rank_lo 1) / losers (2) of stage `from`, ordered by ranking number `league`. `sel` = the selector's index in its stage (0..7);
   a selector's teams are ordered 1..count (the ranked pairing's slots).
   WIN (GAP-1, Nazionali 26/11, engine_min 4): the nations at positions rank_lo..rank_hi (1-based, count = hi - lo + 1) of the FIFA ranking AT THE
   DRAW WEEK among the members of confederation `from` (0..5 = SWNT_UEFA..SWNT_OFC), after the nations of the selector's SKIP rows are removed (the hosts
   and the suspended: the real windows count what is left); `league` 0xFFFF, pos_mask 0. SKIP: ONE row per removed nation, from = NT registry slot,
   sel = the WIN selector it applies to (same stage), rank_lo 1, count 1, rank_hi / pos_mask 0, league 0xFFFF. */
typedef struct { uint16_t stage; uint8_t kind, pos_mask; uint16_t from, league; uint8_t rank_lo, rank_hi, count, sel; } SwcKoen;
enum { SWC_KODR_DRAW = 0, SWC_KODR_POT = 1, SWC_KODR_PAIR = 2, SWC_KODR_RPAIR = 3, SWC_KODR_THIRD = 4 };   /* RPAIR: a ranked pair, a / b = sel | order << 8 of home / away */
/* THIRD (append-only, MC 22/11): the round (a single-tie last round) also has a third-place match between the previous round's losers;
   a = the DECI offset of ITS decider list (UNL 2026/27 Art. 18.03: penalties only, while the final has extra time + penalties), idx b c d 0 */
/* WC26 European play-offs (engine_min 4, MC GO 23/11; FIFA WC26 UEFA Additional Competition Information pt 3, 7, 9):
     KOEN RANK sel bits 4..7 (EXCL): teams at group positions 1..4 of the GROUPS stage `from` are skipped (`from` = that stage, not a
       ranking: the walk is the interim overall ranking over the UNL leagues from comp `league` on); bit 3 (FILL, needs EXCL): fewer than
       `count` at pos_mask -> the best-ranked others (any position, same exclusion). The selector index stays sel & 7.
     KODR RPOT (5): pot idx (0..3) of a PATHS round 0 = the `b` (size) best not-yet-potted teams of selector a, by c = 0 the game's FIFA
       ranking at the draw / 1 the selector's order; d = 0.
     ROUN pairing PATHS (5): round 0 = ties / 2 paths drawn (pots 1 -> 4, first available path, NGDR PAIR a = 0 clashes of the stage);
       tie 2p = pot 1 v pot 4, 2p + 1 = pot 2 v pot 3; round 1 (PATHS) = one tie per path, its host drawn with round 0. */
enum { SWC_KODR_RPOT = 5 };
/* WC 2030 round of 32 (Nazionali 27/11, MC 26/11; engine_min 4, KODR kind 6 TPAIR): a pair BY GROUP in a "ranked" round 0. a / b = selector | (group index 0..11) << 8 of the home /
   away entrant (a POS selector's order is its ranking's, not the group's, so RPAIR cannot name "the winner of group E"); c = 0xFF: both sides named; c = 0..7 (the Annex C slot of the
   winners of A B D E G I K L): b's side is the THIRD-placed team that table row gives that slot, b & 0xFF = the thirds' selector (b >> 8 = 0). The table (495 rows) is NTPLAN data, not the spec's. */
enum { SWC_KODR_TPAIR = 6 };
/* GAP-7 ranked byes (engine_min 6, MC 26/11 + 28/11; FIFA World Cup 26 Play-Off Tournament draw procedures, 19/11/2025): KODR kind 7 RBYE, ONE row on
   round 0 of a knockout / playoff stage: the b best of the stage's entrants of selectors a (bit mask, 0xFF = all) by c (0 = the game's FIFA ranking at the
   draw, ties by the RPOT rule / 1 = selector order) skip round 0 (2 x ties + b = the stage's teams); a later stage takes them with KOEN RESULT rank_lo 3
   (from = this stage, count b, league 0xFFFF, pos_mask 0), in rank order: seed k. idx bit 0 SWC_RBYE_F_PATHS: round 0 is the pathways draw (pairing
   PATHS, home NEUTRAL, legs 1): the others drawn from one pot into M1 T1, M1 T2, M2 T1 ... (first available), seed k's pathway = M k, no two nations
   of one confederation in a pathway, the seed included, whenever possible; else round 0 pairs from the round's own rows (pairing fixed: the real draw).
   d = 0. */
enum { SWC_KODR_RBYE = 7 };
#define SWC_RBYE_F_PATHS 1
/* STORED RANK EXCL (POF, engine_min 8, MC 236 / 240; FIFA WC26 UEFA preliminary competition: "the four best-ranked UNL group winners, based on
   the UNL overall ranking, that finished outside the first two of their qualifying group"): KOEN RANK with EXCL bits and league & 0x8000
   (league != 0xFFFF) = the walk is NOT the interim ranking but the STORED final_overall of another spec's competition, as KOEN BAND row 55:
   league = 0x8000 | the string table offset of "<spec>/<comp>" (exactly one '/'), pos_mask = add (signed seasons, < 0: an earlier edition).
   Only that record's GROUP WINNERS are taken: the slots the writer marked with bit 15 (SWC_STORED_F_WINNER; slot = value & 0x7FFF). The walk
   covers places rank_lo..rank_hi (1..54); a winner at group positions SWC_KOEN_EXCL(sel) of the GROUPS stage `from` (this spec) is skipped,
   and so is a nation already taken by the stage; the first `count` (<= hi - lo + 1) are taken in ranking order. Fewer = refused at build
   (never a fill: FILL is reserved here). A record without any bit 15 (written before engine_min 8) is refused by the host, never read as
   "no winners". The stored kind is always FINAL_OVERALL (the only kind with group winners). */
#define SWC_STORED_F_WINNER 0x8000u            /* a stored ranking slot: bit 15 = the nation won its group (POF); slots are < 0x8000 */
#define SWC_KOEN_F_FILL  8                     /* KOEN sel bit 3 */
#define SWC_KOEN_EXCL(sel) ((sel) >> 4)        /* KOEN sel bits 4..7: excluded group positions 1..4 */
#define SWC_PAIR_PATHS   5                     /* SwcRound.pairing: swcc PAIRS "draw", "seeded", "bracket", "fixed", "ranked", "paths" */
#define SWC_KODR_F_DIFFGROUP 1                 /* DRAW.a bit0: constraint different_group */
#define SWC_KODR_F_LEG1POT   2                 /* DRAW.a bit1: leg1_host names a pot (else "lower_league", b = 0xFFFF) */
typedef struct { uint16_t round; uint8_t kind, idx; uint16_t a, b, c, d; } SwcKodr;
enum { SWC_NRNK_HEAD = 0, SWC_NRNK_CRIT = 1, SWC_NRNK_LEAGUE = 2, SWC_NRNK_BAND = 3, SWC_NRNK_BSRC = 4 };
#define SWC_NRNK_F_EXCL   1                    /* HEAD.a bit0: the exclusion of results vs the last-placed team is on */
#define SWC_NRNK_F_ALWAYS 2                    /* HEAD.a bit1: when == "always" (else "unequal_group_sizes") */
/* HEAD.c (append-only, MC 22/11): with F_EXCL, vs_position 1..8 = the results against the team placed c-th are discarded, for the
   positions of HEAD.b; a group with fewer than c teams keeps all its results (EURO 2016 qualifying: 6th; UNL Art. 19.01: 4th). 0 without F_EXCL */
#define SWC_NRNK_CRIT_GROUP_POSITION 0x100     /* CRIT.a: the group position (the other codes are TIEB codes) */
enum { SWC_BSRC_WINNERS = 0, SWC_BSRC_LOSERS = 1, SWC_BSRC_GROUP_POS = 2 };
typedef struct { uint16_t ranking; uint8_t kind, idx; uint16_t a, b, c, d; } SwcNrnk;
/* NDED (append-only, MC 22/11): one cited points deduction: comp = a nations COMP index, slot = NT registry slot, points 1..99
   taken off that team's points in every table of the competition (EURO 2016 qualifying: Serbia -3, UEFA CEDB) */
typedef struct { uint16_t comp, slot, points, pad; } SwcNded;
/* ORNK (append-only, 23/11): an OUTC row of a GROUPS stage with one ORNK row tags only the teams at its (single) position whose
   rank among the teams at that position across the stage's groups, ordered by NRNK ranking `ranking`, is rank_lo..rank_hi
   (1-based, inclusive; rank_hi <= the stage's groups). Rows of one stage + position never overlap in rank. EURO 2016 qualifying:
   position 3 rank 1..1 = qualified, rank 2..9 = play-off. outc ascending. Without an ORNK row an OUTC row tags every team at its positions */
typedef struct { uint16_t outc; uint8_t rank_lo, rank_hi; uint16_t ranking, pad; } SwcOutRank;
/* NPOT (append-only, 23/11): the pots of a nations draw, cut from an ordered ranking (EURO 2024 qualifying draw procedure, UEFA
   20/09/2022; FIFA WC26 UEFA preliminary draw procedures, 28/11/2024). Rows of one stage in order, pot non-decreasing:
     PRE   pot = the entrants of knock-out stage `ref` (the UNL Finals / QF teams), in ranking order, size 0 = all of them; always
           followed by a TIER row;
     TIER  this pot completes the previous pot to `size` (a host among the pre-set shrinks it: "UNL pot 3, pot 1 7");
     plain the next `size` teams of the ranking not potted yet; size 0 = the rest (last row only).
   ref (not PRE) = the NRNK ranking (its interim overall ranking: EURO qualifying), or with SWC_POT_FIFA 0 = the game's FIFA
   ranking at the draw (E3 swrank_order filtered to the draw's members: World Cup qualifying, Davide 23/11). The non-entrants are
   not in the stage's draw (hosts, participants). */
#define SWC_POT_PRE    1
#define SWC_POT_TIER   2
#define SWC_POT_FIFA   4
/* PIN (Gold Cup 2027 draw procedure, 23/11): ref = an NT registry slot, size 1: that nation goes into `pot` whatever its rank
   (the host / champions into pot 1, a guest into the last pot). PIN rows come first in the stage's rows (any pot order), the
   flag alone; swcc takes each pin out of its pot's plain row (a pot of pins only has no plain row) and never pins into a pot
   cut by PRE / TIER rows. The engine refuses (never guesses) a pin that is not an entrant of the stage. */
#define SWC_POT_PIN    8
/* STORED (GAP-10, engine_min 5): ref = a stored kind (SWC_STORED_*) of this competition's previous edition (as KOEN BAND); the rows cut it
   in its order. Alone (no PRE / TIER / FIFA / PIN bits). */
#define SWC_POT_STORED 16
typedef struct { uint16_t stage; uint8_t pot, size, flags, pad; uint16_t ref; } SwcPot;
/* NGDR (append-only, 23/11): the rules of a nations groups draw (from its NPOT pots into the groups), all holding at once; the
   placement (pots in order, each ball into the first available group A.. with a look-ahead so the draw never deadlocks) is the
   engine's (5.0 E2 swgd). Sources: EURO 2024 qualifying draw procedure (UEFA 20/09/2022), Draw Procedures for the UEFA Preliminary
   Draw for the FIFA World Cup 26 (FIFA 28/11/2024); each swcc rule carries its cite (build log, not here). A slot's class = bit
   (8 + pot) | tag bits: 0 UNL QF winner placeholder, 1 QF loser placeholder, 2 UNL PO participant (the engine's), 3..7 TAG rows.
     CAP   at most a slots with class & x in each group lo..hi; a = 0 = never there (swcc's group "range" = CAP 0 on its complement);
     PAIR  NT registry slots x, y: a = 0 never in one group (clash); a > 0 a travel pair, at most a such pairs per group (one a per stage);
     TAG   slot x gets tag bit a (3..7) (the winter venues).
   PAIR a = 0 rows may also sit on a knockout / playoff stage whose round 0 is PATHS (engine_min 4: the paths' clashes).
   Rows of one stage together, stage ascending. lo..hi < the stage's groups (CAP); y = 0 and lo = hi = 0 where unused. */
#define SWC_GDR_CAP   1
#define SWC_GDR_PAIR  2
#define SWC_GDR_TAG   3
typedef struct { uint16_t stage; uint8_t kind, a, lo, hi; uint16_t x, y; } SwcGdr;
#define SWC_SF_H2H_RECURSIVE 2                 /* SwcStage.flags: the stage's h2h is "recursive" (swcc key "h2h"; existing bit, named 22/11) */
#define SWC_SF_POTPAIRS 8                      /* SwcStage.flags (GAP-10, MC 26/11, engine_min 5): a nations groups stage of "fixtures": "pot_pairs" (UNL 2028-29):
                                                  pots of 2 x groups, two teams of each pot per group at draw positions 2p / 2p + 1; each team meets its pot partner
                                                  home and away and every other team once (matches_per_team = 2 x pots); legs 1. The positional fixture template
                                                  is the adapter's (matchday order PROVISIONAL: not published) */
#define SWC_SF_NEUTRAL 4                       /* SwcStage.flags: a groups stage at a neutral venue: every match neutral (swcc "venue": "neutral"; GAP-5 26/11) */
#define SWC_GDR_HOME  4                        /* NGDR kind: x = a nation at home in its matches of this groups stage, every other match neutral
                                                  (swcc "home_nations"; GAP-8 26/11); a, y, lo, hi 0; never on a SWC_SF_NEUTRAL stage */
/* (NGDR kind 5 is the swos adapter's plan-only NEUTRAL row: never in a pack) */
#define SWC_GDR_SKIP  6                        /* NGDR kind: x = a nation whose results count but whose place in this one-group stage's
                                                  table is skipped (swcc "qualify_skip"; GAP-6 26/11: CONMEBOL 2030 hosts); a, y, lo, hi 0 */
#define SWC_GDR_FIRST 7                        /* NGDR kind: x = a nation at home in its matchday-1 match of this groups stage (swcc
                                                  "home_first"; the WC 2030 centenary matches URU ARG PAR, Davide 26/11 KEEP); a, y, lo, hi 0 */

/* Tie-breaker criteria (TIEB) and deciders (DECI): dense codes shared with swcc. 0 ends a list. */
typedef enum { SWC_TB_END = 0, SWC_TB_POINTS, SWC_TB_GOAL_DIFFERENCE, SWC_TB_GOALS_FOR, SWC_TB_GOALS_AGAINST,
               SWC_TB_WINS, SWC_TB_AWAY_WINS, SWC_TB_AWAY_GOALS_FOR, SWC_TB_H2H_POINTS, SWC_TB_H2H_GOAL_DIFFERENCE,
               SWC_TB_H2H_GOALS_FOR, SWC_TB_H2H_AWAY_GOALS, SWC_TB_FAIR_PLAY, SWC_TB_COEFFICIENT,
               SWC_TB_PREVIOUS_STAGE_RANK, SWC_TB_PLAY_OFF_MATCH, SWC_TB_DRAW_LOTS, SWC_TB_NAME,
               SWC_TB_FAITHFUL_1996, SWC_TB_COUNT } SwcTieBreak;
typedef enum { SWC_D_END = 0, SWC_D_AGGREGATE, SWC_D_AWAY_GOALS, SWC_D_EXTRA_TIME, SWC_D_PENALTIES,
               SWC_D_BETTER_PLACED, SWC_D_REPLAY, SWC_D_DRAW_LOTS, SWC_D_GOLDEN_GOAL, SWC_D_COUNT } SwcDecider;

/* ---- spec reader ----------------------------------------------------------------------------------------------- */
typedef struct {
    const uint8_t *bin;
    uint32_t len;
    SwcHeader h;            /* decoded */
    const char *strs;   uint32_t nstrs;
    const SwcName *names;   uint32_t nnames;
    const SwcClub *clubs;   uint32_t nclubs;
    const SwcComp *comps;   uint32_t ncomps;
    const SwcStage *stages; uint32_t nstages;
    const uint16_t *entr;   uint32_t nentr;
    const uint8_t *tieb;    uint32_t ntieb;
    const uint8_t *deci;    uint32_t ndeci;
    const SwcRound *rounds; uint32_t nrounds;
    const SwcOutcome *outc; uint32_t noutc;
    const SwcReg *reg;      uint32_t nreg;
    const SwcMeta *meta;    uint32_t nmeta;
    const SwcFixed *fixt;   uint32_t nfixt;
    const SwcGroup *grps;   uint32_t ngrps;
    const SwcSource *srce;  uint32_t nsrce;
    const uint16_t *natn;   uint32_t nnatn;
    const SwcNatComp *ntcp; uint32_t nntcp;
    const SwcKoen *koen;    uint32_t nkoen;
    const SwcKodr *kodr;    uint32_t nkodr;
    const SwcNrnk *nrnk;    uint32_t nnrnk;
    const SwcNded *nded;    uint32_t nnded;
    const SwcOutRank *ornk; uint32_t nornk;
    const SwcPot *npot;     uint32_t nnpot;
    const SwcGdr *ngdr;     uint32_t nngdr;
} SwcSpec;

/* Checks the header, the directory, the hash and every section's bounds and record size, and decodes the records
   into native arrays allocated from the arena (strings and byte lists stay in the buffer, which must outlive s). */
SwcStatus   swc_spec_open(SwcSpec *s, const void *bin, uint32_t len, SwcArena *a);
const char *swc_str(const SwcSpec *s, uint32_t off);         /* "" when out of range */

SwcStatus   swc_spec_check_nations(const SwcSpec *s, uint32_t nslots);   /* every NATN slot and KODR pair slot < nslots, else SWC_E_NTREG */

uint32_t swc_version(void);


#endif
