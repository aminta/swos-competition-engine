/* swcc slot4 (engine milestone C): the slot-4 reserved windows from each league's swc/1.8 `slot4` member, as the Mod's
   tools/fport.py --json prints them (swcc/slot4.c). Returns the JSON text (malloc'd; free()), or NULL with
   "line:col: message" in err. */
#ifndef SWCC_SLOT4_H
#define SWCC_SLOT4_H
#include <stddef.h>
char *swcc_slot4(const char *text, size_t len, char *err, size_t errn);
/* one slot4 member (a parsed league competition's member), checked as swcc slot4 reads it: 0, or the errors (the first
   as "line:col: message" in err) */
struct JNode;
int swcc_slot4_check(struct JNode *cal, char *err, size_t errn);
/* after a check that returned 0: its divisions, its windows (sorted by division, B, E, user; E 65535 = the season
   end) and a division's last league unit before u (-1 none) -- swcc's port-stage check (milestone C) */
int  swcc_slot4_ndiv(void);
int  swcc_slot4_nwin(void);
void swcc_slot4_win(int i, int *div, int *b, int *e, const char **user);
int  swcc_slot4_prev(int div, int u);
#endif
