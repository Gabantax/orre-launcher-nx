# Nintendo Switch port (minimal)

> **Experimental.** Pokémon Colosseum and Pokémon XD as Switch homebrew (Atmosphère), started from the Orre Launcher: game
> picker, the PC launcher's settings, saves and backups, the Pokémon page (edit, import, trade between your own two games),
> Story editor, Customize, Pokédex, jukebox, Manage game, split-screen co-op. Offline only.

**No game files come with this.** You need your own North American discs as unpacked ISOs.

## Build

Linux, `git`, `podman`, `node`.

```sh
cd switch-port
./setup.sh                  # fetch, build container, Mesa, Colosseum
COLO_GAME=xd ./setup.sh     # Pokémon XD
./setup.sh orre             # the Orre Launcher (after both games)
```

The Orre Launcher draws with deko3d, as the games do (lgfx on gldk; its compiled shaders in `switch/orre-launcher/cache/dk-shaders.bin`, the first start compiles them). `LAUNCHER_GL=1 ./setup.sh orre` builds the old OpenGL (Mesa) one instead.

| Program | NRO | Goes to (SD card) |
| --- | --- | --- |
| Orre Launcher | `launcher/orre/work/orre-launcher.nro` | `switch/orre-launcher/orre-launcher.nro` |
| Colosseum | `games/work/colosseum/tree/build/colosseum.nro` | `switch/orre-launcher/colosseum/colosseum.nro` |
| XD | `games/work/xd/tree/build/xd-game/xd.nro` | `switch/orre-launcher/pokemon-xd/xd.nro` |

## Data on the SD card

| Game | Folder | Files |
| --- | --- | --- |
| Colosseum | `switch/orre-launcher/colosseum/` | your `GC6E01` ISO, `bindings.txt`, `shader-keys-seed.bin`, `settings.txt` |
| XD | `switch/orre-launcher/pokemon-xd/` | your `GXXE01` ISO, the same three |

