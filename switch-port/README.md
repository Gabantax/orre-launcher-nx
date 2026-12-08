# Nintendo Switch port

> **Experimental.** The base game of Pokémon Colosseum and Pokémon XD should play through on the Switch, but some of the PC version's extra features may not work yet. **Online play is missing** on the Switch. Fast-forward works (hold L+R).

## Install from the GitHub release

**No game files and no ISOs come with the release.** You need your own discs of both games.

1. Download the release ZIP. It holds a single `switch` folder.
2. Copy that `switch` folder onto your SD card's root (it merges with the `switch` folder already there). You then have:
   ```
   sdmc:/switch/orre-launcher/orre-launcher.nro
   sdmc:/switch/orre-launcher/colosseum/
   sdmc:/switch/orre-launcher/pokemon-xd/
   ```
3. Put an unpacked ISO of your own North American disc into each game's folder:
   - Pokémon Colosseum (GC6E01, revision 0) → `sdmc:/switch/orre-launcher/colosseum/`
   - Pokémon XD: Gale of Darkness (GXXE01, revision 0) → `sdmc:/switch/orre-launcher/pokemon-xd/`
4. Start the Orre Launcher from the Homebrew Menu in **title mode**: hold R while starting a game from the HOME menu. Album (applet) mode does not have enough memory.

The Orre Launcher holds both games: pick one with its tabs (or Y), set it up, press Play. The first start of each game compiles every shader behind a loading screen (a few minutes); later starts load from the cache in seconds.

## What this folder is

Everything needed to build the Pokémon Colosseum and Pokémon XD PC port as Switch homebrew apps (`colosseum.nro`, `xd.nro`, and the Orre Launcher that starts both), for consoles running Atmosphère. The build needs no game files. You need your own disc images only on the Switch, to play.

The PC port is never changed. This folder holds only the Switch port's own changes. Building fetches the PC port and the decomps at the commits in [`pins.env`](pins.env), then puts them together.

## Playing: performance and a small overclock

Both games draw at the Switch screen's own resolution instead of scaling the GameCube's picture up:

| | Handheld | Docked |
| --- | --- | --- |
| Pokémon Colosseum | 1.5x (720 lines) | 1.5x (720 lines, scaled to 1080) |
| Pokémon XD | 1.5x (720 lines) | 2.25x (1080 lines) |

While a game runs, the port raises the GPU clock to the highest stock clock of the mode it is in (460.8 MHz handheld, 768 MHz docked). It never lowers a clock another program has set higher.

At stock clocks most of both games holds 60 frames a second. A few busy places at the higher resolution do not: Pokémon XD's Gateon Port and Cipher's lab run at about 50 handheld, because the GPU cannot shade that many pixels in time. **For a steadier 60, play with a small GPU overclock**: at 614.4 MHz handheld, with the CPU at its stock 1020 MHz, the lab held 59 to 60 in our tests and Gateon Port 52 to 60 (its busiest views also wait on the CPU). You need an overclocking sysmodule for Atmosphère for that (sys-clk, for example). Overclocking makes the console warmer and drains the battery faster; keep to modest values.

Lowering the resolution in the launcher (Settings → Graphics) brings back 60 at stock clocks instead, at a softer picture.

## How the Switch version differs from the PC version

The Switch launcher is made from the PC launcher's own settings (`launcher/gen.js` reads them), so the options and their meaning are the same. These are different or missing on the Switch:

