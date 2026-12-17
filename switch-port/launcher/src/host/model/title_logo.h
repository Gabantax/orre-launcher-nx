#ifndef COLO_TITLE_LOGO_H
#define COLO_TITLE_LOGO_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

int title_logo_extract(const char* iso, const char* game_id, int xd,
                       uint8_t** rgba, int* width, int* height,
                       char* error, size_t error_size);
void title_logo_free(void* rgba);
/* one frame of the game's own movie as RGBA, for the Play page's backdrop (free it with title_logo_free) */
int title_backdrop_extract(const char* iso, const char* game_id, int xd,
                           uint8_t** rgba, int* width, int* height,
                           char* error, size_t error_size);

#ifdef __cplusplus
}
#endif

#endif