`bindings.txt` and the seeds are in `games/` (XD's `shader-keys-seed-xd.bin` is named `shader-keys-seed.bin` on the card);
`settings.txt` templates are in `sd-card/`. A line in `settings.txt` wins over the launcher.

Settings: the Display and Graphics tabs and the menu language are one set for both games (`orre-launcher/graphics.txt`,
`ui-language.txt`); Frame Tap, output size and the menu language also go into both games' `launcher.env`, so a game NRO
started directly has them too (`ss_console_rows` in `launcher/src/host/ui/sharedsettings.h`). In the dock, and while
Switch Frame Tap has a viewer (the game then outputs 1080p at 2x in the hand too), the game sets the dock's clocks, GPU
768 MHz and memory 1600 MHz (in the dock on a power supply that carries them, as the console itself does; with a viewer
on the battery too, which drains it faster and runs warmer). They go back when the viewer leaves (`dock_wanted` in `games/src/host/horizon.c`). A change on a game's
own Settings screen holds for that game only and is kept (`<game folder>/ingame.txt`), until the same setting is changed
in the launcher. Order, last wins: launcher, in-game, `settings.txt`. Test: `sh launcher/test/sharedsettings-test.sh`. Start the Orre Launcher from the
Homebrew Menu held with R (title mode): Album mode has too little memory. The first start compiles the shaders and takes a few
minutes. A game NRO started directly goes straight into the game with the last Play's settings.

**Dolphin saves:** copy `.gci` files to `switch/orre-launcher/gci/` (one folder for both games), then Saves >
Import / Export in the launcher. The save goes into the save slot in use, which is backed up first. Export .gci file puts
the save in use into the same folder, under Dolphin's name for it, or that with `-2`, `-3`... when it is taken. Same checks
and the same bytes as the PC launcher (`launcher/test/gci-test.sh <test folder>`). North American saves only.

**Pokémon page:** the editor changes a Pokémon's form as the 3DS and DS games' items do (Rotom, Deoxys, Kyurem..., with
Generation 5 and 6 Pokémon on) and its size (0.30x to 2.00x, with Pokémon sizes on). Import > WISHMAKER Jirachi gives a
Colosseum save the Bonus Disc's Jirachi, one for each trainer (`orre-launcher/jirachi-trainers.txt`); no disc is needed.
A save that is changed is backed up first. Tests against the PC launcher, on copies: `launcher/test/pokemon-test.sh
<Colosseum .iso> <save folder> <colosseum|xd>`; the pages used and drawn: `launcher/test/pokepage-test.sh`.

`sd-extras.js` makes on a PC, from your own disc, what the console can't: later generations, the Story editor's and the
Pokémon editor's data, pronoun dialogue, language packs and hero models (see its header).
With `--models` the PC launcher's 3DS models go into the generations file redrawn as longer triangle strips
(`tools/pkxstrip/pkxstrip.py`: the same triangles, about 28 % fewer vertices for the console's GPU; translucent parts as
they are); `--no-strips` takes them as made. `tools/pkxstrip/test.sh [<usum-models/models>]` proves it.

What else it puts on the card, or the launcher makes there, for the games to use when it is there (without it the game does as before):

| File under `orre-launcher/` | What for | Made |
| --- | --- | --- |
| `generations/pokemon-walks.bin` (13 MB, 33 MB with `--models`) | The Pokémon that follows the player walks and runs, both games. The game reads the one walk it needs (port patch 218). | `sd-extras.js`; with `--rom <your 3DS game>` from the 3DS games' motions, else made up |
| `generations/own-3ds.bin`, `own-pbr.bin` (about 360 MB each) | The game's own Pokémon with the 3DS or Battle Revolution models (Settings, Later generations, Pokémon models) | `sd-extras.js --models`, when the PC launcher has made them (its row on 3DS); `sd-extras.js --pbr` |
| `generations/gen4-pbr.bin` (about 100 MB) | Generation 4's Pokémon with the Battle Revolution models | `sd-extras.js --pbr` |
| `generations/*packs*.bin`, `pokemon-packs.json` | Your own Pokémon packs, in the game and the randomizer. Keep `pokemon-packs.json`: your saves have its numbers. | `sd-extras.js`, from the PC launcher's packs or `--packs <folder>` |
| `generations/item-pictures.bin` (260 KB) | Item pictures in the bag and shops, both games (port patch 219) | `sd-extras.js --rom <your 3DS game>` |
| `colosseum/hero-snag/` | Brendan, May, Red and Leaf throw a Snag Ball with Wes's Snag Machine motions | `sd-extras.js` |
| `<game>/cache/miror-icon.rgba` | Miror B.'s face on the Game Corner's slots | the launcher, once, a few seconds after it shows the game (`launcher/src/host/ui/mirorface.h`) |
| `colosseum/cache/xd-shadow-animations.bin` (7 MB) | XD's Shadow moves in Colosseum with their own animations; needs the XD ISO in `pokemon-xd/` | the launcher, once, at Play with both rows on (`launcher/src/host/model/shadowanim.c`), or the SD Maker |
| `<game>/cache/`: `title-models.bin`, `pokedex.bin`, `launcher-art.bin`, `jukebox-lengths.txt`, `packs-index.bin`, `title-music-30.bin` (Colosseum, 14 MB) | The start screen, its music, the logos, the Jukebox's list: kept so only the first start makes them | the launcher, once, or the SD Maker (`orre-bake`: `launcher/export`, the launcher's own code on the PC; `sh launcher/export/orre-export.sh` for developers) |
| `generations/<file>.bin.index` (73 MB for the file with the 3DS models) | What the game reads of a models file at a start (`games/src/host/packsd.c`) | the game, at the first start with that file, or the SD Maker |

