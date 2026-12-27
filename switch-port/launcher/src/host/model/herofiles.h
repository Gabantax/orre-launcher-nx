/* An imported character (glbimport.h) as the games play it: the PC launcher's src/imported-hero.js and imported-moves.js in C. */
#ifndef HEROFILES_H
#define HEROFILES_H
#include <stddef.h>
#include "glbimport.h"

typedef struct { unsigned char* data; size_t size; } HeroBuf;   /* malloc'd */
/* the animations the character stands, walks and runs with (imported-moves.js ROLES): an index of its clips, or -1 for the
 * game's hero's moves moved onto it */
enum { HERO_IDLE, HERO_WALK, HERO_RUN, HERO_ROLES };
/* What an import that never picked plays: the animations named for them (hero-colors.js rolesOf) */
void herofiles_default_roles(const GlbClip* clips, int nclips, int roles[HERO_ROLES]);

/* A game's files of a character, COLO_HERO_MODEL: field.dat, battle.pkx, (XD) fit.txt, and the rides between places with it
 * on them (vehicles/<archive>/<entry>.dat) */
#define HERO_FILES 24
typedef struct { int n; struct { char path[64]; HeroBuf data; } file[HERO_FILES]; char rides_failed[256]; } HeroOut;
/* Made from the .glb, its converted model (`pkx`, glb_convert with NULL options) and the game's models on the player's disc
 * (Colosseum's GC6E01 or XD's GXXE01). 1, or 0 with why (nothing to free then). */
int herofiles_build(const char* iso, int xd, const unsigned char* glb, size_t nglb, const unsigned char* pkx, size_t npkx,
                    const int roles[HERO_ROLES], HeroOut* out, char* why, size_t ws);
void herofiles_free(HeroOut* out);
/* a file of `data` (taken over) added */
int herofiles_add(HeroOut* out, const char* path, HeroBuf data);
/* Can the game's moves be put on this converted model (imported checkStands)? */
int herofiles_stands(const unsigned char* pkx, size_t n, char* why, size_t ws);
#endif
