#!/bin/sh
# Gate test, on the PC, of the shader packs (docs/shader-packs.md; games/src/ext/sms_gx/src/gx_shaderpack_format.h):
# pack.txt and its limits, the words a pack may not use, the frame rate guard, and every pack of sd-card/ put into the
# port's own present pass, rewritten for the Switch (gldk_rewrite.cpp) and compiled (glslangValidator; also uam, the
# Switch's own compiler, when it is there).
# $1: the patched tree (default: games/work/colosseum/tree, after a build)
# PICTURE=game.ppm OUT=folder: draws each pack over that picture with this PC's OpenGL, as the console would (EGL).
set -e
D=$(cd "$(dirname "$0")" && pwd)
G=$D/../..
TREE=${1:-$G/work/colosseum/tree}
X=$G/src/ext/sms_gx/src
[ -z "$PACKS" ] || export PACKS
PACKS=${PACKS:-$G/../sd-card/switch/orre-launcher/shaderpacks}
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
R=$TREE/ext/sms_gx/src/gx_render.cpp
grep -q 'shaderpackDraw' "$R" || { echo "FAIL: $R has no port patch 212 (build first)"; exit 1; }
# the present pass as the port has it
{ sed -n '/^#define SMS_COLOR_CORRECT_GLSL/,/^  "}\\n"$/p' "$R"; sed -n '/^static const char\* kScaleFs = /,/^)";$/p' "$R"; } > "$T/present.inc"
FLAGS="-std=gnu++17 -O1 -g -Wall -Wextra -Werror -I$X -I$T"
${CXX:-c++} $FLAGS -fsanitize=address,undefined -fno-sanitize-recover=all -o "$T/test" "$D/test.cpp" "$X/gldk/gldk_rewrite.cpp"
"$T/test" "$PACKS" "$T"
n=0
for f in "$T"/*.frag "$T"/*.vert; do
    n=$((n + 1))
    if command -v glslangValidator >/dev/null; then glslangValidator "$f" > "$T/log" || { cat "$T/log"; echo "FAIL: $(basename "$f")"; exit 1; }; fi
    UAM=${UAM:-${DEVKITPRO:-/opt/devkitpro}/tools/bin/uam}
    if [ -x "$UAM" ]; then
        s=${f##*.}
        "$UAM" -s "$s" -o "$T/o.dksh" "$f" > "$T/log" 2>&1 && [ -s "$T/o.dksh" ] || { cat "$T/log"; echo "FAIL (uam): $(basename "$f")"; exit 1; }
        echo "uam: $(basename "$f") $(stat -c %s "$T/o.dksh") bytes"
    fi
done
echo "$n shaders compile"
if [ -n "$PICTURE" ]; then
    ${CXX:-c++} $FLAGS -o "$T/render" "$D/render.cpp" -lEGL -lGL
    mkdir -p "$OUT"
    "$T/render" "$PACKS" "$PICTURE" "$OUT"
fi
echo "PASS: shaderpacks"
