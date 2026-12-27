// Stand-in for sms_gx's gx_gxthread.h (tests/particlebulk host_test): the queue's pipe end, recorded
#pragma once
#include <stdint.h>
namespace gx {
namespace gxt {
extern bool t_forward;
inline bool forwardPipe() { return t_forward; }
void pipeBytes(const void* bytes, uint32_t n);
}  // namespace gxt
}  // namespace gx
