# Nintendo Switch port

> **Experimental.** Pokémon Colosseum and Pokémon XD play through on the Switch, and most of the PC launcher's extras are there. Some are new and less tested than the base games (see below).

## What works

Tested on a real Switch (Atmosphère, handheld):

- **Both games** from start to end, at 60 frames a second in most places (see the performance notes below), with saves, sound and the GameCube controls mapped to the Switch.
- **The Orre Launcher**: one Homebrew entry for both games, the PC launcher's settings, Play page, Pokédex (sprites and 3D models read from your disc), jukebox and memory card backups.
- **Online battles**: the Battles tab with your Story party (the team in your save, as on a PC), parties, a team builder, Showdown import and export, and rooms to create, join or watch by code. Switch and PC players can meet in the same room.
- **Story editor**: the PC launcher's editor for trainers, Shadow Pokémon and shops, with versions you can switch between.
- **Language packs** and **later generations** (Generation 4, 6 and 7 battle rules and Pokémon), made on a PC from your own disc (see below).
- **Split-screen co-op**: a second player on the same console (see "How the Switch version differs").
- **Generation 7 with the 3DS models and Mega Evolution**: new, made on a PC from your own 3DS ROM (see below). Works on the console; not yet tested as long as the rest.

Not there on the Switch: windowed and fullscreen modes, 120 fps, Discord presence and automatic updates. HD textures work in principle but are hard to get onto the console (see below).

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

The Orre Launcher holds both games: pick one with its tabs (or Y), set it up, press Play. The first start of each game compiles the known shaders behind a loading screen (a few minutes); later starts load from the cache in seconds.

## What this folder is

Everything needed to build the Pokémon Colosseum and Pokémon XD PC port as Switch homebrew apps (`colosseum.nro`, `xd.nro`, and the Orre Launcher that starts both), for consoles running Atmosphère. The build needs no game files. You need your own disc images only on the Switch, to play.

The PC port is never changed. This folder holds only the Switch port's own changes. Building fetches the PC port and the decomps at the commits in [`pins.env`](pins.env), then puts them together.

## Playing: performance and a small overclock

Both games draw at 1.5x, handheld and docked: the GameCube's 480 lines become the Switch screen's 720 (docked, that picture is scaled up to 1080).

While a game runs, the port raises the GPU clock to the highest stock clock of the mode it is in (460.8 MHz handheld, 768 MHz docked). It never lowers a clock another program has set higher.

At stock clocks most of both games holds 60 frames a second. A few busy places at the higher resolution do not: Pokémon XD's Gateon Port and Cipher's lab run at about 50 handheld, because the GPU cannot shade that many pixels in time. **For a steadier 60, play with a small GPU overclock**: at 614.4 MHz handheld, with the CPU at its stock 1020 MHz, the lab held 59 to 60 in our tests and Gateon Port 52 to 60 (its busiest views also wait on the CPU). You need an overclocking sysmodule for Atmosphère for that (sys-clk, for example). Overclocking makes the console warmer and drains the battery faster; keep to modest values.

Lowering the resolution in the launcher (Settings → Graphics) brings back 60 at stock clocks instead, at a softer picture.

## How the Switch version differs from the PC version

The Switch launcher is made from the PC launcher's own settings (`launcher/gen.js` reads them), so the options and their meaning are the same. These are different or missing on the Switch:

