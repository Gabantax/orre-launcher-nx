/* The start screen's actors (ui/titlestage.h): their models made from the player's disc as the Pokédex makes its own
 * (dexdisc.c, dexhsd.c), each held at its idle, and kept in <game folder>/cache/title-models.bin. No drawing here, so
 * it runs on a thread of its own and on a PC (launcher/test/titlestage-test.sh). */
#ifndef COLO_TITLEMODELS_H
#define COLO_TITLEMODELS_H
#include <stddef.h>

enum { TITLE_ACTORS = 3 };
/* per actor a dexmodel.c payload, malloc'd (dexmodel_load takes it) */
typedef struct { unsigned char* payload[TITLE_ACTORS]; size_t size[TITLE_ACTORS]; int cached; } TitleSet;   /* cached: read from the cache */

/* The set for Colosseum (xd 0: Wes, Umbreon, Espeon) or XD (Shadow Lugia, Michael, Eevee) from `iso`, from the cache
 * in `dir` when it is that disc's. 1 when all are there; 0 with why (the set is then empty), or when *quit became set
 * between two actors. */
int titlemodels_load(int xd, const char* iso, const char* dir, TitleSet* out, const int* quit, char* why, size_t ws);
void titlemodels_free(TitleSet* s);

#endif
