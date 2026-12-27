/* Stand-in for libnx's switch.h in the card test: the tick clock, which the test's own armGetSystemTick (harness.c)
 * also uses to hold the card's thread at the start of a write (ct_gate) */
#include <stdint.h>
uint64_t armGetSystemTick(void);
static inline uint64_t armTicksToNs(uint64_t t) { return t; }