- **Frame rate:** the Switch shows 60 frames a second at most (no 120 fps); vsync is always on. Fast-forward (hold L+R) and the faster battle speed run the game's clock faster, in longer steps per frame.
- **Resolution and graphics:** each mode has its own defaults (above) instead of the PC's graphics presets. The renderer is OpenGL (Mesa) only. Anisotropic filtering is 4x, MSAA off.
- **Shaders:** the first start compiles the known shaders behind a loading screen (a few minutes); later starts load from the cache in seconds. Most shaders are known in advance, but not all: the first time you enter a new area or see a new effect, the picture can glitch or stutter briefly while a missing shader compiles. It is kept in the cache, so it does not happen there again.
- **HD models in Pokémon XD** (detailed people in the field) cost frames on the console and are off until you turn them on (Settings → Graphics → HD models).
- **Files the PC launcher makes from your disc** (later generations, language packs, randomizer Pokémon packs) are made on a PC and copied over (see below).
- **Jukebox:** the Switch has the PC-style animated, song-coloured disc, tabs, track list and bottom player, with previous/next, favorites and looping. Its visualizer uses lightweight native audio-reactive bars; the PC's full real-time Three.js Purification Chamber is not ported. Search, sorting and alternate list views are not available here.
- **Split-screen co-op:** player 2 presses START (+) on a second controller in the field (hold START to leave). Playing handheld with one controller beside the console, set Settings → Split-screen co-op → "Player 2 plays on" to "The controller (the console is player 1)": the console is then player 1 and the controller player 2. While player 2 plays, the field runs at 30 frames a second, because each frame is drawn twice, once per view. Battles are not split and stay at 60. Menus show player 1's picture whole.
- **Controls:** ZL and ZR are buttons, not analog triggers. The button layout is in `bindings.txt`.
- **Left out:** windowed and fullscreen modes, displays, background input, Discord presence, automatic updates (updates come as new NROs) and usage reports.

## Build

You need Linux, `git` and `podman`.

```sh
cd switch-port
./setup.sh
```

The first run takes a while. It fetches the PC port and the decomps into `work/`, builds the build container from [`games/Containerfile`](games/Containerfile) (devkitPro's devkitA64 image plus zig, LLVM and Mesa's build tools), builds Mesa 20.1 with the port's patches, and then builds Colosseum. `COLO_GAME=xd ./setup.sh` does the same for Pokémon XD, and once both are built, `./setup.sh` also builds the Orre Launcher. Later runs only rebuild what changed.

| Result | Path |
| --- | --- |
| Colosseum | `games/work/colosseum/tree/build/colosseum.nro` |
| Pokémon XD | `games/work/xd/tree/build/xd-game/xd.nro` |
| Orre Launcher | `launcher/orre/work/orre-launcher.nro` |

You can also run each step on its own: `./setup.sh fetch`, `image`, `mesa`, `build`, `orre`. Pokémon XD is built with `COLO_GAME=xd` in front: `COLO_GAME=xd ./setup.sh build`.

### Pokémon XD

Both games build from the same files, `games/` (patches, Switch-only files and scripts), each on its own checkout of the PC port: Colosseum on `work/pokemon-colosseum` at `PORT_COMMIT`, XD on `work/pokemon-colosseum-xd` at `XD_PORT_COMMIT` ([`pins.env`](pins.env)). Each game builds in its own `games/work/<colosseum|xd>/`. Only XD's game-code patches (`games/decomp-patches-xd/`) and its shader seed (`games/shader-keys-seed-xd.bin`) are its own.

## The Orre Launcher: one entry for both games

`./setup.sh orre` (after both games are built; plain `./setup.sh` does it too) builds `launcher/orre/work/orre-launcher.nro`: the launcher both NROs have built in (`launcher/src/host/launcher.c` with `ORRE_LAUNCHER`), with both games' settings, saves and discs. Its game picker (the tabs, or Y) switches between them in place; Play writes that game's `launcher.env`, leaves `launcher.go` beside it and has the Homebrew loader start the game's NRO, which then opens without a launcher of its own. An emulator that opens an NRO itself has no Homebrew loader, so it cannot start a game from there.

## Install on the Switch