Each of those model files is there once, for every choice of battle rules and generations: the game reads the choice's small
file and lays the models' files over it (`COLO_POKEMON_LOOKS`, `games/src/host/packsd.c`). The generations file with the 3DS
models serves the other choices the same way. The models stay on the card; pictures and cries are in memory (73 MB with every
generation). Test: `games/tests/packsd/looks.sh`, against the file the PC launcher makes for the same settings.

Give `--xd` too: XD has 99 models with a skeleton of their own. Tests: `games/tests/followfiles/run.sh <pokemon-walks.bin> <item-pictures.bin>`,
`launcher/test/mirorface-test.sh <Colosseum iso> <XD iso>`, `launcher/test/shadowanim-test.sh`.

Players don't need any of that for the HD textures and the 3DS models: the **Orre SD Maker** ([tools/sdmaker](tools/sdmaker/README.md)), a
program for Windows, Linux and the Mac with a window, downloads the texture packs and makes `textures.pak`, makes the generations files
with the models, the followers' walks, the item pictures and the names in the other languages from the player's own ISO and 3DS game
(XD's 99 own skeletons only when the player gives the XD ISO too), and makes the discs' extras (story, battle, heroes, `walks.bin`,
pronouns; `sd-extras.js --discs-only`) and the models to choose (`own-3ds.bin`, `own-pbr.bin`, `gen4-pbr.bin`; `--looks-only`).

**Story editor files:** Export writes the shown version to `switch/orre-launcher/story/` in the PC launcher's own file format
(both games in one folder, never over a file that is there); Import lists that folder's `.json` files, so versions go both
ways between PC and console. Your run shows the trainers' teams of a randomized save or of Difficulty as the game last wrote
them (`<game>/cache/story-teams.txt`, made when the game loads the save). Use competitive moves needs a `story/data.txt` made
by this version's `sd-extras.js`; with an older one the button isn't there. Test: `launcher/test/storyshare-test.sh <Colosseum iso> <XD iso>`.

**Randomizer, Your save:** at the end of the Randomizer tab the settings are applied to the save in use, or taken out of it
(backed up first, same rules as on the PC), and Show spoilers lists its starters, gifts and Shadow Pokémon once the game has
loaded that save (`<game>/randomizer-spoiler.txt`). Test: `launcher/test/saverun-test.sh <Colosseum iso> <XD iso> <save folder>`.

Customize recolours the heroes and, in Colosseum, Rui and the motorcycle. At Play the launcher repaints the story's textures
from your disc (`cache/hero-paint.bin`) and the game shows them in the disc's place (port patch 83); a repainted texture is
not replaced by an HD pack. Rui and the motorcycle are coloured byte for byte as the PC launcher does it:
`launcher/test/herocolor-test.sh <Colosseum iso>`.

**Your own character (both games):** copy a rigged `.glb` to `switch/orre-launcher/imported-models/` on the SD card
(made if you open the dialog once), then Customize > Your own characters > Import. The story is played as it, in Wes's or
Michael's place: in the field, in battles (XD: with the Snag Ball throw) and on the world map's motorcycle or scooter; not
online. The same dialog picks which of the model's animations it stands, walks and runs with (the ones named for that by
default, else the game's hero's moves) and removes it. A game's files are made the first time the character is picked or
played there. Converter and game files are the PC launcher's (`launcher/test/glbimport-test.sh <Colosseum iso> <XD iso>`):
in a PC build of the C they are byte for byte in Colosseum, and in XD a few animation key bytes differ by 1e-14 or less (the
two maths libraries differ in the last bit). The console's build rounds differently again, in both games.
Limits (PC: none but the triangles): `.glb` up to 48 MB, textures read up to 4096 px, 512 joints, 150 000 triangles, 256
animations and materials, all animations together about 13 minutes at 65 joints, converted model up to 24 MB. A JPEG
texture is decoded by another library than on the PC and can differ by a few levels.

## Game language packs

