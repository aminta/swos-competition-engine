# The CPU clubs' transfer market (market/, docs/market.md): oracle v3i (the Mod's tools/cpumarket/oracle_i.py) in
# freestanding C. `make market-check`: the host runner against the synthetic world's goldens (tests/market/sample)
# and the i486 objects with nothing from outside but the format reference. Not in `test` yet (milestone 2 review).
MARKET      = market/sm_market.c market/sm_rules.c market/sm_pidmap.c market/sm_smw.c market/sm_skills.c market/sm_mkt.c market/sm_week.c
MARKET_H    = market/swosmarket.h market/sm_pidmap_fmt.h market/sm_rules.h format/swc_format.h
MARKET_I486 = $(OUT)/market_i486/sm_market.o $(OUT)/market_i486/sm_rules.o $(OUT)/market_i486/sm_pidmap.o \
              $(OUT)/market_i486/sm_smw.o $(OUT)/market_i486/sm_skills.o $(OUT)/market_i486/sm_mkt.o $(OUT)/market_i486/sm_week.o

$(OUT)/sm_run: tests/market/sm_run.c $(MARKET) $(FORMAT) $(MARKET_H) | $(OUT)
	$(CC) -std=c99 -O1 -g -Wall -Wextra -Wno-missing-field-initializers $(SANITIZE) -DSM_CHECKS -Imarket -Iformat -o $@ \
	    tests/market/sm_run.c $(MARKET) $(FORMAT)

$(OUT)/sm_run_red_lnroom: tests/market/sm_run.c $(MARKET) $(FORMAT) $(MARKET_H) | $(OUT)
	$(CC) -std=c99 -O1 -g -Wno-missing-field-initializers $(SANITIZE) -DSM_CHECKS -DSM_RED_LNROOM -Imarket -Iformat -o $@ \
	    tests/market/sm_run.c $(MARKET) $(FORMAT)

$(OUT)/sm_run_red_hlguard: tests/market/sm_run.c $(MARKET) $(FORMAT) $(MARKET_H) | $(OUT)
	$(CC) -std=c99 -O1 -g -Wno-missing-field-initializers $(SANITIZE) -DSM_CHECKS -DSM_RED_HLGUARD -Imarket -Iformat -o $@ \
	    tests/market/sm_run.c $(MARKET) $(FORMAT)

$(OUT)/sm_run_red_hright: tests/market/sm_run.c $(MARKET) $(FORMAT) $(MARKET_H) | $(OUT)
	$(CC) -std=c99 -O1 -g -Wno-missing-field-initializers $(SANITIZE) -DSM_CHECKS -DSM_RED_HRIGHT -Imarket -Iformat -o $@ \
	    tests/market/sm_run.c $(MARKET) $(FORMAT)

$(OUT)/sm_run_red_hrsettle: tests/market/sm_run.c $(MARKET) $(FORMAT) $(MARKET_H) | $(OUT)
	$(CC) -std=c99 -O1 -g -Wno-missing-field-initializers $(SANITIZE) -DSM_CHECKS -DSM_RED_HRSETTLE -Imarket -Iformat -o $@ \
	    tests/market/sm_run.c $(MARKET) $(FORMAT)

$(OUT)/sm_run_red_bworth: tests/market/sm_run.c $(MARKET) $(FORMAT) $(MARKET_H) | $(OUT)
	$(CC) -std=c99 -O1 -g -Wno-missing-field-initializers $(SANITIZE) -DSM_CHECKS -DSM_RED_BWORTH -Imarket -Iformat -o $@ \
	    tests/market/sm_run.c $(MARKET) $(FORMAT)

$(OUT)/sm_run_red_nohtail: tests/market/sm_run.c $(MARKET) $(FORMAT) $(MARKET_H) | $(OUT)
	$(CC) -std=c99 -O1 -g -Wno-missing-field-initializers $(SANITIZE) -DSM_CHECKS -DSM_RED_NOHTAIL -Imarket -Iformat -o $@ \
	    tests/market/sm_run.c $(MARKET) $(FORMAT)