Everything goes in one folder, `sdmc:/switch/orre-launcher/`, so the Homebrew Menu shows one entry (it lists a folder's own NRO and nothing deeper):

```
sdmc:/switch/orre-launcher/orre-launcher.nro
sdmc:/switch/orre-launcher/colosseum/    colosseum.nro, bindings.txt, settings.txt, shader-keys-seed.bin, your GC6E01 .iso
sdmc:/switch/orre-launcher/pokemon-xd/   xd.nro, bindings.txt, settings.txt, shader-keys-seed.bin, your GXXE01 .iso
```

1. Copy the NROs, [`games/bindings.txt`](games/bindings.txt), each game's shader seed (`games/shader-keys-seed.bin`, XD's `games/shader-keys-seed-xd.bin`, named `shader-keys-seed.bin` on the SD card) and each game's `settings.txt` ([`sd-card/switch/orre-launcher/`](sd-card/switch/orre-launcher/)) there. Or take the release ZIP, which holds all of it in place.
2. Put an unpacked ISO of your own North American disc in each game's folder (Colosseum GC6E01, XD GXXE01, revision 0).
3. Start the Orre Launcher from the Homebrew Menu in title mode: hold R while starting a game. Album (applet) mode does not have enough memory.

Settings are in the Orre Launcher, and a few more in each game's `settings.txt`. Each start writes its own log, `logs/<game>-YYYYMMDD-HHMMSS.log` in the game's folder (the last ten kept), and the launcher's is `logs/orre-launcher.log` in the Orre Launcher's.

## What the PC launcher makes from your disc