With Settings, Language set to anything but English, Play downloads the pack if it isn't on the SD card (or is an older
download) and then starts the game: the PC launcher's packs for both games (`src/language-packs.json`,
`src/xd-language-packs.json`; 1 to 4 MB each), into `orre-launcher/<game>/languages/<code>/`. HTTPS only with certificate
and host name checked, size and SHA-256 as the catalog says, installed only when complete; B cancels. A pack put there
by hand (no `.release` file) is used as it is. The packs hold the disc's own texts; the later
generations' Pokémon and move names come from `generations/names/<code>.txt` (`sd-extras.js --rom`), a move's cut to the
game's 12 letters. The added abilities' and items' names come from the same file. Their
descriptions, the moves' descriptions and what the port adds to the battle messages stay in English. Test on a PC:
`launcher/test/langpack-test.sh`.

## Menu language

The Orre Launcher and the texts the port adds inside the games (Settings, Quit, Saves, Custom Start, Game Corner, Exp-All,
banners, loading screens, the cheat and warp menus) read their texts from a file (not the game's own dialogue and names:
those are a language pack). To add a language:

1. Copy `sd-card/switch/orre-launcher/lang/` to the SD card's `switch/orre-launcher/lang/` (`de.txt` is German).
2. For another language, copy `template.txt` to a new name there (`fr.txt`) and write each translation after `=>`. Empty
   lines stay English. UTF-8. Fill in its line `# name: ` with your language's own name (`# name: Français`): that is
   what the Menu language list shows; without it the list shows the file name. The file name stays the language's code
   (`fr.txt`): the Pokédex takes the Pokémon names of the language pack and the ROM names file of that code.
3. In the launcher: Settings, Launcher, Menu language. One choice for both games; the games get it at the next Play.

The English text is the key, so a text an update changes shows in English until its line is redone. Keep every `%s`, `%d` in
the English order (`%.0s` in place of a `%s` drops that word, e.g. a plural `s`): a line whose conversions differ is not
used. Limits: 256 KiB a file, 8 KiB a line, 4000 lines. A long translation can be cut off (two lines of hint in the in-game
screens; fixed-width buttons in the launcher).

The font is Inter: Latin (also Vietnamese), Greek and Cyrillic draw; Japanese, Chinese, Korean, Arabic, Hebrew, Thai and
Indic scripts do not.

For maintainers: `node launcher/i18n-template.js` (after a build) writes `template.txt` anew; `--check <file>` lists what a
translation lacks. Tests: `launcher/test/i18n-test.sh` (the reader and the shipped files), `python3 launcher/test/i18n-keys-test.py`
(every template text has a line in every language file, same `%`/`{..}` conversions, no stale lines, no English text left
in the launcher's code; `launcher/test/i18n-find.py`), `launcher/test/i18n-ingame-test.sh` (the in-game texts fit the game's
message windows). A text that means two things in English needs its own key: end one with `\s` in the language file and a
space in the code (`"Speed "` is the stat, Initiative; `Speed` the setting, Tempo). In the games new visible text goes
through `TR()`/`TRF()` (`games/src/host/trtext.h`); the launcher's through `text()`, `say()` and `TRF()`.

## Pokédex and Jukebox

- Pokédex: **Shiny** shows the model and the picture in the shiny colours; **Save model** writes the shown model's file, as
  the PC launcher does (`pkx_….fsys` for the disc's own, the name of the later generations' ones), to
  `switch/orre-launcher/saved-models/`. A name that is taken gets a number.
- Jukebox: search and order right of the tabs, the progress line (left / right 5 seconds, or a finger), the Jukebox's own
  volume under it. Volume and order are kept in `orre-launcher/jukebox.txt`, one for both games.
