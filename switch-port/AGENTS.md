# Notes for AI agents: the Switch port

Read [README.md](README.md) first ("What is where", "Changing the Switch port", "Moving to a newer PC port"). This file adds what an agent gets wrong without it. The repo-wide [../AGENTS.md](../AGENTS.md) (changelog rule) applies too.

## Ground rules

- **Never edit the PC port.** Everything Switch-only lives in `switch-port/`. The PC port and the decomps are fetched into `work/` at the commits in `pins.env` and patched at build time. Never edit `work/pokemon-colosseum*` directly.
- **One purpose per patch.** Each `games/port-patches/NN-name.patch` starts with a `# why:` line (what broke, where, and when it was seen), and every change it makes is guarded with `#ifdef __SWITCH__`. A patch must not change the PC build.
- **No game data in the repo.** No ISOs, no files extracted or made from a disc or ROM: generations files, language packs, hero-vehicles, cries, models, save files. Those are made on the player's PC (`sd-extras.js`) and copied to the SD card. Shader seeds (`shader-keys-seed*.bin`, renderer state keys) and the NROs (release ZIP only, never committed) are fine.
- **Test on a real Switch.** Citron (the emulator) is a smoke test at most. It differs on threads, memory unmapping, CPU cores (0-3 vs. the console's 0-2), timing and controllers. "Works in Citron" proves nothing about a crash on hardware.
- **Commit only when the maintainer asks**, after they have tested on hardware.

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
| `launcher/src/host/` | The launcher's C (one copy for both games and the Orre Launcher): `launcher.c`, `swonline.c` (online rooms), `storyedit.c`, `teambuild.c`, page headers |
| `launcher/test/` | Byte-equality tests of the C ports against the PC launcher's JS (story editor, teams, story party). Run them after touching those files |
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
2. Set the commits in `pins.env`, then `./setup.sh fetch` and build both games. The pins belong together: `LAUNCHER_COMMIT` is the PC launcher release whose games are `PORT_COMMIT`/`XD_PORT_COMMIT` (0.7.1: `7cae8a1`), so the Switch plays online with that release's players. Syncing the fork's `main` with upstream changes nothing in a Switch build until these pins move.
3. A patch that no longer applies stops `prepare.py`. Redo that patch against the new code, keeping its purpose and `# why:`. Don't merge it into another patch.
4. Port new PC launcher rows that make sense on the Switch, or list them with a reason in `switch.json`, so `gen.js`'s report stays meaningful. Then update `launcher/pc-ids.txt`.
5. Re-run the `launcher/test/` parity tests, build all three NROs and test on hardware: boot, a field, a battle, saving, the launcher's pages.
6. Upstream features that change frame timing or memory (120 fps, larger memory windows) usually need a Switch decision. Hide them in `switch.json` rather than porting them blindly.

## Release

The release ZIP holds one `switch/orre-launcher/` folder:
- `orre-launcher.nro`;
- `colosseum/`: `colosseum.nro`, `bindings.txt`, `settings.txt` from `sd-card/`, `shader-keys-seed.bin`;
- `pokemon-xd/`: `xd.nro`, `bindings.txt`, `settings.txt`, and `shader-keys-seed-xd.bin` renamed to `shader-keys-seed.bin`.

No ISOs, no disc-derived files, no logs. Build it from the trees you tested, and check each NRO's md5 against the one on the test console.