Some settings need files made from your own disc: later generations (battle rules and Pokémon of Generations 4, 6 and 7, and the randomizer's Gen 4), the Story editor's and team builder's data, the She/They dialogue (Pronouns), and the language packs. [`sd-extras.js`](sd-extras.js) makes them on a PC with the PC launcher's own code. It needs [Node.js](https://nodejs.org) and runs the same on Linux, macOS and Windows. In the folder holding `switch-port/` (this repository), run:

```sh
node switch-port/sd-extras.js --colosseum "Pokemon Colosseum (USA).iso"
```

Give your own disc's path after `--colosseum`. Add `--xd "Pokemon XD (USA).iso"` for XD's extra heroes, and `--languages none` to skip the language packs (~77 MB download).

Everything goes into a new folder `switch-sd/switch/` beside where you ran it, never straight onto the SD card. Copy that `switch` folder onto the SD card's root yourself (it merges with the `switch` folder there), with a card reader or FTP:

```
switch/orre-launcher/generations/   the later generations, one set for both games
switch/orre-launcher/battle/        the team builder's data
switch/orre-launcher/colosseum/     story/ (the Story editor's data), languages/, hero-vehicles/
switch/orre-launcher/pokemon-xd/    story/, hero-field/, hero-vehicles/ (with --xd)
```

### Using the extras pack

After you copy the `switch` folder made above onto the SD card, the Orre Launcher finds everything by itself. What to do on the console:

| You made | Where to use it |
| --- | --- |
| `generations/` | Settings → Later generations: Battle rules 4, 6 or 7 and the Pokémon rows (Generation 4, 6, 7). The launcher picks the file that fits the combination. If the file is missing, Play says so. |
| `generations/` with `--models` | Same rows, Generation 7 with the 3DS models and Mega Evolution (above). |
| `battle/` | Battles tab: the team builder's Pokémon, moves and items, Showdown import, and the online rooms. |
| `colosseum/story/`, `pokemon-xd/story/` | Story editor tab. |
| `colosseum/languages/` | Settings, the Language row (Colosseum only). |
| `walks.bin` | Pokédex Motion row (Walking, Running). |

Settings → Manage game (last category) shows the disc file, the SD space the game uses, and deletes logs, crash reports, the shader cache and launcher pictures.

### Game Boy Advance link

The game can link to a Game Boy Advance for trades, prizes and Colosseum Battle. The Switch has no link cable, so the launcher takes the files from the SD card instead. Copy your own files there (the launcher makes the folders at its first start and lists them again whenever Settings opens):

| What | Folder on the SD card (`switch/orre-launcher/`) | Needed |
| --- | --- | --- |
| Your Ruby, Sapphire, Emerald, FireRed or LeafGreen save (`.sav`, `.srm`) | `gba/saves/` | Yes |
| A dump of that game (`.gba`) | `gba/games/` | Only if linking from the save alone does not work |
| A GBA BIOS (16 KB) | `gba/bios/` | No (mGBA has its own) |

Then in the launcher: Settings → Game Boy Advance.

1. **Your save**: choose the save. Until you do, the game sees no GBA, as with no cable. Linking from the save alone has been checked with Emerald.
2. **If linking does not work with your game**: under "If linking doesn't work: run the GBA itself", choose the Game Pak dump (and the BIOS if you like). The GBA then runs inside the game (mGBA) and does the linking itself. This is also how to choose moves on a GBA's screen in Colosseum Battle and how to scan e-Reader cards.
3. Sockets 3 and 4 take more saves for linking three GBAs at once.
4. Press Play. Trades and prizes are written back into the save, with a backup first in `gba/backups/`.

The Switch launcher offers those settings and finds the files at Play. The button prompts' pictures the Switch launcher draws itself (`prompts/`). None of these files may be shared: they are made from your disc.

### Generation 7 with the 3DS models and Mega Evolution

Without the 3DS models the later generations' Pokémon are Substitute dolls, and nothing Mega Evolves. The models come from your own decrypted 3DS ROM:

1. **Make the models in the PC launcher.** Settings → Later generations → Pokémon models → 3DS Pokémon ROM → Choose ROM, pick your decrypted Pokémon Ultra Sun or Ultra Moon `.3ds`, then Make now. This takes a while and needs about 800 MB. The launcher keeps them in its data folder:

   | System | Models folder |
   | --- | --- |
   | Windows | `%APPDATA%\colosseum-launcher\usum-models\models` (portable build: `Colosseum-Launcher-Portable\usum-models\models` beside its `.exe`) |
   | macOS | `~/Library/Application Support/colosseum-launcher/usum-models/models` |
   | Linux | `~/.config/colosseum-launcher/usum-models/models` |

2. **Run the same command with `--models`:**
   ```sh
   node switch-port/sd-extras.js --colosseum "Pokemon Colosseum (USA).iso" --models
   ```
   It finds the models in the launcher's data folder by itself. With the portable build, or if they are somewhere else, give their folder after `--models`. It makes every generations file as above, and one of them, Generation 7 rules with the Generation 4, 6 and 7 Pokémon (`rules7-pokemon4-pokemon6-pokemon7.bin`), with the models in it, plus `mega-evolution.bin` beside it. Only one file gets the models because each is about 800 MB (all combinations would be some 40 GB). For another combination add `--only <name>`: `rules<4|6|7>` followed by the Pokémon generations you turn on (`-pokemon4`, `-pokemon6`, `-pokemon7`), as the launcher's rows choose it.
3. **Copy** the `switch` folder onto the SD card's root as above. The big file takes a while: use a card reader or a fast FTP client.
4. **On the Switch**: Settings → Later generations, choose exactly that combination (Battle rules Generation 7, and the Generation 4, 6 and 7 Pokémon rows on). The launcher finds `mega-evolution.bin` by itself, nothing has to be rebuilt.

The whole file is read into memory at each start, so the game must start in title mode (hold R), and the start takes about a minute longer: a loading screen shows what it does. Mega Stones are held items: give one to a Pokémon with the PC launcher's Edit Pokémon (on a copy of the Switch's save from `colosseum/data/colo-port/card-a/`), the team builder for online battles, or the Story editor for a trainer's Pokémon.

### HD textures

The game's HD texture pack works on the Switch in principle: the PC launcher's unpacked pack (`mods/textures/colo-upscale-4x/` in its game folder) goes into `sdmc:/switch/orre-launcher/colosseum/mods/textures/colo-upscale-4x/`, and Settings → Graphics → Override Switch graphics settings → HD textures turns it on. In practice it is hard to get there: the pack is about 7,500 small files (1.9 GB), and copying that many files onto the SD card takes very long over FTP and often fails part way. They also cost frames on the console (Phenac, handheld: 34.6 ms a frame without, 38.2 with). So they are off by default and not part of the release.

The Pokédex needs nothing from a PC: the Switch launcher reads every Pokémon, its sprite and its 3D model from the disc image in the game's folder when the page opens (`dexdisc.c`, `dexhsd.c`; `dexmodel.c` draws the model). It is the PC launcher's own reading of the disc in C, and gives the same text, sprites and models as the PC's for both games. Its Walking and Running motions are the one thing made on a PC: `sd-extras.js` writes `<game folder>/walks.bin` (`walks-data.js`, the PC launcher's own `src/walks.js`, with the 3DS games' motions when the PC launcher has read them from your 3DS ROM), `dexwalk.c` reads it and a Motion row (< Idle / Walking / Running >) on the Pokédex's stage plays them. Without the file the row says so and the model idles.

## What is where

| Path | What it is |
| --- | --- |
| `pins.env` | The PC port and decomp commits the patches are made against |
| `setup.sh` | Fetches, builds the container and Mesa, builds the games and the Orre Launcher |
| `games/` | Both games: becomes each PC port checkout's `switch/` folder (`work/pokemon-colosseum/switch` and `work/pokemon-colosseum-xd/switch` link to it); each builds in `games/work/<game>/` |
| `games/port-patches/` | The Switch port's changes to the PC port's files, one patch per purpose, applied in name order |
| `games/src/` | Files only the Switch port has (`host/horizon.c` and others) |
| `games/decomp-patches/`, `games/decomp-patches-xd/` | The Switch port's changes to the game code, applied after the PC port's own series |
| `games/mesa-shader-cache.patch` | Mesa's disk shader cache made to work on Horizon, plus a cache of nouveau's GPU code |
| `games/mesa-shader-stats.patch` | `COLO_SHADER_STATS=1`: the fragment shaders' register counts and size in the log |
| `games/prepare.py` | Builds `games/work/<game>/tree`: the PC port with all of the above applied |
| `games/refresh-patches.py` | Carries changes made in `games/work/<game>/tree` back into the patches and `games/src` |
| `launcher/` | The launcher: `gen.js` + `switch.json` make its data from the PC launcher, `src/host/` its C files (both games and the Orre Launcher build them), `orre/` the Orre Launcher's own build |
| `sd-card/` | Each game's `settings.txt`, all of its options commented out (the defaults apply) |

## Changing the Switch port

Each patch in `games/port-patches` has one purpose, is named for it, and opens with a comment saying why it exists, as the PC port's `docs/DEVELOPMENT.md` asks of its own patches.

To change something, edit it in `games/work/colosseum/tree`, build with `./setup.sh build`, then run `games/refresh-patches.py`. A change goes into the last patch that touches its file. Changes to Switch-only files go back into `games/src` (build after editing `games/src` and before refreshing, or the tree's older copy is carried back over it). To put a change somewhere else, or to start a new patch for a new purpose, use `games/refresh-patches.py --into NN-name <files>`. A new patch needs a `# why` line at its top. Never edit `work/pokemon-colosseum` directly. For XD the same, with `COLO_GAME=xd` and `games/work/xd/tree`.

For game code, edit the file under `games/work/colosseum/tree/build/mirror`, then run `tools/decomp_patch.py save NN-name` with `COLO_PORT` set to `games/work/colosseum/tree` and `DECOMP` set to `work/deps/pkmn-colosseum`. Move the new patch from `games/work/colosseum/tree/patches/series/` into `games/decomp-patches/`.

## Moving to a newer PC port

1. The pins follow the newest stable PC release by themselves: `./setup.sh fetch` writes `PORT_COMMIT`, `XD_PORT_COMMIT` and the decomp commits into `pins.env` (`pins.js`); `./setup.sh build` warns when they are behind.
2. Run `./setup.sh fetch`, then `./setup.sh` and `COLO_GAME=xd ./setup.sh build`.
3. If a patch no longer applies, `prepare.py` names it and builds nothing. Redo that patch against the new port, then build again.