- **Your own music in the game:** copy `.ogg`, `.mp3`, `.flac` or `.wav` files to `switch/orre-launcher/music/`, choose a song
  in the Jukebox and press the note beside its name. The game plays the file from its next start; the Jukebox itself keeps
  playing the disc's song and marks it "Yours", as on a PC. The file is moved to `<game>/music/<song>.<ext>`, not copied, and
  goes back under its own name when the song gets another one or the game's own again. So one file plays for one song: for a
  second song put a second copy there.

Tests (PC): `launcher/test/dexshiny-test.sh`, `dexpage-test.sh`, `jukeboxlist-test.sh` (list, order, search and the files'
moves against the PC launcher's code), `jukeboxpage-test.sh`.

## Starter picker

Custom Start's starter picker shows each Pokémon's own face (a "?" where the files have none) and their names in the game's
language (`generations/names/<code>.txt`, made by `sd-extras.js --rom`). Search: + (or X, Y) opens a row of letters above
the grid, left/right picks a letter, A adds it, B takes one back, + or down goes back to the grid. The in-game screens the
port adds follow the game's language, not the launcher's.

## Settings from the PC game

Settings has the PC launcher's No-trade evolutions, Nature mints, Ability-free mode, Santa hats (24 and 25 December by the
console's clock) and, in Colosseum, XD Shadow moves, animations and damage. Left out: mute when unfocused and the UI size
(both are about a PC's windows). The Pokémon editor, trades and imports keep a mint's nature
(`launcher/test/mint-test.sh <Colosseum iso> <save folder> <colosseum|xd>` compares them with the PC launcher). The mints in the Story editor and
the held items a save may have come from the data files `sd-extras.js` makes: make those again after this update; with old
ones both lists stay as they were.

## Split-screen co-op

Both players get shadows, models and their own camera wherever they stand: shadows measure the distance to the nearer
camera, models are drawn when either view sees them, and player 2's view is made with the frame it belongs to. To compare
with the old behaviour (`settings.txt`): `COLO_COOP_BOUND_VIEWS=0`, `COLO_COOP_P2_CAMERA=0` (XD), `SMS_GX_REPLAY_DL_SCAN=1`.
`COLO_COOP_DEBUG=1` logs player 2's camera once a second.

## Renderer and effect switches

The games and the launcher draw with deko3d (`games/src/ext/sms_gx/src/gldk/`, port patch 100). Switches for move effects,
all off by default and meant to keep the look: `SMS_GX_FX_FAST=1`, `SMS_GX_FX_NATIVE=3`, `SMS_GX_FX_LOWRES=1`,
`SMS_GX_FX_OPAQUE=1`.

## Loading and saving

Entering a place without long frames (`settings.txt` switches give the old behaviour back, for comparing):

- A file is decompressed in slices of `COLO_FSYS_SLICE_MS` (3 ms a frame; `0`: a whole file at once, as the games do).
  XD: its decomp patch 95. Colosseum: decomp patch 45, where the decode job keeps its place and goes on at its next
  turn; the output is the same byte for byte (`games/tests/lzssslice/run.sh`).
- The shader order file (`cache/shader-keys.bin.order`) is written by a thread of its own, not inside the frame
  (port patch 207; `SMS_GX_DK_ORDER_INLINE=1`).
- On deko3d a material this console has never made is compiled on the spot, about 0.1 s once, instead of in the
  background with its draws left out until it is done (port patch 208; `SMS_GX_DK_NEW_SYNC=0`).
- The game's save is written by a thread of its own; the game polls it as on the console (port patch 200;
  `COLO_CARD_ASYNC=0`; `games/tests/cardasync/run.sh`).
- XD's opponent in a double battle: choosing its moves holds the game up once a turn. The lookups it repeats most (the
  battle's type, whose side a Pokémon is on, whether a trainer or a Pokémon is valid) read their tables directly, with the same
  results, so it chooses the same moves (XD's decomp patch 9996; `games/tests/ailookups/run.sh`, after a build).

## Widescreen menus (Colosseum)

At 16:9 Colosseum's summary pages, PC, PC box, P*DA and world map are laid out on 848 columns instead of standing in
the 4:3 middle (port patches 201 to 205, `games/src/host/ws848.c`; `COLO_WIDESCREEN_848=0` off). The bag and the shop
sit at the right edge as a block and show 10 and 12 rows instead of 8 and 10 (port patch 206, decomp patches 9982 and
9983). Title, party menu, field menu and battle are unchanged. The layout numbers in `games/src/host/ws848.h` are made
by `games/ws848_table.py` from a community widescreen patch applied to your own disc: numbers only, none of its code
or pictures. Test: `games/tests/ws848/run.sh`. `COLO_WIDESCREEN_HUD=center` puts the edge placement back to the middle.

## Switch buttons in the games' menus

Colosseum and XD paint a GameCube controller's buttons into their menu pictures. On the Switch they show a Switch
controller's instead, as `bindings.txt` has them by default: A B X Y as named, L is ZL, R is ZR, Z is R, START is +, the
C-stick is the right stick (port patch 210, `games/src/ext/sms_gx/src/gx_switchbuttons.cpp`; 19 menu pictures, 57
buttons, and the same pictures as Colosseum's German, French, Spanish and Italian language packs bring them). The drawings are the port's own, in the two looks the games use, made by `tools/switchbuttons/make.py`
(needs Pillow) into `gx_switchbuttons_data.inc`. **GameCube buttons** (launcher: Settings, Controls; in the game: Settings, Display, at once) shows the games' own again, also in the button prompts and in the port's own screens (`SMS_GX_SWITCH_BUTTONS=0`; port patch 230). The pictures of a
GameCube controller and console (options, Game Boy Advance connection) are unchanged, and a rebound button still shows
the default. Test: `games/tests/switchbuttons/run.sh`.

## Menu speed and the PC box

- **Menu animations** run 2.5 times as fast as in the games (`COLO_MENU_ANIM`, `1`: the games' speed, at most `8`): a
  window sliding in or out, the fades between two menus and the darkening behind them. The games wait for each to end
  before the next menu opens, so this, not loading, was the wait. Only while a menu is on the screen, never in a battle;
  the field, place changes and an open window's own animations keep their speed (`host/menuanim.c`, decomp patches 9984
  and XD's 9991; test `games/tests/menuanim/run.sh`).
- **Original menu speed** (launcher: Settings, Gameplay; in the game: Settings, Display, at once) gives the games' own
  speed back (`COLO_MENU_ANIM=1`; port patch 231). The files below still load fast.
- **To a PC and back**: the room's fade out, its loading and its fade in run at the menu's speed too (decomp patches 9987
  and XD's 9994). Fades between two places do not.
- **START closes the field menu**, as B does (decomp patches 9988 and XD's 9995).
- **A menu's files** load in a few frames. The games move a file on one step a frame, two frames a file however small
  it is (Colosseum's party menu: 28 of the 33 frames until it came in). Now the file task goes on within a frame until
  its time is spent: `COLO_FSYS_SLICE_MS` (3 ms), in a menu `COLO_FSYS_MENU_MS` (8 ms). `COLO_FSYS_TURNS=1`: one step a
  frame; Colosseum also `COLO_FSYS_JOB_INLINE=0`: files decoded by the game's idle thread, as before (port patch 211,
  decomp patches 9986 and XD's 9993; `turns=` in the log's `bn: load` lines).
- **PC box pictures** are there when the box opens. The games read them one at a time, 3-4 frames each, and XD drew a "?"
  until each came. The archive is read into memory on a thread as the box opens (Colosseum 2.5 MB, XD 5 MB, more with
  later generations; let go when it closes) and the pictures are unpacked from there. `COLO_BOX_PICTURES=0`: the games'
  way (`host/boxpics.c`, decomp patches 9985 and XD's 9992; test `games/tests/boxpics/run.sh [poke_body.fsys ...]`).

## Shader packs

A shader pack changes how the game's picture looks. Both games read them from `sdmc:/switch/orre-launcher/shaderpacks/`,
one folder each. Off by default.

**Use one**

1. Copy the pack's folder into `switch/orre-launcher/shaderpacks/` on the SD card. The seven that come with the port are in
   `sd-card/switch/orre-launcher/shaderpacks/`.
2. In the game: Settings, page **Shaders**, row **Shader pack**. Each game keeps its own choice.
3. Set the pack's own rows below it, such as `Reflections`. Hold **Y** to see the game without the menu.

| Row | What it does |
| --- | --- |
| Strength | How much of the pack is mixed into the picture. |
| 3D effects | Reflections and shadows in the 3D scene, only for packs that have them (`natural`). They cost the most. |
| Frame rate first | Fades the pack out where it slows the game down for 10 seconds on end, and back in afterwards. |
| Read the packs again | Loads changed files without leaving the game. |

| Folder | Look |
| --- | --- |
| `vivid` | Stronger colours |
| `crt-light` | A tube's soft light, without its lines and curve |
| `old-tv` | An old TV |
| `cartoon` | Ink outlines |
| `raylight` | Ray tracing look |
| `oldfilm` | Old black and white cartoon |
| `natural` | The game's own colours with floors that mirror, soft shadows and light |

**Build one**

A text editor is enough; the port need not be built. Copy the folder `_template`, name the copy without a `_` in front, and
change its two files. `pack.txt` has the name and the menu rows:

```
format = 1
name = My first pack
option = WARMTH | Warmth | 30 | 0 | 100 | 5
```

`final.glsl` has the shader. `color` is the game's picture at the place `uv`, and what it returns is shown:

```glsl
vec3 shade(vec2 uv, vec3 color) {
  vec3 warm = color * vec3(1.10, 1.00, 0.85);
  return mix(color, warm, WARMTH * 0.01);
}
```

Copy the folder to the SD card, choose **Read the packs again**, then your pack. A mistake shows its file and line in the
menu, and the normal picture goes on.

- Everything a pack can do (blur and glow, reflections, limits, what it costs): [docs/shader-packs.md](docs/shader-packs.md)
- To learn the shader language, GLSL: [The Book of Shaders](https://thebookofshaders.com/). More links are at the
  [end of the guide](docs/shader-packs.md#learn-more).

Shaders from Minecraft, RetroArch or ReShade do not run as they are: each has a format of its own.

For maintainers: port patches 212, 213 and 216, `gx_shaderpack.cpp`, `host/shaderpage.c`. In `settings.txt`
`SMS_SHADER_PACK=0` turns packs off, `=folder` sets one. Test: `games/tests/shaderpacks/run.sh`.

## In-game menus

Settings, Quit, the save picker, Exp-All, notices, the loading screens, the performance overlay and the warp and cheat menus
are drawn in the Orre Launcher's look (colours and sizes in `games/src/host/orrelook.h`, checked against the launcher's by
`games/tests/panels/run.sh`, which also checks that the PC build is unchanged), with the menu sounds and a short fade. No
touch in the games. Footers show the Switch buttons the game's buttons sit on in `bindings.txt`. Cheat menu: both sticks
pressed; warp menu: ZL and both sticks, or `-` while the performance overlay is open. The cheats left on are kept
in `<game>/cheats.txt` and set again at the next start (`COLO_CHEATS_SAVE`; delete the file to start without). Y in the launcher switches game: the
other game's title scene is made behind the black of the start, so the first switch is at once.

## Layout

`launcher/` the Orre Launcher (`src/host` in C, `gen.js` makes its data from the PC launcher's `../src`). `games/` patches and
Switch-only files for both games (the PC port is never changed): one purpose per patch with a `# why:` line; after editing
`games/work/<game>/tree`, `games/refresh-patches.py`. `pins.env` the PC port and decomp commits (`pins.js`).
