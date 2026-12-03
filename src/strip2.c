/* The strip kit (strip.c) again, for bank 2 (SEQ 0l): the same code under strip2_ names (strip.h), so a bank-2 page
   (keystrip2.c) calls nothing in the cave. build.sh hashes strip.c and strip.h into the bank 2 id with it. */
#define STRIP_B2
#include "strip.c"
