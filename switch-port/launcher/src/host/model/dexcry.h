/* A Pokémon's cry from the player's disc, as the game plays it (the PC launcher's src/pokemon-cries.js and xd-disc.js).
 * Colosseum: a MusyX sound effect (species row's voice -> sound table -> group's FX -> macro -> sample, DSP-ADPCM).
 * XD: a stream of its own (voice -> sound table -> stream file table -> stm_se_nakigoe*.fsys). Pure C. */
#ifndef COLO_DEXCRY_H
#define COLO_DEXCRY_H
#include <stddef.h>
#include <stdint.h>

typedef struct { int16_t* pcm; int frames, rate; float gain; } DexCry;   /* mono, malloc'd; gain: an effect's own volume (its macro's), 0..1 */

/* The cry of a National number on the disc at iso: 1, or 0 with why. */
int dexcry_disc(const char* iso, int national, DexCry* out, char* why, size_t ws);

/* A sound effect of the general group (the menus' and field's) by its sound id, as the game's menus play it: 1, or 0
 * with why. */
int dexcry_effect(const char* iso, int sound, DexCry* out, char* why, size_t ws);
/* The cry made ready to be played at rate (to): converted with a windowed-sinc filter (the game's DSP filters too; a
 * linear step from 11025 Hz mirrors its top octave into the audible band, heard as distortion) and its gain taken in
 * (then 1). 1, or 0 when out of memory (the cry is then left as it was). */
int dexcry_resample(DexCry* c, int to);
/* n of them with one read of the disc: how many were found (out[i].pcm NULL for one that wasn't; why when any is missing) */
int dexcry_effects(const char* iso, const int* sounds, int n, DexCry* out, char* why, size_t ws);

#endif