- **Frame rate:** the Switch shows 60 frames a second at most (no 120 fps); vsync is always on. Fast-forward (hold L+R) and the faster battle speed run the game's clock faster, in longer steps per frame.
- **Resolution and graphics:** each mode has its own defaults (above) instead of the PC's graphics presets. The renderer is OpenGL (Mesa) only. Anisotropic filtering is 4x, MSAA off.
- **Shaders:** the first start compiles every shader behind a loading screen (a few minutes); later starts load from the cache in seconds.
- **HD models in Pokémon XD** (detailed people in the field) cost frames on the console and are off until you turn them on (Settings → Graphics → HD models).
- **Files the PC launcher makes from your disc** (later generations, language packs, randomizer Pokémon packs) are made on a PC and copied over (see below).
- **Controls:** ZL and ZR are buttons, not analog triggers. The button layout is in `bindings.txt`.
- **Left out:** windowed and fullscreen modes, displays, background input, Discord presence, automatic updates (updates come as new NROs) and usage reports.

## Build

You need Linux, `git` and `podman`.

```sh
cd switch-port
./setup.sh
```

The first run takes a while. It fetches the PC port and the decomps into `work/`, builds the build container from [`port/Containerfile`](port/Containerfile) (devkitPro's devkitA64 image plus zig, LLVM and Mesa's build tools), builds Mesa 20.1 with the port's patches, and then builds Colosseum. `COLO_GAME=xd ./setup.sh` does the same for Pokémon XD, and once both are built, `./setup.sh` also builds the Orre Launcher. Later runs only rebuild what changed.

| Result | Path |
| --- | --- |
| Colosseum | `port/work/tree/build/colosseum.nro` |
| Pokémon XD | `port-xd/work/tree/build/xd-game/xd.nro` |
| Orre Launcher | `orre/work/orre-launcher.nro` |

You can also run each step on its own: `./setup.sh fetch`, `image`, `mesa`, `build`, `orre`. Pokémon XD is built with `COLO_GAME=xd` in front: `COLO_GAME=xd ./setup.sh build`.

### Pokémon XD

XD is built apart from Colosseum, with files of its own: `port-xd/` (its patches, Switch-only files and scripts) on its own checkout of the PC port, `work/pokemon-colosseum-xd`, at `XD_PORT_COMMIT` in [`pins.env`](pins.env). Colosseum builds from `port/` on its own checkout at `PORT_COMMIT`.

## The Orre Launcher: one entry for both games

`./setup.sh orre` (after both games are built; plain `./setup.sh` does it too) builds `orre/work/orre-launcher.nro`: the launcher both NROs have built in (`port/src/host/launcher.c` with `ORRE_LAUNCHER`), with both games' settings, saves and discs. Its game picker (the tabs, or Y) switches between them in place; Play writes that game's `launcher.env`, leaves `launcher.go` beside it and has the Homebrew loader start the game's NRO, which then opens without a launcher of its own. An emulator that opens an NRO itself has no Homebrew loader, so it cannot start a game from there.

## Install on the Switch

