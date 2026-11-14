/* swcc slot4 (engine milestone C): the slot-4 reserved windows from each league's swc/1.8 `calendar`, as the Mod's
   tools/fport.py --json prints them (swcc/slot4.c). Returns the JSON text (malloc'd; free()), or NULL with
   "line:col: message" in err. */
#ifndef SWCC_SLOT4_H
#define SWCC_SLOT4_H
#include <stddef.h>
char *swcc_slot4(const char *text, size_t len, char *err, size_t errn);
#endif
