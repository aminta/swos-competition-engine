/*
 * sr_swc.h -- the rules library's readers of a compiled spec (.SWC, format/swc_format.h): what the engine builds from
 * swcc's sections. Kept apart from swosrules.h, which needs no format types.
 *
 * Copyright (c) 2026 Davide Lorigliola, Ben Baker. MIT licence (LICENSE).
 */
#ifndef SR_SWC_H
#define SR_SWC_H
#include "swosrules.h"
#include "../format/swc_format.h"

/* S4 (swc/1.9): league competition comp's split spec -- division div of its league (the host's numbering) -- as
 * split.py's entry() takes it: n clubs = comp's participants (ENTR order = the table's rows), games = the first
 * stage's legs when it is a generated round robin (0: a fixed one first), its weeks (WEEK), each split / fixed stage
 * (SPLT, SPSC, SPBY). routines[0 .. nroutines): the host's after-stage routines by name (the Mod's split.CALLBACKS
 * order): a stage's cb = its index + 1. 0 = built; -1 refused (comp not a league of 2..SR_SPLIT_N clubs, a routine
 * not in the list, more than SR_SPLIT_STAGES stages, the fixture pool or the days over the struct's room). */
int32_t sr_split_from_swc(const SwcSpec *s, uint32_t comp, int32_t div, const char *const *routines, int32_t nroutines,
                          sr_split_spec *o);
/* S4 (swc/1.9): competition comp's average_table (AVRG / AVHI) -- the promedio: its seasons, newcomer rule (SR_NEWCOMER_*),
 * this season's matches, the relegated's target competition, its history at a new career (h[k].glob = the club's CLUB
 * index: the host maps it to its own number; p / m as sr_avg_club). 0 built, 1 the competition has none, -1 refused
 * (a history over SR_PROMEDIO_CLUBS). */
typedef struct {
    uint16_t comp, to;
    uint8_t  seasons, newcomer, matches, n;
    sr_avg_club h[SR_PROMEDIO_CLUBS];
} sr_swc_average;
int32_t sr_average_from_swc(const SwcSpec *s, uint32_t comp, sr_swc_average *o);
#endif
