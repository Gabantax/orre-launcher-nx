/* Rui's and the motorcycle's colours as the PC launcher makes them (src/hero-colors.js: classify, references,
 * blendEdges, ramp, recolor), for the Customize preview and the textures the game is given. The heroes keep the
 * launcher's simpler repaint. Parity test: launcher/test/herocolor-test.sh. */
#ifndef HEROCOLOR_H
#define HEROCOLOR_H
#include <stdint.h>

#define HC_REGIONS 16

/* one texture of a model: rgba is the caller's, the rest hc_prepare's (hc_free) */
typedef struct { int w, h; const uint8_t* rgba; uint8_t *mask, *second, *mix, *light; int face; } HcTexture;
typedef struct { int has; uint8_t rgb[3]; double lightness; } HcRef;   /* a region's typical colour on the disc */

/* Sorts every texture of one model into `hero`'s regions (an index of colo_hero_colors): 0 out of memory */
int hc_prepare(int hero, HcTexture* t, int n, HcRef refs[HC_REGIONS]);
/* Repaints rgba (a texture hc_prepare sorted) into out with the chosen colours (rgb[r*3..], set[r]) */
void hc_recolor(int hero, const HcTexture* t, const HcRef refs[HC_REGIONS], const uint8_t* rgb, const uint8_t* set, uint8_t* out);
void hc_free(HcTexture* t, int n);
#endif
