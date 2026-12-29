/* The game's names host/packsd.c's index needs, for the PC program (export.c) */
#pragma once
#include <stdint.h>
#include <stdio.h>
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef uint64_t u64; typedef uint32_t gptr;
#ifdef __cplusplus
extern "C"
#endif
void colo_log(const char* fmt, ...);