$(OUT)/sm_run_red_sebound: tests/market/sm_run.c $(MARKET) $(FORMAT) $(MARKET_H) | $(OUT)
	$(CC) -std=c99 -O1 -g -Wno-missing-field-initializers $(SANITIZE) -DSM_CHECKS -DSM_RED_SEBOUND -Imarket -Iformat -o $@ \
	    tests/market/sm_run.c $(MARKET) $(FORMAT)

$(OUT)/sm_run_red_share: tests/market/sm_run.c $(MARKET) $(FORMAT) $(MARKET_H) | $(OUT)
	$(CC) -std=c99 -O1 -g -Wno-missing-field-initializers $(SANITIZE) -DSM_CHECKS -DSM_RED_SHARE -Imarket -Iformat -o $@ \
	    tests/market/sm_run.c $(MARKET) $(FORMAT)

$(OUT)/sm_run_red_seq: tests/market/sm_run.c $(MARKET) $(FORMAT) $(MARKET_H) | $(OUT)
	$(CC) -std=c99 -O1 -g -Wno-missing-field-initializers $(SANITIZE) -DSM_CHECKS -DSM_RED_SEQ -Imarket -Iformat -o $@ \
	    tests/market/sm_run.c $(MARKET) $(FORMAT)

$(OUT)/sm_run_red_bguard: tests/market/sm_run.c $(MARKET) $(FORMAT) $(MARKET_H) | $(OUT)
	$(CC) -std=c99 -O1 -g -Wno-missing-field-initializers $(SANITIZE) -DSM_CHECKS -DSM_RED_BGUARD -Imarket -Iformat -o $@ \
	    tests/market/sm_run.c $(MARKET) $(FORMAT)

$(OUT)/market_i486/%.o: market/%.c $(MARKET_H) | $(OUT)
	@mkdir -p $(OUT)/market_i486
	$(CC) $(I486) -Imarket -Iformat -c -o $@ $<

# the exe's drain (driver 5.0 S1, MC 27/11 -b 9): the out a slice gets at the exe's budgets (windows SM_WIN_BUDGET
# needs, season ends 4096 units). The sample's largest slice is 508 moves (a season end; windows 75), so a cap of
# 512 passes and proves the drain path; World 2026-27 (world5tm-43, 20 seasons): 64 / 2315, loans 2188 (docs/market.md 5d)
SM_DRAIN_BUDGET    ?= 64
SM_DRAIN_SE_BUDGET ?= 4096
SM_DRAIN_CAP       ?= 512

market: $(OUT)/sm_run $(OUT)/sm_run_red_lnroom $(OUT)/sm_run_red_hlguard $(OUT)/sm_run_red_hright $(OUT)/sm_run_red_hrsettle $(OUT)/sm_run_red_bworth $(OUT)/sm_run_red_nohtail $(OUT)/sm_run_red_sebound $(MARKET_I486)

