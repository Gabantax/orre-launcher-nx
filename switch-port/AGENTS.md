# Notes for AI agents: the Switch port

Read [README.md](README.md) first ("What is where", "Changing the Switch port", "Moving to a newer PC port"). This file adds what an agent gets wrong without it. The repo-wide [../AGENTS.md](../AGENTS.md) (changelog rule) applies too.

## Ground rules

- **Never edit the PC port.** Everything Switch-only lives in `switch-port/`. The PC port and the decomps are fetched into `work/` at the commits in `pins.env` and patched at build time. Never edit `work/pokemon-colosseum*` directly.
- **One purpose per patch.** Each `games/port-patches/NN-name.patch` starts with a `# why:` line (what broke, where, and when it was seen), and every change it makes is guarded with `#ifdef __SWITCH__`. A patch must not change the PC build.
- **No game data in the repo.** No ISOs, no files extracted or made from a disc or ROM: generations files, language packs, hero-vehicles, cries, models, save files. Those are made on the player's PC (`sd-extras.js`) and copied to the SD card. Shader seeds (`shader-keys-seed*.bin`, renderer state keys) and the NROs (release ZIP only, never committed) are fine.
- **Test on a real Switch.** Citron (the emulator) is a smoke test at most. It differs on threads, memory unmapping, CPU cores (0-3 vs. the console's 0-2), timing and controllers. "Works in Citron" proves nothing about a crash on hardware.
- **Commit only when the maintainer asks**, after they have tested on hardware.

## How the maintainer wants the code (applies to every change)

- **Same as the PC port, on the Switch.** The Switch launcher has what the PC launcher has: gameplay features and launcher extras alike. Only what makes no sense on the console stays out (120 fps, fullscreen, VSync, renderer choice, auto-update, Discord, usage data, setup wizard), each with its reason in `switch.json`. Don't rebuild a feature the PC port has in a Switch-only way: port the PC's own logic (`../src`, the pinned game) and test it against the PC's output. If the Switch can't do part of it, say so in the report instead of dropping it quietly.
- **Reuse before you write.** Look for what the repo already has (`ui.h`, `fsutil`, `bytes.h`, `disc.c`, `teambuild.c`'s save access, the PC's JS data) and use it. A second copy of a helper is a bug: put it in one place and call it from both. Before adding a function, grep for one that does the same.
- **The smallest complete change.** No code nobody asked for, no options or wrappers "for later", no abstraction for one caller. Delete what the change makes dead. Lazy about the solution, never about finishing every part the task needs (callers, tests, fixtures).
- **A modular UI, like HTML/CSS templates.** Pages are built from the blocks in `ui.h` (`framed`, `hit`, `modal`, `stepper`, `picker`, `list_follow`, `tabs`/`tabs_s`, `page_head`, `sprite`, `button`, `field`, `check`, ...). A new page uses them; it does not draw its own border, focus ring, dialog, scroller or chip row. If a block is missing a parameter, extend the block (defaults keep old callers unchanged), don't copy it. Pages are registered once in the `PAGES` table (`state.h`, `launcher.c`): draw, activate, answer, focus, hints, enter, leave live with the page, not in `if` chains in `launcher.c`.
- **Tables come from the PC's JS, not from hand-copied C.** Growth names, forms, mechanics, learnsets, text tables: `gen.js`/`tables.js` write them into `launcher_tables.h` from the pinned launcher, so a PC update flows through. Don't paste a PC table into C.
- **Efficient by default.** No file, network or disc access inside a per-frame draw or inside a loop over items (n+1). No linear search inside a loop over a table (n^2): build an index once. Cache what only changes with the data (`tb_problems`, sprite results, directory sizes) and remember failures so they aren't retried every frame. Nothing that can block (network, big directory walks, deleting thousands of files) runs on the UI thread: use a worker and show "counting...". Network connects have a timeout and a backoff.
- **Write files so a crash can't lose them.** Horizon's `rename()` doesn't replace a file, so use `fsutil` (`fs_replace`, `fs_write_atomic`), never `unlink` then `rename`.
- **Comments for the next maintainer.** Each file starts with what it is for and who uses it; each non-obvious function says why it exists (a Horizon quirk, a thread rule, who owns the memory, a layout number from the PC launcher). Don't comment what the name already says.
- **Structure.** `launcher/src/host/` is grouped by purpose (see the table below), file names unique across folders (objects are named by file name). New code goes where it belongs; the build finds `host/**/*.c`.
- **No ROMs and no copyrighted files in the repo tree, `work/` included.** `work/` is git-ignored, but nothing disc-derived or copyrighted lives in it either: no ISO, `.rvz`, save, texture pack, model, cry, language pack, or file `sd-extras.js` and friends made from a disc (`generations/`, `story/data.txt`, `walks.bin`, `hero-vehicles/`, ...). Keep those in a folder outside the repo, pass them to tools by path, and send the tools' output there too (`--sd <folder outside the repo>`). Before you commit or publish: `git status` shows none of them, and a stray copy gets deleted, not ignored.
- **Third-party code goes in cleanly.** A library, font, certificate list or helper from someone else is fetched at a pinned version (`pins.env`, `setup.sh`) or, when it must be vendored, sits in its own folder with its licence file and a note of where and which version it came from (e.g. `ca_roots.h`: source and date in its header). Never edit it in place: patch it at build time like the PC port (`games/port-patches`, one purpose per patch). Check the licence allows redistribution before it enters the repo. Game assets and the game's own data are never third-party code: see the rule above.
- **Never delete or overwrite the maintainer's files**: ISOs, `.rvz`, saves. Look at what a path is before `rm`.
- **Before you call it done:** `-fsyntax-only` of `launcher.c` (with and without `-DORRE_LAUNCHER`) in the container, then a real build of all three NROs. Say what was *not* checked (usually: the console).

## Where things are

| Path | What |
| --- | --- |
| `pins.env` | PC port (`PORT_COMMIT`, `XD_PORT_COMMIT`) and decomp commits |
| `games/` | One folder for both games. `work/pokemon-colosseum/switch` and `work/pokemon-colosseum-xd/switch` are symlinks to it; the game is the checkout the link sits in, or `COLO_GAME=xd` |
| `games/port-patches/` | Patches to the PC port, applied in name order to both games' trees |
| `games/src/` | Switch-only files (`host/horizon.c`, `ext/sms_gx/src/gx_gxthread.cpp`, `tools/link_switch.py`, ...), copied into the tree |
| `games/decomp-patches/`, `games/decomp-patches-xd/` | Patches to the game code (decomp) |
| `games/work/<colosseum\|xd>/tree` | The prepared tree a build uses (generated, git-ignored) |
| `launcher/gen.js` + `launcher/switch.json` | Make the Switch launcher's data from the PC launcher's `src/` (`index.html`, JS) **at `LAUNCHER_COMMIT`** (`pins.env`; `setup.sh` extracts it with `git archive`), not the repo's current `src/`. Switch differences go in `switch.json` |
| `launcher/src/host/` | The launcher's C (one copy for both games and the Orre Launcher). `launcher.c` (frame loop, input, the `PAGES` table, pages not yet in their own file) and `launcher.h` sit at the top; the rest is grouped by purpose, each folder on the compiler's include path (`#include "ui.h"`, no folder in the path):<br>`ui/` the building blocks (`ui.h`), shared page state (`state.h`) and the pages (`pokepage.h`, `teampage.h`, `storypage.h`, `managepage.h`)<br>`core/` helpers with no game knowledge: `bytes.h`, `vec3.h`, `fsutil` (atomic writes)<br>`net/` online rooms, trades, replays, TLS (`swonline`, `ca_roots.h`)<br>`team/` the team builder, rules and move legality (`teambuild`, `movesources.h`; `teambuild.c` also holds the save, trade and GBA-import code)<br>`save/` DS/3DS import (`importds`), Colosseum/XD number mapping (`gamenums.h`)<br>`story/` the Story editor's data and compile (`storyedit`)<br>`model/` everything read from the disc: `disc` (ISO, FSYS, LZSS), the Pokédex (`dexdisc`, `dexhsd`, `dexmodel`, `dexwalk`), `heroretarget`, `jukebox`, `title_logo`, `discheck.h`<br>`shadowtrade/` Shadowtrade (`SHADOWTRADE.md` in `launcher/` explains it) |
| `launcher/orre/` | The Orre Launcher build (one Homebrew entry for both games) |
| `sd-card/` | Release `settings.txt` per game, every option commented out |
| `sd-extras.js`, `story-data.js`, `team-data.js` | Run on a PC: make the disc-derived files for the SD card |

## Building

- `./setup.sh build` builds Colosseum, `COLO_GAME=xd ./setup.sh build` builds XD, `./setup.sh orre` builds the Orre Launcher (after both). Results: see README's Build table.
- The build runs in podman. From a sandbox (Flatpak) podman is only reachable via `flatpak-spawn --host sh -c 'cd <switch-port> && ./setup.sh build'`.
- `prepare.py` writes only changed files, so builds are incremental. If a log shows `stub: __wrap_X`, an old object was renamed by `link_switch.py`: delete that `.o` and rebuild.
- `gen.js` prints `index.html changed since launcher/pc-ids.txt: new ...` when the PC launcher has new settings. It's a to-do list (port the row or leave it out in `switch.json`), not an error.
- A Mesa rebuild changes the shader cache identity: the first start after it recompiles every shader (minutes). Warn the tester.

## Making a change

1. Edit in `games/work/colosseum/tree` (both games share `port-patches` and `src`; files under `host/xd/` are XD's).
2. Build both games.
3. Carry it back: `cd work/pokemon-colosseum && python3 switch/refresh-patches.py` (into the last patch touching each file), or `--into NN-name <files>` for a new patch. Then add the `# why:` line to a new patch by hand.
4. **`--into` only works if NN-name is the last patch touching that file.** When you change a line an earlier patch added and a later patch also touches the file, `refresh-patches.py` refuses. Edit the earlier patch's `+` line by hand instead (same line count keeps the hunks valid), then rebuild and grep the tree to confirm.
5. Edit `launcher/switch.json` as text. Loading and dumping it with a JSON library reformats the whole file and buries the change in a huge diff.

## Runtime pitfalls (each one cost a hardware crash)

- **The GX thread.** On the Switch, sms_gx runs GX calls on its own thread (`gx_gxthread.cpp`) and GL calls on a GL thread fed by a single-producer ring. Any renderer function that host code calls from the game's thread (`GXPC_*` switches, anything that calls `flushBatch()`) must be forwarded through `gx_gxthread.cpp` (`GXT_ASYNC` / `GXT_SYNC` / a hand-written `__wrap_`). Otherwise two threads write the GL ring, and the crash looks like this: `instruction abort` on the GL thread (`gx::glt::threadMain`) at a garbage PC. `link_switch.py` wraps every `__wrap_<name>` defined in `gx_gxthread.o` automatically. A pointer argument whose memory the caller reuses must be copied into the queued lambda (see `__wrap_GXPC_SetViewFix`).
- **Controllers.** devkitPro's SDL reads the handheld and controller 1 as one joystick 0 (`padInitializeDefault`). Separating them needs libnx directly (`horizon.c colo_switch_split_pad`, `COLO_COOP_PADS=handheld`). Don't swap Npad assignments: SDL shows the controller applet on type changes.
- **Files.** Horizon's `rename()` does not replace an existing file: move the old one aside first (patch 86). While `fsFileRead` reads into memory, the kernel unmaps those pages; another thread touching them faults (hardware only). Disc reads go through a host buffer for that reason.
- **Exiting.** Every exit of a game that ran ends the whole process (`svcExitProcess`). The Homebrew loader can't load another NRO over a game's memory and threads.
- **Clocks and cores.** The process gets CPU cores 0-2 only. Compare frame times only at equal clocks (the log prints them).
- **Co-op.** Colosseum's field menu runs inside `heroMoveMain` and draws its own frames there. Host code that runs "once a field frame" does not run while a menu is open, so state can lag behind (patches 90, 94). Split-screen draws the field twice, so it is paced at 30 in the field and 60 in battles (patch 93, `fp_paced_low`).

## Testing on hardware

- Getting NROs onto the console: an FTP server homebrew on the Switch (for example ftpd or sys-ftpd) is the quickest. Upload the NROs to `sdmc:/switch/orre-launcher/...`, read them back and compare md5 before you call a build ready. Many FTP servers stop while a game runs. `nxlink` from the Homebrew Menu (Y) works too.
- Live logs: set `COLO_LOG_HOST=<PC ip>` in the game's `settings.txt` and listen on TCP port 28771 on the PC (nxlink's stdio port, as `nxlink -s` does). Without a listener, each start writes `logs/<game>-<date>.log` on the SD card (last ten kept).
- Crash reports: `<game folder>/crashes/crash-*.txt` (registers, frames, recent log), and Atmosphère's `/atmosphere/crash_reports`. To resolve a frame: host ELF address = frame − anchor + `nm build/colosseum.elf | grep colo_profile_anchor`. The anchor's runtime value is in the log line `profile: sampling ... (anchor 0x...)` (with `COLO_PROFILE=1`), or use a frame whose function you know. Then run `addr2line -fCe build/colosseum.elf <addr>`.
- Debug patches (`59*-debug-*`, `67-debug-*`) do nothing unless their env var is set. Release `settings.txt` (`sd-card/`) sets none.

## Updating to a newer PC port

1. Back up `switch-port/` (without `work/`) before you start.
2. The game pins are never typed by hand: `./setup.sh fetch` (`pins.js`) sets them to what the newest stable launcher release (`v*.*.*` upstream) builds, so the Switch plays online with its players; then build both games. Patches follow the pins: redo those that stop applying. `LAUNCHER_COMMIT` (set by hand) is the launcher sources the features come from and may be ahead: what the pinned game can't do is gated off at build time (`gen.js`, `LNC_GAME_*`, from `src/main.js` `onlineFeatures`' markers). Gate a new feature that needs the game with those.
3. A patch that no longer applies stops `prepare.py`. Redo that patch against the new code, keeping its purpose and `# why:`. Don't merge it into another patch.
4. Port new PC launcher rows that make sense on the Switch, or list them with a reason in `switch.json`, so `gen.js`'s report stays meaningful. Then update `launcher/pc-ids.txt`.
5. Build all three NROs and test on hardware: boot, a field, a battle, saving, the launcher's pages.
6. Upstream features that change frame timing or memory (120 fps, larger memory windows) usually need a Switch decision. Hide them in `switch.json` rather than porting them blindly.

## Release

The release ZIP holds one `switch/orre-launcher/` folder:
- `orre-launcher.nro`;
- `colosseum/`: `colosseum.nro`, `bindings.txt`, `settings.txt` from `sd-card/`, `shader-keys-seed.bin`;
- `pokemon-xd/`: `xd.nro`, `bindings.txt`, `settings.txt`, and `shader-keys-seed-xd.bin` renamed to `shader-keys-seed.bin`.

No ISOs, no disc-derived files, no logs. Build it from the trees you tested, and check each NRO's md5 against the one on the test console.