Everything goes in one folder, `sdmc:/switch/orre-launcher/`, so the Homebrew Menu shows one entry (it lists a folder's own NRO and nothing deeper):

```
sdmc:/switch/orre-launcher/orre-launcher.nro
sdmc:/switch/orre-launcher/colosseum/    colosseum.nro, bindings.txt, settings.txt, shader-keys-seed.bin, your GC6E01 .iso
sdmc:/switch/orre-launcher/pokemon-xd/   xd.nro, bindings.txt, settings.txt, shader-keys-seed.bin, your GXXE01 .iso
```

1. Copy the NROs, [`port/bindings.txt`](port/bindings.txt), each game's `shader-keys-seed.bin` (`port/`, `port-xd/`) and each game's `settings.txt` ([`sd-card/switch/orre-launcher/`](sd-card/switch/orre-launcher/)) there. Or take the release ZIP, which holds all of it in place.
2. Put an unpacked ISO of your own North American disc in each game's folder (Colosseum GC6E01, XD GXXE01, revision 0).
3. Start the Orre Launcher from the Homebrew Menu in title mode: hold R while starting a game. Album (applet) mode does not have enough memory.

Settings are in the Orre Launcher, and a few more in each game's `settings.txt`. Each start writes its own log, `logs/<game>-YYYYMMDD-HHMMSS.log` in the game's folder (the last ten kept), and the launcher's is `logs/orre-launcher.log` in the Orre Launcher's.

## What the PC launcher makes from your disc

Some settings need files the PC launcher makes from your own disc: later generations (Generation 4 battle rules and Pokémon, and the randomizer's Gen 4) and the language packs. [`sd-extras.js`](sd-extras.js) makes them on a PC with the launcher's own code (needs node), into the SD card folder:

```sh
node switch-port/sd-extras.js --colosseum "Pokemon Colosseum (USA).iso" [--sd <SD card's switch/ folder>] [--languages all|none|fr,de,...]
```

It writes `colosseum/generations/*.bin` (and the same for `pokemon-xd/`, which reads Colosseum's) and downloads the language packs into `colosseum/languages/`. The Switch launcher offers those settings and finds the files at Play. The button prompts' pictures the Switch launcher draws itself (`prompts/`).

## What is where

| Path | What it is |
| --- | --- |
| `pins.env` | The PC port and decomp commits the patches are made against |
| `setup.sh` | Fetches, builds the container and Mesa, builds the games and the Orre Launcher |
| `port/` | Colosseum: becomes the PC port's `switch/` folder (`work/pokemon-colosseum/switch` links to it) |
| `port-xd/` | Pokémon XD: the same for its own checkout (`work/pokemon-colosseum-xd/switch` links to it) |
| `port/port-patches/` | The Switch port's changes to the PC port's files, one patch per purpose, applied in name order |
| `port/src/` | Files only the Switch port has (`host/horizon.c` and others) |
| `port/decomp-patches/`, `port-xd/decomp-patches-xd/` | The Switch port's changes to the game code, applied after the PC port's own series |
| `port/mesa-shader-cache.patch` | Mesa's disk shader cache made to work on Horizon, plus a cache of nouveau's GPU code |
| `port/mesa-shader-stats.patch` | `COLO_SHADER_STATS=1`: the fragment shaders' register counts and size in the log |
| `port/prepare.py` | Builds `port/work/tree`: the PC port with all of the above applied |
| `port/refresh-patches.py` | Carries changes made in `port/work/tree` back into the patches and `port/src` |
| `launcher/` | Makes the Switch launcher's data from the PC launcher's own files (`gen.js`, `switch.json`) |
| `orre/` | The Orre Launcher's build |
| `sd-card/` | Each game's `settings.txt`, all of its options commented out (the defaults apply) |

## Changing the Switch port

Each patch in `port/port-patches` has one purpose, is named for it, and opens with a comment saying why it exists, as the PC port's `docs/DEVELOPMENT.md` asks of its own patches.

To change something, edit it in `port/work/tree`, build with `./setup.sh build`, then run `port/refresh-patches.py`. A change goes into the last patch that touches its file. Changes to Switch-only files go back into `port/src` (build after editing `port/src` and before refreshing, or the tree's older copy is carried back over it). To put a change somewhere else, or to start a new patch for a new purpose, use `port/refresh-patches.py --into NN-name <files>`. A new patch needs a `# why` line at its top. Never edit `work/pokemon-colosseum` directly. The same goes for `port-xd/` with `COLO_GAME=xd`.

For game code, edit the file under `port/work/tree/build/mirror`, then run `tools/decomp_patch.py save NN-name` with `COLO_PORT` set to `port/work/tree` and `DECOMP` set to `work/deps/pkmn-colosseum`. Move the new patch from `port/work/tree/patches/series/` into `port/decomp-patches/`.

## Moving to a newer PC port

1. Set `PORT_COMMIT` and `XD_PORT_COMMIT` (and the decomp commits, if the port's `tools/ci/linux-build.sh` moved them) in `pins.env`.
2. Run `./setup.sh fetch`, then `./setup.sh` and `COLO_GAME=xd ./setup.sh build`.
3. If a patch no longer applies, `prepare.py` names it and builds nothing. Redo that patch against the new port, then build again.