market-check: market $(OUT)/swc_i486.o $(OUT)/sm_run_red_share $(OUT)/sm_run_red_seq $(OUT)/sm_run_red_bguard
	@sh tests/market/expect.sh --selftest
	@SM_RUN_FULLTEST=1 ASAN_OPTIONS=detect_leaks=0 sh tests/market/expect.sh 'market:' '' sh tests/market/check.sh $(OUT)/sm_run tests/market/sample $(OUT)/market
	@SM_RUN_PIDMAP=tests/market/sample/PIDMAP.W5:tests/market/sample/PIDMAP-v2.W5 ASAN_OPTIONS=detect_leaks=0 sh tests/market/expect.sh 'sm_run: pidmap' 'market pidmap' $(OUT)/sm_run tests/market/sample/world.smw tests/market/sample/tables-calm-s1.smt calm 1 /dev/null /dev/null 1
	@SM_RUN_SMW_TEST=1 ASAN_OPTIONS=detect_leaks=0 sh tests/market/expect.sh 'market smw stream' '' $(OUT)/sm_run tests/market/sample/world.smw tests/market/sample/tables-calm-s1.smt calm 1 /dev/null /dev/null 1
	@SM_RUN_UNDO_TEST=1 ASAN_OPTIONS=detect_leaks=0 sh tests/market/expect.sh 'sm_run: undo test' 'market undo test' $(OUT)/sm_run tests/market/sample/world.smw tests/market/sample/tables-calm-s1.smt calm 1 /dev/null /dev/null 1
	@SM_RUN_FAPICK_TEST=1 ASAN_OPTIONS=detect_leaks=0 sh tests/market/expect.sh 'sm_run: fapick test' 'market fapick test' $(OUT)/sm_run tests/market/sample/world.smw tests/market/sample/tables-calm-s1.smt calm 1 /dev/null /dev/null 1
	@SM_RUN_PLAIN=1 ASAN_OPTIONS=detect_leaks=0 sh tests/market/expect.sh 'market:' 'market (plain: no kept lists, no compaction):' sh tests/market/check.sh $(OUT)/sm_run tests/market/sample $(OUT)/market-plain
	@SM_RUN_FULLTEST=1 SM_RUN_BUDGET=1 ASAN_OPTIONS=detect_leaks=0 sh tests/market/expect.sh 'market:' 'market (windows, season ends and league legs in slices of 1):' sh tests/market/check.sh $(OUT)/sm_run tests/market/sample $(OUT)/market-b1
	@SM_RUN_BUDGET=7 SM_RUN_LG_BUDGET=50 ASAN_OPTIONS=detect_leaks=0 sh tests/market/expect.sh 'market:' 'market (slices of 7, league legs of 50 matches):' sh tests/market/check.sh $(OUT)/sm_run tests/market/sample $(OUT)/market-b7
	@SM_RUN_PLAIN=1 SM_RUN_BUDGET=13 ASAN_OPTIONS=detect_leaks=0 sh tests/market/expect.sh 'market:' 'market (plain, slices of 13):' sh tests/market/check.sh $(OUT)/sm_run tests/market/sample $(OUT)/market-p13
	@SM_RUN_MKT_TEST=1 SM_RUN_MKT_EVERY=37 SM_RUN_BUDGET=7 SM_RUN_LG_BUDGET=50 ASAN_OPTIONS=detect_leaks=0 sh tests/market/expect.sh 'market:' 'market (NAME.MKT: saved, read into a fresh world and played on, at every step and 1 slice in 37):' sh tests/market/check.sh $(OUT)/sm_run tests/market/sample $(OUT)/market-mkt
	@SM_RUN_FUZZ=20261115 ASAN_OPTIONS=detect_leaks=0 sh tests/market/expect.sh 'market:' 'market (windows in random slices: 1 need .. 4096, or the rest; fuzz seed 20261115):' sh tests/market/check.sh $(OUT)/sm_run tests/market/sample $(OUT)/market-fuzz
	@SM_RUN_DRAIN=1 SM_RUN_FULLTEST=1 SM_RUN_BUDGET=1 ASAN_OPTIONS=detect_leaks=0 sh tests/market/expect.sh 'market:' 'market (drain, driver 5.0 Q3: every slice into a fresh out the host appends, slices of 1):' sh tests/market/check.sh $(OUT)/sm_run tests/market/sample $(OUT)/market-drain1
	@SM_RUN_DRAIN=1 SM_RUN_FUZZ=20261130 ASAN_OPTIONS=detect_leaks=0 sh tests/market/expect.sh 'market:' 'market (drain, windows in random slices, fuzz seed 20261130):' sh tests/market/check.sh $(OUT)/sm_run tests/market/sample $(OUT)/market-drainf
	@SM_RUN_DRAIN=1 SM_RUN_DRAIN_MAX=$(SM_DRAIN_CAP) SM_RUN_BUDGET=$(SM_DRAIN_BUDGET) SM_RUN_SE_BUDGET=$(SM_DRAIN_SE_BUDGET) ASAN_OPTIONS=detect_leaks=0 sh tests/market/expect.sh 'market:' 'market (drain into an out of $(SM_DRAIN_CAP) entries: windows in slices of $(SM_DRAIN_BUDGET), season ends of $(SM_DRAIN_SE_BUDGET)):' sh tests/market/check.sh $(OUT)/sm_run tests/market/sample $(OUT)/market-draincap
	@if SM_CHECK_ONLY=calm-s1 SM_RUN_DRAIN=1 SM_RUN_DRAIN_RED=1 SM_RUN_BUDGET=7 ASAN_OPTIONS=detect_leaks=0 sh tests/market/check.sh $(OUT)/sm_run tests/market/sample $(OUT)/market-drainred >/dev/null 2>&1; then echo "FAIL market drain red twin (a drain loses one move) PASSED"; exit 1; else echo "market drain red twin (the first drain loses one move): FAILs, as it must"; fi
	@if SM_CHECK_ONLY=dv- SM_RUN_DIVS_RED=1 ASAN_OPTIONS=detect_leaks=0 sh tests/market/check.sh $(OUT)/sm_run tests/market/sample $(OUT)/market-divsred >/dev/null 2>&1; then echo "FAIL market divs red twin (the host's divisions dropped) PASSED"; exit 1; else echo "market divs red twin (dv-: the host's divisions read and dropped, the promotions run): FAILs, as it must"; fi
	@if SM_CHECK_ONLY=ln- ASAN_OPTIONS=detect_leaks=0 sh tests/market/check.sh $(OUT)/sm_run_red_sebound tests/market/sample $(OUT)/market-seboundred >/dev/null 2>&1; then echo "FAIL market season-end bound red twin (a loan's bound 1) PASSED"; exit 1; else echo "market season-end bound red twin (SM_RED_SEBOUND, ln-: a loan's bound 1 unit, its end + the parent's release FAIL it): FAILs, as it must"; fi
	@if $(CC) -std=c99 -fsyntax-only -DSM_SE_BUDGET=16384 -Imarket -Iformat market/sm_week.c >/dev/null 2>&1; then echo "FAIL market season-end budget red twin (SM_SE_BUDGET 16384 built) PASSED"; exit 1; else echo "market season-end budget red twin (SM_SE_BUDGET 16384: + SM_SE_FILL_MAX past SM_MOVES_MAX, refused at build; 4096 builds): FAILs, as it must"; fi
	@if SM_CHECK_ONLY=p1v- ASAN_OPTIONS=detect_leaks=0 sh tests/market/check.sh $(OUT)/sm_run_red_share tests/market/sample $(OUT)/market-sharered >/dev/null 2>&1; then echo "FAIL market sm_week red twin (the share rounded down) PASSED"; exit 1; else echo "market sm_week red twin (SM_RED_SHARE, p1v-: a window's share rounded down): FAILs, as it must"; fi
	@if SM_CHECK_ONLY=p1v ASAN_OPTIONS=detect_leaks=0 sh tests/market/check.sh $(OUT)/sm_run_red_seq tests/market/sample $(OUT)/market-seqred >/dev/null 2>&1; then echo "FAIL market sm_week red twin (the old sequential order) PASSED"; exit 1; else echo "market sm_week red twin (SM_RED_SEQ, p1v-: the instances one after another, MC 01/12 item 68's old order): FAILs, as it must"; fi
	@SM_RUN_P1_TEST=1 SM_RUN_P1=tests/market/sample/winh-p1-calm-s1.bin:56 SM_RUN_DIVS=tests/market/sample/divs-p1-calm-s1.txt ASAN_OPTIONS=detect_leaks=0 sh tests/market/expect.sh 'sm_run: P1 refusals' 'market P1 refusals' $(OUT)/sm_run tests/market/sample/world.smw tests/market/sample/tables-p1-calm-s1.smt calm 1 /dev/null /dev/null 1
	@SM_RUN_P1_TEST=2 SM_RUN_P1=tests/market/sample/winh-p1-calm-s1.bin:56 SM_RUN_DIVS=tests/market/sample/divs-p1-calm-s1.txt ASAN_OPTIONS=detect_leaks=0 sh tests/market/expect.sh 'sm_run: P1 rewind' 'market P1 rewind' $(OUT)/sm_run tests/market/sample/world.smw tests/market/sample/tables-p1-calm-s1.smt calm 1 /dev/null /dev/null 1
	@if SM_RUN_P1_TEST=2 SM_RUN_P1=tests/market/sample/winh-p1-calm-s1.bin:56 SM_RUN_DIVS=tests/market/sample/divs-p1-calm-s1.txt ASAN_OPTIONS=detect_leaks=0 perl -e 'alarm 60; exec @ARGV' $(OUT)/sm_run_red_bguard tests/market/sample/world.smw tests/market/sample/tables-p1-calm-s1.smt calm 1 /dev/null /dev/null 1 >/dev/null 2>&1; then echo "FAIL market P1 rewind red twin (no begin guard) PASSED"; exit 1; else echo "market P1 rewind red twin (SM_RED_BGUARD: no begin guard - share()'s T - b wraps, the step runs past its window or never ends; killed at 60 s): FAILs, as it must"; fi
	@ASAN_OPTIONS=detect_leaks=0 sh tests/market/expect.sh 'market need cursors' '' sh tests/market/needcur.sh $(OUT)/sm_run tests/market/sample $(OUT)/market-needcur
	@SM_RUN_NNEW_TEST=1 ASAN_OPTIONS=detect_leaks=0 sh tests/market/expect.sh 'sm_run: nnew test' 'market nnew test' $(OUT)/sm_run tests/market/sample/world.smw tests/market/sample/tables-calm-s1.smt calm 1 /dev/null /dev/null 1
	@SM_RUN_GAME_TEST=1 ASAN_OPTIONS=detect_leaks=0 sh tests/market/expect.sh 'sm_run: game test' 'market game test' $(OUT)/sm_run tests/market/sample/world.smw tests/market/sample/tables-calm-s1.smt calm 1 /dev/null /dev/null 1
	@SM_RUN_LOANREC_TEST=1 ASAN_OPTIONS=detect_leaks=0 sh tests/market/expect.sh 'sm_run: loanrec test' 'market loanrec test' $(OUT)/sm_run tests/market/sample/world.smw tests/market/sample/tables-calm-s1.smt calm 1 /dev/null /dev/null 1
	@SM_RUN_LOANFIFA_TEST=1 ASAN_OPTIONS=detect_leaks=0 sh tests/market/expect.sh 'sm_run: loanfifa test' 'market loanfifa test' $(OUT)/sm_run tests/market/sample/world.smw tests/market/sample/tables-calm-s1.smt calm 1 /dev/null /dev/null 1
	@SM_RUN_HLOAN_TEST=1 ASAN_OPTIONS=detect_leaks=0 sh tests/market/expect.sh 'sm_run: hloan test' 'market hloan test' $(OUT)/sm_run tests/market/sample/world.smw tests/market/sample/tables-calm-s1.smt calm 1 /dev/null /dev/null 1
	@if SM_RUN_HLOAN_TEST=1 ASAN_OPTIONS=detect_leaks=0 $(OUT)/sm_run_red_hlguard tests/market/sample/world.smw tests/market/sample/tables-calm-s1.smt calm 1 /dev/null /dev/null 1 >/dev/null 2>&1; then echo "FAIL market hloan red twin (no human-loan guard) PASSED"; exit 1; else echo "market hloan red twin (SM_RED_HLGUARD: sm_note_move sells a human loan): FAILs, as it must"; fi
	@if SM_RUN_HLOAN_TEST=1 ASAN_OPTIONS=detect_leaks=0 $(OUT)/sm_run_red_hright tests/market/sample/world.smw tests/market/sample/tables-calm-s1.smt calm 1 /dev/null /dev/null 1 >/dev/null 2>&1; then echo "FAIL market hloan red twin (RIGHT choice not stored) PASSED"; exit 1; else echo "market hloan red twin (SM_RED_HRIGHT: sm_loan_right stores nothing): FAILs, as it must"; fi
	@if SM_RUN_HLOAN_TEST=1 ASAN_OPTIONS=detect_leaks=0 $(OUT)/sm_run_red_hrsettle tests/market/sample/world.smw tests/market/sample/tables-calm-s1.smt calm 1 /dev/null /dev/null 1 >/dev/null 2>&1; then echo "FAIL market hloan red twin (CPU rule for a human RIGHT) PASSED"; exit 1; else echo "market hloan red twin (SM_RED_HRSETTLE: the CPU rule settles a human RIGHT): FAILs, as it must"; fi
	@if SM_RUN_HLOAN_TEST=1 ASAN_OPTIONS=detect_leaks=0 $(OUT)/sm_run_red_bworth tests/market/sample/world.smw tests/market/sample/tables-calm-s1.smt calm 1 /dev/null /dev/null 1 >/dev/null 2>&1; then echo "FAIL market hloan red twin (bonus worth 0) PASSED"; exit 1; else echo "market hloan red twin (SM_RED_BWORTH: a bonus worth nothing, the deal 1 under refused): FAILs, as it must"; fi
	@if SM_RUN_LNTOMB_RED=1 SM_RUN_LOANREC_TEST=1 ASAN_OPTIONS=detect_leaks=0 $(OUT)/sm_run tests/market/sample/world.smw tests/market/sample/tables-calm-s1.smt calm 1 /dev/null /dev/null 1 >/dev/null 2>&1; then echo "FAIL market loanrec red twin (tombstones dropped at save) PASSED"; exit 1; else echo "market loanrec red twin (the open instance's tombstones dropped at save): FAILs, as it must"; fi
	@if SM_RUN_LNROLL_RED=1 SM_RUN_LOANREC_TEST=1 ASAN_OPTIONS=detect_leaks=0 $(OUT)/sm_run tests/market/sample/world.smw tests/market/sample/tables-calm-s1.smt calm 1 /dev/null /dev/null 1 >/dev/null 2>&1; then echo "FAIL market loanrec red twin (tombstones compacted at the roll) PASSED"; exit 1; else echo "market loanrec red twin (the tombstones compacted at the roll, not the close): FAILs, as it must"; fi
	@if SM_RUN_LOANREC_TEST=1 ASAN_OPTIONS=detect_leaks=0 $(OUT)/sm_run_red_lnroom tests/market/sample/world.smw tests/market/sample/tables-calm-s1.smt calm 1 /dev/null /dev/null 1 >/dev/null 2>&1; then echo "FAIL market loanrec red twin (no ln_cap check) PASSED"; exit 1; else echo "market loanrec red twin (SM_RED_LNROOM: no ln_cap check): FAILs, as it must"; fi
	@if SM_RUN_MKT_TEST=1 ASAN_OPTIONS=detect_leaks=0 $(OUT)/sm_run_red_nohtail tests/market/sample/world.smw tests/market/sample/tables-calm-s1.smt calm 1 /dev/null /dev/null 2 >/dev/null 2>&1; then echo "FAIL market host-tail red twin (the writer drops HOSTX) PASSED"; exit 1; else echo "market host-tail red twin (SM_RED_NOHTAIL: the writer drops HOSTX, reload != continuous): FAILs, as it must"; fi
	@SM_RUN_SEOPEN_TEST=1 ASAN_OPTIONS=detect_leaks=0 sh tests/market/expect.sh 'sm_run: seopen test' 'market seopen test' $(OUT)/sm_run tests/market/sample/world.smw tests/market/sample/tables-calm-s1.smt calm 1 /dev/null /dev/null 1
	@SM_CHECK_ONLY=wr- SM_RUN_MKT_TEST=1 SM_RUN_MKT_EVERY=1 ASAN_OPTIONS=detect_leaks=0 sh tests/market/expect.sh 'market:' 'market roll (Q5 = B: wr-, windows open across the season roll; NAME.MKT at every step boundary, every roll week included):' sh tests/market/check.sh $(OUT)/sm_run tests/market/sample $(OUT)/market-roll
	@SM_RUN_AGEING_TEST=1 ASAN_OPTIONS=detect_leaks=0 sh tests/market/expect.sh 'sm_run: ageing test' 'market ageing test' $(OUT)/sm_run tests/market/sample/world.smw tests/market/sample/tables-calm-s1.smt calm 1 /dev/null /dev/null 1
	@sh tests/market/arena.sh $(OUT)/sm_run tests/market/sample $(OUT)/market-arena
	@nm $(MARKET_I486) | awk '$$1 == "U" { print $$2 }' | sort -u > $(OUT)/market_u.txt
	@nm $(MARKET_I486) $(OUT)/swc_i486.o | awk 'NF == 3 && $$2 ~ /[TDBRC]/ { print $$3 }' | sort -u > $(OUT)/market_d.txt
	@if [ -n "$$(comm -23 $(OUT)/market_u.txt $(OUT)/market_d.txt)" ]; then echo "the market's i486 objects need symbols from outside:"; comm -23 $(OUT)/market_u.txt $(OUT)/market_d.txt; exit 1; fi
	@echo "market i486 objects: nothing from outside but format/ (no libc, no memcpy / memset, no 64-bit division)"

