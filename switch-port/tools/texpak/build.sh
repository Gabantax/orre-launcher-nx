#!/bin/sh
# Builds texpak (the PC tool that makes the Switch's textures.pak). Fetches bc7enc_rdo (the encoders) into work/deps once.
set -e
H=$(cd "$(dirname "$0")" && pwd)
SP=$(cd "$H/../.." && pwd)
DEPS=$SP/work/deps
[ -d "$DEPS/bc7enc_rdo" ] || git clone -q --depth 1 https://github.com/richgel999/bc7enc_rdo.git "$DEPS/bc7enc_rdo"
STB=$SP/work/pokemon-colosseum/ext/sms_gx/src/third_party
[ -f "$STB/stb_image.h" ] || { echo "texpak: no $STB/stb_image.h: run ./setup.sh fetch first"; exit 1; }
mkdir -p "$SP/work/texpak"
g++ -O2 -std=c++17 -pthread -I"$STB" -I"$DEPS/bc7enc_rdo" "$H/texpak.cpp" "$DEPS/bc7enc_rdo/bc7enc.cpp" "$DEPS/bc7enc_rdo/rgbcx.cpp" \
  -o "$SP/work/texpak/texpak"
echo "built $SP/work/texpak/texpak"
