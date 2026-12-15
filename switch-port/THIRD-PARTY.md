# Third-party code in the deko3d renderer

`SMS_GX_BACKEND=deko3d` (`games/src/ext/sms_gx/src/gldk`) draws through deko3d and compiles its shaders with uam. Both are linked into the game NROs of the release. Neither is in this repository's source: libdeko3d comes from the devkitPro toolchain image, uam from devkitPro's repository, which the build fetches, plus `games/uam/uam-library.patch`.

## deko3d (libdeko3d)

- What: the Switch's graphics API (`deko3d.h`, `libdeko3d.a`), shipped with libnx in devkitPro.
- Author: fincs, https://github.com/devkitPro/deko3d
- License: zlib-style, "Copyright (C) 2018-2020 fincs" (the header's text is the same as uam's below).

## uam (the deko3d shader compiler)

- What: compiles GLSL to deko3d's `.dksh` shader code. The renderer uses it as a library (`uam::init`, `uam::compile`, `uam::shutdown`) and keeps the result in a cache file on the SD card.
- Version: uam 1.1.0, https://github.com/devkitPro/uam at `5a5afc2` (the newest commit there).
- Author: Copyright (C) 2018-2020 fincs. uam imports parts of the Mesa 3-D graphics library and of nouveau's code generator.
- Where this build gets it: `games/build-uam.sh` clones devkitPro/uam at that commit, applies `games/uam/uam-library.patch` and builds the static library `uamlib` (see `games/uam/README.md`). The patch adds a library interface and nine changes to uam's sources; they were made by the SwitchWakerHD project (https://github.com/centollOS/SwitchWakerHD) and are marked `SwitchWakerHD patch N` in the sources, as zlib asks for altered versions.
- What this build does to it: `build-uam.sh` links the library into one object and gives every symbol except `uam::init`, `uam::compile` and `uam::shutdown` a `uam_` prefix, so that uam's own copy of Mesa's GLSL front end does not clash with the Mesa the game links. No source is edited.

### License of uam's own files (zlib)

```
Copyright (C) 2018-2020 fincs

This software is provided 'as-is', without any express or implied
warranty.  In no event will the authors be held liable for any
damages arising from the use of this software.

Permission is granted to anyone to use this software for any
purpose, including commercial applications, and to alter it and
redistribute it freely, subject to the following restrictions:

1. The origin of this software must not be misrepresented; you
   must not claim that you wrote the original software. If you use
   this software in a product, an acknowledgment in the product
   documentation would be appreciated but is not required.
2. Altered source versions must be plainly marked as such, and
   must not be misrepresented as being the original software.
3. This notice may not be removed or altered from any source
   distribution.
```

### License of the Mesa parts (MIT)

uam's `mesa-imported/` folder is a derivative of the Mesa 3-D graphics library. The default Mesa license, from uam's `LICENSE`:

```
Copyright (C) 1999-2007  Brian Paul   All Rights Reserved.

Permission is hereby granted, free of charge, to any person obtaining a
copy of this software and associated documentation files (the "Software"),
to deal in the Software without restriction, including without limitation
the rights to use, copy, modify, merge, publish, distribute, sublicense,
and/or sell copies of the Software, and to permit persons to whom the
Software is furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included
in all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS
OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.  IN NO EVENT SHALL
THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

Each source file in `mesa-imported/` carries its own header; see https://www.mesa3d.org/license.html.
