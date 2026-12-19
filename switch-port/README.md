# Nintendo Switch port (minimal)

> **Experimental.** Pokémon Colosseum and Pokémon XD as Switch homebrew (Atmosphère), with a short text menu in front:
> resolution, widescreen, frame rate, anti-aliasing, anisotropic filter, volumes, intro movies, renderer, Start.
> No online, no launcher pages, no PC launcher code.

**No game files come with this.** You need your own North American discs as unpacked ISOs.

## Build

Linux, `git`, `podman`, `node`.

```sh
cd switch-port
./setup.sh                  # fetch, build container, Mesa, Colosseum
COLO_GAME=xd ./setup.sh     # Pokémon XD
```

| Game | NRO | Goes to (SD card) |
| --- | --- | --- |
| Colosseum | `games/work/colosseum/tree/build/colosseum.nro` | `switch/colosseum/colosseum.nro` |
| XD | `games/work/xd/tree/build/xd-game/xd.nro` | `switch/pokemon-xd/xd.nro` |

## Data on the SD card

| Game | Folder | Files |
| --- | --- | --- |
| Colosseum | `switch/orre-launcher/colosseum/` | your `GC6E01` ISO, `bindings.txt`, `shader-keys-seed.bin`, `settings.txt` |
| XD | `switch/orre-launcher/pokemon-xd/` | your `GXXE01` ISO, the same three |

`bindings.txt` and the seeds are in `games/` (XD's `shader-keys-seed-xd.bin` is named `shader-keys-seed.bin` on the card);
`settings.txt` templates are in `sd-card/`. A line in `settings.txt` wins over the menu. Start from a game held with R
(title mode): Album mode has too little memory. The first start compiles the shaders and takes a few minutes.

## Layout

`minimal/src/host/minimal.c` the menu. `games/` patches and Switch-only files for both games (the PC port is never changed):
one purpose per patch with a `# why:` line; after editing `games/work/<game>/tree`, `games/refresh-patches.py`.
`pins.env` the PC port and decomp commits (`pins.js`).