.PHONY: market market-check

# the same on a real world, from the Mod's oracle (MOD=<a swos-9697-mod checkout with tools/cpumarket>, WORLD=<a pack
# dir>; minutes: the oracle is Python). Milestone 3: WORLD=<World 2026-27> SEASONS=20.
market-world: market
	@if [ -z "$(MOD)" ] || [ -z "$(WORLD)" ]; then echo "market-world: MOD=<mod checkout> WORLD=<world dir> [SEASONS=20] [SEEDS=1] [PROFILES='calm realistic']"; exit 2; fi
	sh tests/market/world.sh $(OUT)/sm_run $(MOD) $(WORLD) $(OUT)/market-world $(or $(SEASONS),20) "$(or $(SEEDS),1)" "$(or $(PROFILES),calm realistic)"

.PHONY: market-world

# the 486 bench (tests/market/dos, docs/market.md section 5): BENCH.COM (nasm: XMS + 32-bit flat protected mode, no
# extender) and BENCH.BIN (the market's own i486 objects + bench.c, ld.lld flat binary at 4 MB). The state comes from
# sm_run SM_RUN_DUMP=S:DIR; tests/market/dos/run.sh DIR runs it in DOSBox-X at fixed cycles and checks it.
LLD       ?= ld.lld
NASM      ?= nasm
MARKET_DOS = $(OUT)/market-dos

