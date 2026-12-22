/* Stand-in for libnx's switch.h in the alarm test (tests/osalarm): host/os.c built for the Switch on the PC */
#pragma once
#include "switch/types.h"
#define CUR_THREAD_HANDLE 0xFFFF8000u
static inline u32 svcGetThreadId(u64* id, u32 handle) { (void)handle; *id = 1; return 0; }
