# Orre SD Maker

Makes on a PC what the Switch version of Pokémon Colosseum and Pokémon XD can't make itself:

- **HD textures** for Colosseum and for XD: downloads the pack (2.1 GB and 4.1 GB) and converts it to the one file the Switch reads, `textures.pak`.
- **3DS models** for both games: the later Pokémon, Mega Evolutions and forms, made from your own Pokémon Ultra Sun, Ultra Moon, Sun or Moon.

Nothing else has to be installed. It needs 64-bit Windows 10 or 11, or 64-bit Linux, and an internet connection.

## Use

1. Unpack the archive to a folder on your PC.
2. Start **Orre SD Maker** (`Orre SD Maker.exe` on Windows). Windows may warn that it doesn't know the program, as it isn't signed: "More info", then "Run anyway".
3. Tick what you want. For the 3DS models choose your two files:
   - Pokémon Colosseum, North American, as an uncompressed `.iso` (GC6E01). Dolphin converts an `.rvz` to one.
   - Your 3DS game as a decrypted `.3ds`.
4. Choose a folder with enough space (the window says how much) and press Start. The window shows each step, what is being worked on, how far it is and how long it still takes.
5. Copy the `switch` folder from there to the root of your SD card and let the folders be merged.

You can stop at any time: the next start goes on where it stopped. What is made already is not made again; delete the file to have it made anew. If something fails, `sd-maker.log` in the folder has the details.

In the game's launcher, turn the models on under Settings → Later generations: generation 7's battle rules and the Pokémon of generations 4, 6 and 7.

Your ISO and your 3DS game are only read and never leave your PC. The program contains no game data.

## Build and test

`./setup.sh fetch` first, then `tools/sdmaker/build.py` (needs podman). The packages go to `work/sdmaker/dist/`. Electron, Python and their checksums are pinned in `build.py`.

    node --test tools/sdmaker/test.js

The program only runs the tools the port and the launcher already have and shows what they print: `scripts/install-textures.py`, `tools/texpak`, `scripts/3ds2pkx/make_models.py` and `sd-extras.js --generations-only`. `app/jobs.js` has the steps, `app/progress.js` reads the printed lines, `app/texts.js` holds every text. A test fails when a tool changes the lines the window reads.

The model tools' add-on (GPL-3.0) and the texture packs are downloaded on the player's PC and are not in the packages.
