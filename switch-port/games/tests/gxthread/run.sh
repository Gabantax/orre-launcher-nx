#!/bin/sh
# Gate test, on the PC, of the GX thread's queue (games/src/ext/sms_gx/src/gx_gxthread.cpp as the port patches leave it;
# 99zzzzzm: commands made visible a KiB at a time, at once at waits and frame ends). ThreadSanitizer.
# $1: the patched tree's ext/sms_gx/src (default: games/work/colosseum/tree/ext/sms_gx/src, after a build)
#  queue_test: the queue's code taken out of gx_gxthread.cpp (from g_running to the end of namespace gxt), with a real
#  GX thread: order of commands and pipe bytes under load, syncs, finish, ring wraps, what a store holds back
set -e
D=$(cd "$(dirname "$0")" && pwd)
G=$D/../..
X=${1:-$G/work/colosseum/tree/ext/sms_gx/src}
grep -q 'publishNow' "$X/gx_gxthread.cpp" || { echo "FAIL: $X has no port patch 99zzzzzm (build first, or give a patched tree)"; exit 1; }
T=$(mktemp -d); trap 'rm -f "$T"/*; rmdir "$T"' EXIT
python3 -I - "$X/gx_gxthread.cpp" > "$T/queue_extract.inc" <<'PY'
import sys
src = open(sys.argv[1]).read()
i = src.index('std::atomic<bool> g_running{false};')
j = src.index('}  // namespace gxt\n', i)
import platform
q = src[i:j]
if platform.machine() not in ('aarch64', 'arm64'):   # (the spin's hint is AArch64's)
    q = q.replace('__asm__ __volatile__("yield")', '__asm__ __volatile__("" ::: "memory")')
print(q)
# where the game may stop sending, the queue is made visible at once (a frame's end left in what a store holds back
# would wait for the next frame's first call)
# (and the frame's end wakes a sleeping GX thread, which would find it only at its 2 ms timeout)
for head, call in (('void __wrap_GXCopyDisp(', 'gxt::wake()'), ('void __wrap_GXSetDrawDone(', 'gxt::wake()'),
                   ('void wake() {', 'publishNow()'), ('void mainWait(const C& cond) {', 'publishNow()')):
    k = src.index(head)
    if call not in src[k:src.index('\n}\n', k)]:
        sys.exit('FAIL: %s has no %s' % (head, call))
m = src[src.index('#define GXT_PUBLISH_NOW'):src.index('#define GXT_ASYNC')]
if 'gxt::publishNow()' not in m or 'gxt::wake()' not in m:
    sys.exit('FAIL: GXT_PUBLISH_NOW publishes or wakes nothing')
PY
${CXX:-c++} -std=gnu++20 -O1 -g -Wall -Wextra -Wno-unused-parameter -Werror -fsanitize=thread -D__SWITCH__ -I"$T" -I"$X" \
    -I"$G/src/host" -o "$T/queue" "$D/queue_test.cpp" -pthread
# (a held-back command nothing makes visible hangs a wait: the timeout says so)
timeout 30 "$T/queue" || { echo "FAIL queue_test: exit $? (124: a wait never ended)"; exit 1; }
