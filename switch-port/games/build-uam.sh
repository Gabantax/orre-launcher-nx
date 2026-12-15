#!/bin/sh
# uam (devkitPro's deko3d shader compiler, https://github.com/devkitPro/uam) as a library, then as one object with only
# uam::init, uam::compile and uam::shutdown visible: it carries its own copy of Mesa's GLSL front end, whose symbols would
# clash with the Mesa the game links (the Switch's EGL and OpenGL). The library is devkitPro/uam plus uam/uam-library.patch
# (see uam/README.md). Used by sms_gx's src/gldk. Prints the object's path; build-host.sh sets COLO_GLDK_UAM to it and
# GLDK_UAM_DIR to the folder with uam_api.h (<object's folder>/uam). Needs the build container (switch/run-in-container.sh).
#   UAM_REPO   the devkitPro/uam checkout (default ../deps/uam; fetched at commit 5a5afc2, the newest, when it is missing)
set -e
here=$(cd "$(dirname "$0")" && pwd)
P=$(cd "$here/.." && pwd)
repo=${UAM_REPO:-${COLO_DEPS:-$(dirname "$P")/deps}/uam}
commit=5a5afc2
if [ ! -d "$repo/mesa-imported" ]; then
  git clone -q https://github.com/devkitPro/uam.git "$repo"
  git -C "$repo" checkout -q $commit
fi
out=${COLO_GLDK_OUT:-$P/build/gldk}
mkdir -p "$out"
if [ ! -f "$out/uam_hidden.o" ] || [ "$here/uam/uam-library.patch" -nt "$out/uam_hidden.o" ]; then
  # the checkout's files at the commit, our patch on them, the bison/flex/mako outputs (a folder of its own, made again each time)
  rm -rf "$out/uam" "$out/build"
  mkdir -p "$out/uam"
  git -C "$repo" archive $commit | tar -x -C "$out/uam"
  (cd "$out/uam" && patch -s -p1 < "$here/uam/uam-library.patch" && "$here/uam/generate.sh")
  # a small project of its own: add_subdirectory(uam) builds the library
  cat > "$out/CMakeLists.txt" <<CM
cmake_minimum_required(VERSION 3.20)
project(gldk_uam C CXX)
add_subdirectory($out/uam uam)
CM
  [ -f "$out/build/Makefile" ] || $DEVKITPRO/portlibs/switch/bin/aarch64-none-elf-cmake -S "$out" -B "$out/build" -DCMAKE_BUILD_TYPE=Release > /dev/null
  cmake --build "$out/build" -j"${JOBS:-4}" --target uamlib > /dev/null
  aarch64-none-elf-ld -r --whole-archive "$out/build/uam/libuamlib.a" -o "$out/uam_all.o"
  # Hiding the symbols is not enough: COMDAT groups (vtables, inline functions) are merged by name, so the game's Mesa would be
  # linked against the discarded copies. Every defined symbol except the three gets a uam_ prefix.
  aarch64-none-elf-nm --defined-only -P "$out/uam_all.o" | awk '$1!="_ZN3uam4initEb" && $1!="_ZN3uam8shutdownEv" && $1!="_ZN3uam7compileENS_5StageEPKc" {print $1" uam_"$1}' | sort -u > "$out/rename.txt"
  aarch64-none-elf-objcopy --strip-debug --redefine-syms="$out/rename.txt" \
      --keep-global-symbol=_ZN3uam4initEb --keep-global-symbol=_ZN3uam8shutdownEv --keep-global-symbol=_ZN3uam7compileENS_5StageEPKc \
      "$out/uam_all.o" "$out/uam_hidden.o"
  rm -f "$out/uam_all.o"
fi
echo "$out/uam_hidden.o"