$(MARKET_DOS)/BENCH.BIN: tests/market/dos/bench.c tests/market/dos/entry.S tests/market/dos/link.ld $(MARKET_I486) $(OUT)/swc_i486.o $(MARKET_H)
	@mkdir -p $(MARKET_DOS)
	$(CC) $(I486) -Imarket -Iformat -c -o $(MARKET_DOS)/bench.o tests/market/dos/bench.c
	$(CC) -target i686-unknown-none-elf -march=i486 -c -o $(MARKET_DOS)/entry.o tests/market/dos/entry.S
	$(LLD) -m elf_i386 -T tests/market/dos/link.ld --oformat=binary -o $@ $(MARKET_DOS)/entry.o $(MARKET_DOS)/bench.o \
	    $(MARKET_I486) $(OUT)/swc_i486.o

$(MARKET_DOS)/BENCH.COM: tests/market/dos/loader.asm
	@mkdir -p $(MARKET_DOS)
	$(NASM) -f bin -o $@ $<

market-dos: $(MARKET_DOS)/BENCH.BIN $(MARKET_DOS)/BENCH.COM

.PHONY: market-dos

# MARKET.BIN's objects (MC 13/11, option B): the i486 market + the format reference, a section per function / item
# so mkmarketbin.py's link (--gc-sections from sm_abi) keeps only what the table reaches. The blob itself is the
# Mod's: tools/cpumarket/mkmarketbin.py SCE_DIR OUT (it runs this target).
BLOB_SRC  = market/sm_abi.c market/sm_market.c market/sm_rules.c market/sm_pidmap.c market/sm_smw.c market/sm_skills.c market/sm_mkt.c market/sm_week.c format/swc_format.c
BLOB_I486 = $(patsubst %.c,$(OUT)/market_blob/%.o,$(notdir $(BLOB_SRC)))

$(OUT)/market_blob/%.o: market/%.c $(MARKET_H) | $(OUT)
	@mkdir -p $(OUT)/market_blob
	$(CC) $(I486) -ffunction-sections -fdata-sections -Imarket -Iformat -c -o $@ $<

$(OUT)/market_blob/swc_format.o: format/swc_format.c format/swc_format.h | $(OUT)
	@mkdir -p $(OUT)/market_blob
	$(CC) $(I486) -ffunction-sections -fdata-sections -Iformat -c -o $@ $<

market-blob: $(BLOB_I486)
	@printf '%s\n' $(BLOB_I486) > $(OUT)/market_blob/objects.txt
