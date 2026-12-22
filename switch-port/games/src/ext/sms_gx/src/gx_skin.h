/* FROZEN contract between games/src/host/nativeskin.c and sms_gx (docs/native-skin.md 2.4): change only through the project lead. */
/* gx_skin.h: native drawing of skinned (envelope) models (port, Switch). Everything here runs on the game thread. */
#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
enum { GXSKIN_MAX_ENV = 512, GXSKIN_MAX_POBJ = 128, GXSKIN_SLOTS = 10, GXSKIN_ENV_FLOATS = 24 };
enum { GXSKIN_FREE = 0, GXSKIN_PENDING = 1, GXSKIN_READY = 2, GXSKIN_FAILED = 3 };

typedef struct {
    uint32_t dl_phys;                       /* ptrToPhys(G(pobj->display)): as the 0x40 command carries it; the GX thread
                                               takes physToPtr(dl_phys) (gx_fifo.cpp:151, masks 0x3FFFFFFF) as the
                                               DL cache key, the same pointer callDisplayListAt uses in Colosseum
                                               (list) and on XD's snapshot path (physToPtr(h.phys)) */
    uint32_t dl_size;                       /* n_display << 5 */
    uint16_t slot_env[GXSKIN_SLOTS];        /* vertex matrix index 3k -> palette entry; 0xFFFF unused */
} GXSkinPObj;

int      GXSkin_CanEmit(void);              /* 0: SMS_GX_SKIN=0, renderer not ready, a display list is being recorded */
uint32_t GXSkin_MeshNew(void);              /* a free id (generation << 16 | slot), state PENDING; 0: none free */
uint32_t GXSkin_MeshState(uint32_t id, uint32_t present[4]);   /* the state; when READY, the mask of the PObjs built */
void     GXSkin_Build(uint32_t id, uint32_t npobj, const GXSkinPObj* p);
/* entries first_env .. first_env+nenv-1 (24 floats each); split internally into pieces of at most 40 entries (3840 bytes),
 * each its own PALETTE command */
void     GXSkin_Palette(uint32_t id, uint32_t first_env, uint32_t nenv, const float* rows);
void     GXSkin_Draw(uint32_t id, uint32_t first, uint32_t count);
void     GXSkin_Free(uint32_t id);
#ifdef __cplusplus
}
#endif
