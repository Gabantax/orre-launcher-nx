#!/bin/sh
# Gate test, on the PC: port patch 217 (key files keep whole records). Takes the key file functions out of a built
# tree's gx_shader.cpp (work/<game>/tree) and runs test.cpp on them. ASan/UBSan.
set -e
D=$(cd "$(dirname "$0")" && pwd)
S=$D/../../work/${COLO_GAME:-colosseum}/tree/ext/sms_gx/src/gx_shader.cpp
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
sed -n '/^static const char kKeyMagic/,/^static FILE\* s_keyOut/p' "$S" | sed '/^#ifdef __SWITCH__$/d;/^#endif$/d;/^static FILE\* s_keyOut/d' > "$T/keyfile.inc"
grep -q keysFileWhole "$T/keyfile.inc" || { echo "FAIL: patch 217 is not in the tree"; exit 1; }
[ "$(grep -c 'keysFileWhole(s_dkPrepOut);\|keysFileWhole(out);' "$S")" = 3 ] || { echo "FAIL: a .prepared writer has stdio's own buffer"; exit 1; }
${CXX:-c++} -std=gnu++17 -g -Wall -Wextra -Werror -fsanitize=address,undefined -I"$T" -o "$T/test" "$D/test.cpp"
"$T/test" "$T/keys.bin"
