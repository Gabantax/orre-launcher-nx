# uam as a library

The deko3d renderer (`SMS_GX_BACKEND=deko3d`, `src/ext/sms_gx/src/gldk`) compiles its shaders with uam, devkitPro's deko3d shader compiler (https://github.com/devkitPro/uam, version 1.1.0, commit `5a5afc2`, the newest there is). uam is a command line tool; the renderer needs it inside the game. `../build-uam.sh` fetches devkitPro/uam at that commit, applies `uam-library.patch`, makes the bison/flex/mako outputs with `generate.sh` and builds the static library `uamlib`.

`uam-library.patch` adds `uam_api.h` / `uam_api.cpp` (init / compile / shutdown: GLSL in, DKSH bytes out), a `CMakeLists.txt` (no meson) and these changes to uam's sources. The changes were made by the SwitchWakerHD project and are marked `SwitchWakerHD patch N` in the sources, as uam's zlib license asks for altered versions (see `../../THIRD-PARTY.md`):

1. Real mutexes in Mesa's `c11/threads.h` (upstream's is a single-threaded stub). uam is still not reentrant: compile on one thread.
2. `DekoCompiler::WriteDksh` gives the DKSH bytes in memory.
3. A log callback instead of `fprintf(stderr)`, also for Mesa's and nv50_ir's messages.
4. No `exit()` or `abort()` out of a compile: a fatal error returns to `CompileGlsl`, which fails.
5. `uam::init(true)` keeps Mesa's built-in GLSL functions and type tables between compiles (about 20 % faster).
6. The scheduling data of an instruction starts at 0x7e0. Upstream read uninitialised memory there, so the same shader could compile to different bytes.
7. No dual issue in the Maxwell scheduler: it made 4x8-pixel blocks of lit surfaces flicker.
8. Stall count 2 before a new block, as Mesa 20.1 has it: without it a register was overwritten before an interpolation read it (flickering specks in alpha masks).
9. A compile's memory is freed (linked shaders, program parameters, nv50's binary).

With changes 6 to 8 the DKSH bytes differ from the stock `uam` tool's; the renderer's shader cache holds the patched compiler's output.
