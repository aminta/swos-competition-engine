/* sm_abi.c - MARKET.BIN's entry table (MC 13/11, option B; swosmarket.h "MARKET.BIN"). Linked first in the blob
   (section .smabi, mkmarketbin.py's script), compiled for the i486 blob only (`make market-blob`). */
#include "swosmarket.h"

__attribute__((section(".smabi"), used)) const SmAbi sm_abi = {
    SM_ABI_VERSION, sizeof(SmAbi), SM_ABI_SIZES,
    sm_init, sm_room, sm_window, sm_window_begin, sm_window_step, sm_note_move, sm_note_new,
    sm_season_end, sm_season_end_begin, sm_season_end_step, sm_league_begin, sm_league_step, sm_league_tables,
    sm_compact, sm_hash, sm_pidmap_open, sm_pidmap_loc, sm_pidmap_retired, swc_init, swc_fnv1a, swc_fnv1a_more,
    sm_kind_names, sm_reason_names, sm_smw_begin, sm_smw_feed, sm_smw_end, sm_q_skills, sm_gen_pos,
    sm_mkt_save, sm_mkt_begin, sm_mkt_feed, sm_mkt_end, sm_note_game, sm_note_gone, sm_game_rec,
    sm_drv_plan, sm_week, sm_loan, sm_loan_right, sm_bonus_worth,
};
