# Orre SD Maker

Makes on a PC what the Switch version of Pokémon Colosseum and Pokémon XD can't make itself:

- **HD textures** for Colosseum and for XD: downloads the pack (2.1 GB and 4.1 GB) and converts it to the one file the Switch reads, `textures.pak`.
- **3DS models** for both games: the later Pokémon, Mega Evolutions and forms, made from your own Pokémon Ultra Sun, Ultra Moon, Sun or Moon. With them the walks of the Pokémon that follows you, sharper party and PC box icons (shown while HD textures is on), the items' pictures in the bag and shops, and the names of the later Pokémon, moves, abilities and items in German, French, Italian and Spanish.
- **3DS models for the games' own Pokémon**: the 386 Colosseum and XD already have, from the same 3DS game, to choose instead of their own.
- **Battle Revolution models** for the games' own Pokémon and generation 4's, from your own Pokémon Battle Revolution. Untested: neither a real disc nor the Switch has been tried with these yet, please report how it goes.
- **Extras** for both games, made from your discs: what the Story editor, the Pokémon editor, the other heroes, the Pokédex's walks and the pronouns need, and what the Orre Launcher would otherwise make at its first start (the title screen's models and music, the logos, the Jukebox's song lengths). XD's need your XD disc.

Nothing else has to be installed. It needs 64-bit Windows 10 or 11, 64-bit Linux, or a Mac with Apple silicon (macOS 13 or later), and an internet connection.

## Use

1. Unpack the archive to a folder on your PC.
2. Start **Orre SD Maker** (`Orre SD Maker.exe` on Windows). Windows may warn that it doesn't know the program, as it isn't signed: "More info", then "Run anyway". On a Mac, see below.
3. Tick what you want. For the 3DS models and the extras choose your files:
   - Pokémon Colosseum, North American, as an uncompressed `.iso` (GC6E01). Dolphin converts an `.rvz` to one.
   - Pokémon XD, North American, the same way (GXXE01). Optional: without it XD's own extras aren't made.
   - Your 3DS game as a decrypted `.3ds`. The extras also work without it.
   - Pokémon Battle Revolution as an `.iso`, `.rvz` or `.wbfs`, only for its models.
4. Choose a folder with enough space (the window says how much) and press Start. The window shows each step, what is being worked on, how far it is and how long it still takes.
5. Copy the `switch` folder from there to the root of your SD card and let the folders be merged.

You can stop at any time: the next start goes on where it stopped. What is made already is not made again; delete the file to have it made anew. If something fails, `sd-maker.log` in the folder has the details.

In the game's launcher, turn the models on under Settings → Later generations: generation 7's battle rules and the Pokémon of generations 4, 6 and 7. The other models are chosen there under Pokémon models.

Your ISOs and your 3DS game are only read and never leave your PC. The program contains no game data.

## On a Mac

The Mac version is new and hasn't been run on a Mac yet: please report how it goes.

Move **Orre SD Maker** to your Applications folder. It isn't signed with an Apple certificate, so macOS blocks its first start: open it once, then allow it in System Settings > Privacy & Security ("Open Anyway"). If macOS then still blocks a part of it, or calls it damaged, enter this in Terminal and open it again:

    xattr -dr com.apple.quarantine "/Applications/Orre SD Maker.app"

macOS may ask whether it can use the folder with your files; allow that.

## Build and test

`./setup.sh fetch` first, then `tools/sdmaker/build.py` (needs podman; for the Mac's, `build.py mac`, no podman and no Mac either). The packages go to `work/sdmaker/dist/`. Electron, Python and their checksums are pinned in `build.py`.

    node --test tools/sdmaker/test.js

The program only runs the tools the port and the launcher already have and shows what they print: `scripts/install-textures.py`, `tools/texpak`, `scripts/3ds2pkx/make_models.py`, the game's `tools/pbr2pkx/make_models.py` (GPL-3.0, its licence is beside it), and `sd-extras.js --generations-only --rom` (which runs the walks', item pictures' and names' own), and `sd-extras.js --discs-only` for the extras, `--looks-only` for the models to choose. With `--bake` sd-extras.js runs `orre-bake` (`launcher/export`): the console's own code built for the PC, which makes the first start's files; whatever is missing or of another disc the console makes itself. The games' shaders aren't among them: the console compiles those. `app/jobs.js` has the steps, `app/progress.js` reads the printed lines, `app/texts.js` holds every text. A test fails when a tool changes the lines the window reads.

The model tools' add-on (GPL-3.0), the program that reads Wii discs (nodtool) and the texture packs are downloaded on the player's PC and are not in the packages.
