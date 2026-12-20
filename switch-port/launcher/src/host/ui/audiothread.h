/* The launcher's audio callbacks run on SDL's audio thread, which SDL makes on the creating (main) thread's core at the
 * main thread's priority. Horizon doesn't share a core between threads of one priority by time: while the main thread
 * draws a long frame, the callback waits, its 16 ms buffer runs dry and the sound breaks up. So the first call of each
 * callback on its thread moves that thread to core 2 (beside the music's maker, below it at 0x30) and above the main
 * thread (0x2C): it wakes on time and does little. Nothing off the Switch. */
#pragma once
#ifdef __SWITCH__
#include <switch.h>
static inline void audio_thread_settle(void)
{
    static __thread int settled;
    if (settled) return;
    settled = 1;
    svcSetThreadCoreMask(CUR_THREAD_HANDLE, 2, 1u << 2);
    svcSetThreadPriority(CUR_THREAD_HANDLE, 0x28);
}
#else
static inline void audio_thread_settle(void) {}
#endif
