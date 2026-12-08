Pokemon Colosseum and Pokemon XD for the Nintendo Switch (homebrew, Atmosphere)
==================================================================================

EXPERIMENTAL. The base game of both should play through on the Switch, but some of the PC version's extra
features may not work yet. Online play is missing on the Switch. Fast-forward works (hold L+R).

NO GAME FILES AND NO ISOs COME WITH THIS PACKAGE. You need your own discs of both games.

Install
-------
1. Copy the switch folder of this ZIP onto your SD card's root (it merges with the switch folder there):
     sdmc:/switch/orre-launcher/orre-launcher.nro
     sdmc:/switch/orre-launcher/colosseum/    colosseum.nro, bindings.txt, settings.txt, shader-keys-seed.bin
     sdmc:/switch/orre-launcher/pokemon-xd/   xd.nro, bindings.txt, settings.txt, shader-keys-seed.bin
2. Put an unpacked ISO of your own North American disc into each game's folder:
     Pokemon Colosseum: GC6E01 (revision 0)  ->  sdmc:/switch/orre-launcher/colosseum/
     Pokemon XD:        GXXE01 (revision 0)  ->  sdmc:/switch/orre-launcher/pokemon-xd/
3. Start the Orre Launcher from the Homebrew Menu in title mode: hold R while starting a game from the
   HOME menu. Album (applet) mode does not have enough memory.

The Orre Launcher holds both games: pick one with its tabs (or Y), set it up, press Play.
The first start of each game compiles every shader behind a loading screen (a few minutes). Later starts
load from the cache in seconds.

Performance and a small overclock
---------------------------------
Both games draw at the Switch screen's own resolution:
  Pokemon Colosseum: 1.5x (720 lines), handheld and docked
  Pokemon XD:        1.5x (720 lines) handheld, 2.25x (1080 lines) docked
While a game runs, the GPU is raised to the highest stock clock of the mode (460.8 MHz handheld, 768 MHz
docked); a higher clock set by another program is kept.

At stock clocks most of both games holds 60 frames a second. A few busy places do not: Pokemon XD's Gateon
Port and Cipher's lab run at about 50 handheld. For a steadier 60, play with a small GPU overclock through an
overclocking sysmodule (sys-clk, for example): at 614.4 MHz handheld with the CPU at its stock 1020 MHz, the
lab held 59 to 60 in our tests and Gateon Port 52 to 60. Overclocking makes the console warmer and drains
the battery faster; keep to modest values. A lower resolution (Settings -> Graphics, or SMS_GX_SCALE in
settings.txt) gives 60 at stock clocks instead, at a softer picture.

Differences from the PC version
-------------------------------
- 60 frames a second at most (no 120 fps); vsync is always on. Fast-forward (hold L+R) and the faster
  battle speed run the game's clock faster, in longer steps per frame.
- Resolution and graphics have their own defaults per mode instead of the PC's presets; OpenGL (Mesa) only;
  anisotropic filtering 4x, no MSAA.
- HD models in Pokemon XD (detailed people in the field) cost frames on the console and are off until you
  turn them on (Settings -> Graphics -> HD models).
- Later generations, language packs and randomizer Pokemon packs are made by the PC launcher from your disc
  (the source repository's switch-port/sd-extras.js) and copied over.
- ZL and ZR are buttons, not analog triggers; the button layout is in bindings.txt.
- Left out: window modes, displays, background input, Discord presence, automatic updates, usage reports.

Settings and logs
-----------------
Settings are in the Orre Launcher; a few more are in each game's settings.txt (all commented out: the
defaults apply; a line there wins over the launcher). Each start writes a log into the game's logs/ folder.

Source and build instructions: switch-port/README.md in the source repository.
