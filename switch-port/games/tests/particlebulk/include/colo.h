// Stand-in for host/colo.h (tests/particlebulk host_test): a guest address is a plain pointer here
#pragma once
#include <stdint.h>
typedef uint32_t u32;
typedef int32_t s32;
typedef uintptr_t gptr;
static inline void* G(gptr a) { return (void*)a; }
void colo_log(const char* fmt, ...);
