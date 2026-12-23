/* The Switch port has no GBA link: mGBA is not built (port patch 116), so the GBA core's functions (ext/gba_link/colo_gba.h)
 * answer for a GBA that can't be made. gba.c logs colo_mgba_new's reason and leaves the socket empty, as with no cable; the
 * rest is only ever called for a core that exists. */
#ifdef __SWITCH__
#include "../ext/gba_link/colo_gba.h"
#include <stdio.h>

ColoGBA* colo_mgba_new(const char* bios, const char* rom, const char* save, char* err, size_t errlen)
{
    (void)bios; (void)rom; (void)save;
    if (errlen) snprintf(err, errlen, "no GBA link in the Switch port");
    return NULL;
}
void colo_mgba_free(ColoGBA* g) { (void)g; }
void colo_mgba_reset(ColoGBA* g) { (void)g; }
int64_t colo_mgba_run(ColoGBA* g, int32_t cycles) { (void)g; return cycles; }
uint32_t colo_mgba_frequency(const ColoGBA* g) { (void)g; return 16777216; }
int colo_mgba_joybus(ColoGBA* g, uint8_t data[5]) { (void)g; (void)data; return 0; }
void colo_mgba_set_keys(ColoGBA* g, uint16_t keys) { (void)g; (void)keys; }
int colo_mgba_listening(const ColoGBA* g) { (void)g; return 0; }
void colo_mgba_on_frame(ColoGBA* g, ColoGBAFrame cb, void* ctx) { (void)g; (void)cb; (void)ctx; }
size_t colo_mgba_audio(ColoGBA* g, int16_t* out, size_t frames) { (void)g; (void)out; (void)frames; return 0; }
unsigned colo_mgba_audio_rate(const ColoGBA* g) { (void)g; return 32768; }
void colo_mgba_flush_save(ColoGBA* g) { (void)g; }
const char* colo_mgba_title(const ColoGBA* g) { (void)g; return ""; }
int colo_mgba_has_ereader(const ColoGBA* g) { (void)g; return 0; }
int colo_mgba_ereader_card(ColoGBA* g, const void* data, size_t size) { (void)g; (void)data; (void)size; return 0; }
void colo_mgba_set_log(void (*fn)(int level, const char* message)) { (void)fn; }
#endif
