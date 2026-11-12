# The CPU clubs' transfer market (market/, docs/market.md): oracle v3i (the Mod's tools/cpumarket/oracle_i.py) in
# freestanding C. `make market-check`: the host runner against the synthetic world's goldens (tests/market/sample)
# and the i486 objects with nothing from outside but the format reference. Not in `test` yet (milestone 2 review).
MARKET      = market/sm_market.c market/sm_rules.c
MARKET_H    = market/swosmarket.h market/sm_rules.h format/swc_format.h
MARKET_I486 = $(OUT)/market_i486/sm_market.o $(OUT)/market_i486/sm_rules.o

$(OUT)/sm_run: tests/market/sm_run.c $(MARKET) $(FORMAT) $(MARKET_H) | $(OUT)
	$(CC) -std=c99 -O1 -g -Wall -Wextra -Wno-missing-field-initializers $(SANITIZE) -Imarket -Iformat -o $@ \
	    tests/market/sm_run.c $(MARKET) $(FORMAT)

$(OUT)/market_i486/%.o: market/%.c $(MARKET_H) | $(OUT)
	@mkdir -p $(OUT)/market_i486
	$(CC) $(I486) -Imarket -Iformat -c -o $@ $<

market: $(OUT)/sm_run $(MARKET_I486)

market-check: market $(OUT)/swc_i486.o
	SM_RUN_FULLTEST=1 ASAN_OPTIONS=detect_leaks=0 sh tests/market/check.sh $(OUT)/sm_run tests/market/sample $(OUT)/market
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
