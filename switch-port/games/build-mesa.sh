#!/bin/sh
# Builds Mesa for the Switch with its shader cache (devkitPro's switch-mesa 20.1.0-5 has it off): the
# same source and patches as devkitPro's package, then switch/mesa-shader-cache.patch, installed into
# ../deps/mesa/install (switch/build-host.sh links against it from then on). Runs in the build container.
set -e
P=$(cd "$(dirname "$0")/.." && pwd)
D=${COLO_DEPS:-$(dirname "$P")/deps}
# devkitPro's package recipes at the commit this port was built with (switch-mesa 20.1.0-5)
DKP_COMMIT=5c46517a8a1a1f0939a90b8068655ea00fa125b9
mkdir -p "$D/mesa" && cd "$D/mesa"
[ -d "$D/dkp-packages/switch/mesa" ] || { git clone -q --filter=blob:none --sparse https://github.com/devkitPro/pacman-packages.git "$D/dkp-packages" && git -C "$D/dkp-packages" sparse-checkout set switch/mesa && git -C "$D/dkp-packages" checkout -q "$DKP_COMMIT"; }
if [ ! -d mesa-20.1.0-rc3 ]; then
    curl -fsSLo mesa-20.1.0-rc3.tar.xz https://archive.mesa3d.org/older-versions/20.x/mesa-20.1.0-rc3.tar.xz
    echo "c90b75ea34302ebde9b81b87c5642fa864c40fe9c4ad34ce0793170c1413168d  mesa-20.1.0-rc3.tar.xz" | sha256sum -c
    tar xf mesa-20.1.0-rc3.tar.xz
    (cd mesa-20.1.0-rc3 && for f in switch-mesa-20.1.0-5.patch gl_XML.py.patch glX_XML.py.patch; do patch -p1 -s -i "$D/dkp-packages/switch/mesa/$f"; done &&
     patch -p1 -s -i "$P/switch/mesa-shader-cache.patch" && patch -p1 -s -i "$P/switch/mesa-shader-stats.patch")
fi
# today's newlib has timespec_get, which this Mesa would otherwise define itself
/opt/devkitpro/meson-toolchain.sh switch > crossfile.txt
sed -i "s/^c_args = \['-D__SWITCH__',/c_args = ['-D__SWITCH__','-DHAVE_TIMESPEC_GET',/; s/^cpp_args = \['-D__SWITCH__',/cpp_args = ['-D__SWITCH__','-DHAVE_TIMESPEC_GET',/" crossfile.txt
cd mesa-20.1.0-rc3
[ -f build/build.ninja ] || meson setup --buildtype=plain --cross-file=../crossfile.txt --default-library=static \
    --prefix=/opt/devkitpro/portlibs/switch --libdir=lib build -Db_ndebug=true -Dshader-cache=true
ninja -C build -j"${JOBS:-8}"
rm -rf ../install && DESTDIR="$PWD/../install" ninja -C build install > /dev/null
echo "Mesa with its shader cache: $D/mesa/install/opt/devkitpro/portlibs/switch/lib"
