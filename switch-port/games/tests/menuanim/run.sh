#!/bin/sh
# Gate test, on the PC, of host/menuanim.c: the menus' animations faster, and nothing else.
set -e
D=$(cd "$(dirname "$0")" && pwd)
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
printf '#include <stdint.h>\ntypedef int32_t s32; typedef uint32_t u32, gptr; typedef uint8_t u8; typedef int8_t s8;\n' > "$T/colo.h"
${CC:-cc} -std=gnu99 -O1 -g -Wall -I"$T" -fsanitize=address,undefined -fno-sanitize-recover=all -o "$T/t" "$D/test.c"
"$T/t"
COLO_MENU_ANIM=1 "$T/t" off
