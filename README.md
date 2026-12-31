<h1 align="center">
  <a href="docs/brand/"><img src="docs/brand/banner.png" width="100%" alt="Orre Launcher"></a>
</h1>

<p align="center"><strong>Pokémon Colosseum + XD</strong></p>

<p align="center">
  <a href="https://github.com/chasem-dev/orre-launcher/releases/latest"><img src="docs/download-button.svg" width="248" height="60" alt="Download Orre Launcher from the latest release"></a>&nbsp;&nbsp;<a href="https://discord.gg/pkVwBrSwsZ"><img src="docs/discord-button.svg" width="248" height="60" alt="Join the Pokémon Colosseum Port Discord server"></a>
</p>

<img src="docs/launcher.png" alt="Orre Launcher with Pokémon Colosseum ready to play and Pokémon XD available on the right">


Orre Launcher (formerly Colosseum Launcher) sets up and plays the native PC port of Pokémon Colosseum, and of Pokémon XD: Gale of Darkness, on **Windows, macOS, and Linux**. The launcher guides you through setup, downloads the tools it needs, and gives you one big **Play** button when you're ready.

**Bring your own game.** You need a disc image made from your own North American Pokémon Colosseum disc (or Pokémon XD disc, GXXE01, for XD). The launcher does not include a game or disc image.

This is an unofficial fan project, not affiliated with Nintendo, Creatures, GAME FREAK or The Pokémon Company.

## Download

**[Download Orre Launcher from the latest release](https://github.com/chasem-dev/orre-launcher/releases/latest)**

| Your computer | Download |
| --- | --- |
| Windows | `Orre-Launcher-Setup-<version>.exe`, or `Orre-Launcher-<version>-win-portable.exe` for the portable version |
| Mac — Intel or Apple Silicon | `Orre-Launcher-<version>-mac-universal.dmg` |
| Linux | `Orre-Launcher.AppImage` |

The launcher requires a **64-bit computer** and an internet connection for setup. Required setup tools download automatically.

## Install

**Upgrading from Colosseum Launcher?** Use the built-in updater on Stable or Beta, or install Orre Launcher in the same location. Your settings, games, saves and channel stay in place. Leave existing data folders with the old name alone. On Linux, keep the AppImage’s original name and location if you replace it by hand so Steam shortcuts still work.

### Windows

Open the `.exe` installer and follow the steps, then open the launcher.

**Portable version:** put `Orre-Launcher-<version>-win-portable.exe` in any folder, such as on a USB drive, and open it. Nothing is installed. The first time it runs, it creates an `Orre-Launcher-Portable` folder next to the `.exe` and keeps everything there: settings, setup files, build tools, the game, saves, and save backups. Portable versions don't update themselves: to update, put the new portable `.exe` in place of the old one, next to the same folder. If you already have `Colosseum-Launcher-Portable`, the launcher keeps using it. Keep the old executable’s filename if you have a Steam shortcut to it.

### Mac

1. Double-click the `.dmg`.
2. Drag **Orre Launcher.app** onto **Applications** in the window that opens.
3. Eject the disk image, then open **Orre Launcher** from Applications. If you installed it by hand and both names appear, use the new app and update your Dock shortcut.

### Linux

Download the `.AppImage`, allow it to run as a program in your file manager's permissions settings, then open it.

The first time it opens after each update, it copies itself (about 300 MB) to `~/.cache/colosseum-launcher/app` and runs from there, so closing the game with Stop in Steam doesn't leave a crash report. Delete that folder along with the AppImage to remove the launcher.

## Set up your game

The launcher walks you through three steps:

1. **Download setup files.** Use the suggested location, or choose a different folder before downloading.
2. **Choose disc image.** Select a copy of your own original North American Pokémon Colosseum disc: **GC6E01, revision 0**. Supported files are `.iso` and `.gcm`. Compressed formats (CISO, RVZ, GCZ) need converting to ISO first, which Dolphin does with **Convert File**. The bonus disc is not the game.
3. **Begin setup.** The launcher downloads HD textures and builds the game on your computer. This first setup can take a while.

For **Pokémon XD**, click XD's side of the Play page first. Each game has its own setup folder, disc and memory card: XD saves to `colo-port/xd/card-a` beside Colosseum's `colo-port/card-a`, and an XD save already on Colosseum's card moves there by itself (backed up first). XD is early: it plays with the renderer, display, controller, widescreen, HD text, fast-forward and Skip movies settings, and Online; Colosseum's other extras stay hidden while XD is chosen.

On Mac, setup may ask you to install Apple's Command Line Tools. Follow **Mac setup help** in the launcher. The game is built for your Mac: on Apple Silicon, Beta's game is a native program that draws with Metal, with no Rosetta needed. Stable's game still runs through Rosetta, and setup asks for it.

The progress bar shows what's happening. **View build log** opens more detail; closing that view keeps setup running. When setup finishes, press **Play**.

## Play and change settings

After setup, the main screen is just **Play** and the tabs above it.

- **Gameplay** has the everyday settings in short groups: speed (movies, text speed, fast-forward), the story, shiny and Shadow Pokémon, items and money, and text and language.
- **Battles** has the battle animation speed, quick moves, Exp All and healing, and Difficulty.
- **Randomizer**, **Later generations** and **Co-op** each have a tab of their own.
- **Display** has the screen format, fullscreen, frame rate (30, 60 or 120 fps) and V-Sync.
- **Graphics** has presets (Low, Medium, High, Ultra and Steam Deck), the renderer (Vulkan or OpenGL, and Metal on Apple Silicon, where it is the default), picture sharpness up to 4×, anti-aliasing, filtering, upscaling, the HD textures and HD models.
- **Controls** sets the keys and controller buttons for each GameCube button, and the sticks, triggers and rumble.
- **Manage game** has game updates, rebuilding, the setup folder and disc file, and space cleanup.
- **Launcher** has dark mode, automatic updates, crash reports and your launcher, game and tool versions for support.

The search box above the tabs finds any setting by a word in its name or description (Ctrl+F, or Cmd+F on a Mac). A setting's description shows two lines, with **More** for the rest.

The defaults are **HD textures on**, **4×** picture sharpness, **60 fps** and a picture **as wide as the window**. Changes take effect the next time you start the game.

120 fps is optional and works on any display. It needs a faster computer, and a 120 Hz or faster display shows its full benefit. The game runs at its normal speed at every frame rate.

The launcher also works with a game controller: move with the left stick or d-pad and press **A** to select, **B** to go back and **Start** for Settings. The launcher ignores the controller while the game is running.

In the game, hold **L + R** (Q + E on the keyboard) to fast-forward at 4×, and **A** skips a movie. Under Settings → Gameplay → Speed, fast-forward can instead turn on with one press and off with the next, and run at 2× to 8×.

### Controllers

Any controller SDL knows works: Xbox, PlayStation, Switch and more. GameCube controllers on a USB adapter in Wii U mode are read directly; **Settings → Controls** shows one when it is plugged in, and on Linux offers to add the udev rule it needs. In Battle Mode each controller is the next free player as it is plugged in.

### HD textures

HD textures are **on by default for first-time setup**: all 7,498 of the game's textures upscaled 4×, about **2 GB to download** and **2 GB installed**, with 4 GB free needed during setup. They are checked against a pinned SHA-256 before they are used, and a download that stops continues where it was. Turn them off in **Settings → Graphics**.

**Custom textures:** packs made for Dolphin's Load Custom Textures work unchanged. Put them in the folder **Open custom textures folder** opens. They win over the HD textures, and work with HD textures off.

### Updates

Each launcher version brings a game version. When there's an update, **Update ready** shows in the top bar, and a card under it says what's new. **Update now** does the rest in the right order: it downloads the new launcher, restarts into it, then updates the game, showing each step as it goes. You can hide the steps and keep using the launcher. Only the game has an update? Then it just updates the game. **Later** leaves you alone until the launcher opens again. A portable launcher gets its new version from the releases page.

When a game update is ready, the main button becomes **Update & play**. Your current game stays available until the new setup succeeds. The **▾** beside it has **Update only** and **Play now**.

With **Update automatically** on, launcher updates download by themselves and install when you quit, and Play installs a waiting game update first. With it off, the launcher still checks, at start and every half hour, and shows **Update ready**. Pressing Play with a game update waiting asks whether to update first or play the version you have. Nothing downloads or builds until you say so. After an update, What's new opens once to show what changed.

### Join the Beta

Beta has the newest launcher and the newest game before they are released, and it is for testing, so it may break. Open **Settings → Launcher** and set **Launcher updates** to **Beta**. To leave, set it back to **Stable**. Portable launchers don't have this setting.

### Add to the Linux app menu

Open the AppImage, choose a game and click **▾** beside **Play** → **Add to app menu**. In KDE, open **Games** or search for the game's name. Repeat for the other game to give each its own shortcut. The game starts with your settings. If setup or an automatic update is needed, the launcher opens first.

After moving the AppImage, open it from its new location and choose **Update app menu shortcut** in the same menu. **Remove from app menu** removes only that shortcut and its icon. These entries are per user and live in `$XDG_DATA_HOME/applications` (normally `~/.local/share/applications`).

### Add to Steam

On Windows and Linux, **Add to Steam** on the main screen adds the game to your Steam library as a non-Steam game, with artwork from [SteamGridDB](https://www.steamgriddb.com), so it starts from Big Picture and Game Mode. The artwork is not part of the launcher: it downloads when you choose Add to Steam and is saved only in Steam's artwork folder. Steam closes for a moment while the launcher saves its shortcut. Your other non-Steam games stay as they are, and the launcher keeps a copy of Steam's list from before.

Each game has its own shortcut. Choose Pokémon XD on the Play page and its Add to Steam adds **Pokémon XD: Gale of Darkness** next to Pokémon Colosseum, with its own artwork, and it opens the launcher on XD.

Turn on **Skip Launcher** to have Steam start the game straight away. On a Steam Deck, the **Steam Deck** preset under **Settings → Graphics** suits its screen.

### Start the game from Steam or a shortcut

**Skip Launcher** adds `--play` to the shortcut's launch options, and you can add it to any shortcut yourself. `--play` starts Pokémon Colosseum; `--play=xd` (or `--game=xd --play`, as XD's shortcut has) starts Pokémon XD. `--game=xd` alone opens the launcher on XD. `--play` never downloads or builds anything. If the game needs setup, an update (with **Update automatically** on) or HD textures, or if it closes with an error, the launcher opens instead so you can see why.

### Crash reports

If the game crashes, it saves a report on your computer. **Settings → Launcher → Crash reports** copies the newest one, ready to paste into a bug report, or opens the folder. The launcher never sends a report anywhere.

### Saved games and backups

The launcher keeps your save location when you update or rebuild the game, and makes dated backups before and after playing, and before game updates or cleanup. The memory card is `colo-port/card-a` in your user data folder (`%APPDATA%` on Windows, `~/.local/share` elsewhere), and XD's is `colo-port/xd/card-a`.

You can keep more than one game of each. In the game, **New Game** asks where to save the new game: on a new save of its own, or over one of your saves (the game then asks, as always, before it overwrites one). **Continue** asks which save to play when there is more than one, and the game's own Continue screen then shows it. Each save is a memory card of its own: the first is `card-a`, as before, and the others `card-a-2`, `card-a-3` and so on beside it. The **Saves** tab lists them, with the trainer and party of each, and can choose the save the game plays next, start a new one with the next New Game, or delete one (backed up first). The automatic backups cover every save, since New Game can start over on any of them.

The **Saves** tab backs up saves, opens the backup folder and restores a backup, backing up your current saves first. Backups, restoring, importing and exporting work on the save the game plays next. New installations store backups in **Orre Launcher Backups** in your home folder. If **Colosseum Launcher Backups** already exists, the launcher keeps using it.

To carry on from a save you played in Dolphin, export it as a `.gci` file (North American version), then drop it on **Import a Dolphin save** in the **Saves** tab. Your current saves are backed up first, and the `.gci` file is left as it is.

To carry on in Dolphin, choose **Export .gci file** in the **Saves** tab, then import the file in Dolphin's Memory Card Manager, or put it in Dolphin's GCI folder. Your save here isn't changed. A randomizer run keeps its team, but Dolphin plays the rest as the normal game, as only the port has the randomizer.

### Pokédex

The **Pokédex** tab shows every Pokémon on your disc, read from the disc itself: its 3D model, which you can turn and zoom, its motions, and any other looks it has, such as a shiny one. Each Pokémon says how you can get it. Those the game keeps out of reach carry a lock: **Battle only** for those trainers use but you can't catch, and **Hidden on disc** for those that are on the disc but never appear in the game.

### Pokémon packs

A Pokémon pack adds Pokémon of your own making to the game: new species, fakemon, or forms of the game's own, each with its own name, stats, types, abilities, moves and evolutions, and its own 3D model and sprites if you like. Press **Open Pokémon packs folder** in the Pokédex: each pack is a folder there, and each Pokémon a folder in it with a `pokemon.json`. Pack Pokémon show in the Pokédex after the ones they're based on. To play with one, pick it as a starter on a **New Game**, or let the randomizer choose it. [docs/pokemon-packs.md](docs/pokemon-packs.md) is the guide to making one.

### Later generations

Under **Settings → Later generations**, three choices that go together or apart:

- **Battle rules**: Colosseum (Gen 3), Diamond and Pearl (Gen 4), where each move is physical or special by itself rather than by its type, a sandstorm raises Rock types' Sp. Def, and the moves Diamond and Pearl changed play as they did there, or X and Y (Gen 6), which have every mechanic below, Gen 6 types, and Generation 6's level-up moves. An online room plays by the rules its host chose under **Rules**, whatever either player's setting.
- **Customize rules** (below Battle rules, open by default): Gen 6 types first, then what each generation changed about how a battle plays, each its own switch, so a player can mix them: the battle rules turn on their generation's, and any can be turned on or off on top. Under Colosseum's rules, the battle engine's mechanics aren't listed. They are listed in `src/mechanics.js` (with which generation brought each), and the game plays each as a bit of the expansion file's MECH chunk (the port's `host/mechanics.h`); the battle engine's need Diamond and Pearl or X and Y rules. Generation 6's are checked against Pokémon Showdown: critical hits 1.5× with its stage rates; Generation 5 and 6's damage, its modifiers in 4096ths in Showdown's order; sleep of 1 to 3 turns; Electric types can't be paralyzed; Grass types ignore powder and spore moves; Ghost types escape traps; weather abilities last 5 turns (8 with their rock); Protect in a row a third as likely each time; 2 to 5 hit moves hitting 2 or 3 times more often; sound moves through substitutes; Generation 6's move changes (Knock Off, Hidden Power, Toxic, Defog, Wring Out and Crush Grip, Disable, Encore and Taunt's turns, binding moves) and ability changes (Sturdy, Lightning Rod, Storm Drain, Effect Spore, Keen Eye, Frisk, Oblivious against Taunt, Stench's flinch); Assault Vest, Eviolite, Rocky Helmet and Weakness Policy, and Mental Herb curing Taunt, Encore, Torment and Disable too; Generation 6's higher base stats (Pikachu, Clefable, Alakazam and others); and hidden abilities the game has (Ninetales' Drought), which a team builder set can have and the game reads from an online member's ability slot 2. An online room's host can turn any of them on or off under **Customize rules**; a room keeps only the changes (`mechanics`).
- **Generation 4 Pokémon**: the 107 Pokémon from Turtwig to Arceus, with their stats, abilities, learnsets and evolutions, and the new moves Colosseum can play, in your game and the Pokédex. A new move plays as a move Colosseum has with the new move's own power, accuracy, PP, type and priority; moves with nothing close, such as Trick Room, are left out. Nothing in the game hands them out yet.
- **Gen 6 types** (first under Customize rules): Generation 6's types, under any battle rules (X and Y's have them unless turned off), in both games: the Fairy type it brought, and its type chart. The Pokémon of the first four generations that became Fairy types are Fairy types (Clefairy, Gardevoir, Togepi, Marill, Mawile and the rest), and so are Charm, Sweet Kiss and Moonlight; Generation 6's chart applies (Dragon moves don't affect a Fairy type, and Steel no longer resists Ghost and Dark); and Fairy Wind, Disarming Voice, Draining Kiss, Play Rough, Moonblast, Dazzling Gleam and Baby-Doll Eyes are new moves, which Pokémon learn at the levels they do in Generation 6. Your Pokémon from before the setting are Fairy types too, and one already past such a level can remember the move from the Move Deleter in Mt. Battle's Pokémon Center (XD's Move Teacher there). Turned off again, your Pokémon simply don't know their Fairy moves any more: each leaves an empty move slot (the same goes for Generation 4 moves with Generation 4 turned off). Under Colosseum's rules, where a move's type decides, Fairy-type moves are special. An online room has them when its host turns on **Gen 6 types** under Customize rules; a party's Fairy moves are checked against what each Pokémon could learn in Generation 6. The Strategy Memo and summary matchup grids in XD still list the game's own 17 types.

Their data is [Pokémon Showdown's](https://github.com/smogon/pokemon-showdown) (MIT), checked against Pokémon Battle Revolution's (`scripts/generation-data`; the Fairy type's from Showdown's Generation 6 data, `fairy.js`). Until their assets are made, a Pokémon Colosseum has stands in for each one's looks and cry. **Battle Revolution assets** makes their models, icons and cries from your own Pokémon Battle Revolution disc, with no Blender: the game's `tools/pbr2pkx`, built on StarsMmd's Blender add-on for GameCube models. The cries are the disc's own, which the game plays when a Pokémon is sent out, faints or is looked at, as it plays its own Pokémon's.

### Randomizer

Under **Settings → Randomizer**, the randomizer swaps the game's Pokémon for others, chosen by a seed: your starters, Shadow Pokémon, trainers' Pokémon and gifts, each on its own switch. You can limit it to the generations you like, let it choose the Pokémon of your Pokémon packs too, keep Pokémon about as strong as the ones they replace, and leave legendaries out.

It starts with your next **New Game**, and the seed is kept inside that save. Fights stay the same when you lose and try again, and the run goes with the save through backups and imports. An existing save is never changed, and a run keeps its seed whatever the settings say later. Share a seed and the same choices to play the same run as a friend.

### Story editor

The **Story editor** tab changes the Pokémon every trainer in the story battles with, and what every shop sells, in Colosseum and in XD. Everything is read from your own disc, including where each battle is fought. **Places** lists the story's towns in the order you reach them, each with its rooms (Phenac City's Mayor's House, Pre Gym and Stadium) and its shops, and a room shows its trainers with their teams. A trainer you battle more than once in a room has a button for each battle, and a battle with a Shadow Pokémon shows both of its teams: **Not snagged yet**, and **Already snagged**, the team the game uses when you come back after snagging it. While those two teams match, a change to one goes to the other too. Pick a Pokémon to change its species, level, held item, moves, ability, nature, gender, IVs and EVs, add Pokémon to a team of fewer than six, or take some out. Its **Ability** list is the Pokémon's under your battle rules (Breloom has Poison Heal from Gen 4 rules on), with its hidden ability marked **(Hidden)**: a trainer's Pokémon battles with that when **Hidden abilities** is on under **Customize rules**, and with its first ability until then. Search finds a trainer by name, class or Pokémon.

A Shadow Pokémon is one Pokémon wherever you meet it, so a change to it shows in each of its battles, and the Snag List names its new species. **Shadow Pokémon** lists them all, with the trainers who battle with each. In XD you can also change a Shadow Pokémon's Shadow moves. **Shops**, or a town's shops under Places, lets you add items, take them out or change their order. Prices are each item's own, so an item the disc gives no price is free. Mt. Battle's and the Colosseums' trainers are in their own rooms, and trainers no battle names (Battle Mode's) are at the end.

Expand **Battle quotes** on a trainer to edit their opening, victory and defeat lines. A blank line restores the original. The game still decides which scenes play. Choose **Shiny** on an individual opponent to make it shiny for that battle. Shadow Pokémon keep their usual shiny rules.

**Chests** changes the item and quantity in unopened item boxes. Story keys stay in place. **TMs** lets you pick a move for each of TM01–50, including moves from enabled generations. Every copy changes, and the same Pokémon can learn it as before. TM51–184 keep their Game Corner moves. Add them or the four new Poké Balls under **Shops** or **Chests**. The Pokémon that can learn those extra TMs depend on your run’s active generations.

In XD, **Poké Spots** lets you pick up to 32 equally likely visitors per spot. This overrides the usual pool for new visits. Munchlax and Bonsly keep their special visits. Reset a spot to use your normal settings again.

Every change is saved as you make it, in a version: keep as many as you like, and turn on **Play with this version** for the one the story plays with. With none chosen, the game plays as the disc has it. **Export** saves a version as a file to share, and **Import** (or dropping a file on the page) adds one someone shared. Your edits take the place of a randomized run's choices, and online battles don't use them.

### Online battles

The **Online** tab is where you battle other players. Build a party first: **New party** opens the team builder, where you choose six from the Pokédex and give each its own set, as in Pokémon Showdown: four moves, a held item, its ability and nature, EVs and IVs, a nickname, gender and whether it's shiny. The moves list shows every move each Pokémon can learn in the third generation's games, as Pokémon Showdown's does (by level, TM, move tutor, egg or event, in Ruby, Sapphire, Emerald, FireRed, LeafGreen, Colosseum or XD), and how; others can still be chosen and are marked. Stats are worked out as you go, at level 50 or 100. **Import** and **Export** take a team in Showdown's text, and **Copy to a new party** on your Story party starts a party from the Pokémon in your save. A Pokémon with no moves chosen battles with the moves it learns by the room's level. You can keep as many parties as you like, and pick the one you want to battle with.

A party is of **Generation 3** or **Generation 4**, chosen at the top of the team builder. A Generation 4 party can also have the 107 Generation 4 Pokémon and their moves, and the team builder shows each move and ability as it plays under Diamond and Pearl battle rules (Shadow Ball is special, Magnemite can have Sturdy), with every move a Pokémon can learn in Diamond, Pearl, Platinum, HeartGold or SoulSilver, or bring over from Generation 3 by Pal Park. A Generation 4 party battles in rooms on Diamond and Pearl or X and Y rules (**Rules** under Create room), and choosing one picks Diamond and Pearl for you; a Generation 3 party can battle under any. A **Generation 6** party also learns moves as in X and Y (and keeps what it could bring over from Generations 3 and 4), can have its hidden ability where the game has it, and can hold Assault Vest, Eviolite, Rocky Helmet or Weakness Policy; it battles only in rooms on X and Y rules, and a room's legality check uses Generation 6's learnsets. Both games of a Diamond and Pearl room have the Generation 4 Pokémon, each looking as your own Battle Revolution models make it, or as its stand-in until you make them, which changes nothing in the battle.

**Create room** opens a room in the **Format** you choose. **Casual** is a room at level 50 or 100, with 3 or 6 Pokémon each (the first three of your party in a 3-Pokémon battle) and no rules. The competitive formats are the ones players have used for years on Pokémon Showdown and OrreLink:

- **Orre Colosseum**: the official doubles format. Level 100, bring 6 and pick 4, no box legendaries or mythical Pokémon (so no Groudon or Celebi; Articuno and Latios are fine), no Soul Dew, and the sleep, freeze, species, item and self-KO clauses.
- **Hoenn Stadium**: the official singles format, the same rules with 3 picked.
- **Gen 3 OU**: Smogon's 6-on-6 singles, with no team preview and the other player's HP as a bar only: no Ubers, species, sleep (Smogon's, where Rest doesn't count) and freeze clauses, no one-hit KO or evasion moves, and Smogon's other bans (Sand Veil, Soundproof, Quick Claw, Assist, Swagger, and its Baton Pass and trapping rules).

**Customise** changes any of a format's rules. A room with Orre Unlimited (all Pokémon, Soul Dew allowed) or Orre Limited (level 50, no legendary Pokémon) shows that name, as do the Hoenn ones; any other change shows as, say, **Orre Colosseum\* (custom)** with what changed. **Games** makes the room a best of 3 or 5: you keep the same party for the whole set, and with team preview you pick again before each game. The game itself checks the clauses that happen in battle, as the original game's Battle Mode does, and every online battle has critical hits and Soul Dew working, as link battles did; what a party may bring is checked by the launcher before you make or join a room, and by the room server. A room your party can't play says why.

Your game starts and waits in the stadium, and your room appears for everyone on the list. Untick **Show on the room list** to keep it private and give a friend the code instead. When someone joins, your game starts again and you're both in the battle: first the screen with both trainers and their Pokémon, then, with team preview, the game's own selection screen, where you each pick your Pokémon in order with the buttons shown beside them (you have 90 seconds, then the first of your party go; the other player's picks show once you've both chosen), and after the battle its results, with each Pokémon's HP and who won. A game from before these screens closes while you each pick on the Online tab instead. Players choose their moves at the same time. **Give in** from the battle menu ends the battle, and closing the game counts as leaving.

Both players need games that battle the same way, and launchers that do too. Games have a battle version, which changes only when a battle could go differently: a move, an ability, an item, the rules or the online battle itself. So a friend on an older or newer game can still battle you until that number changes. Games from before battle versions need the very same build. The Rooms tab shows your own game, its battle version and your launcher version to compare with a friend's. A room you can't join says why: whose game or launcher is older, so who needs to update, or that one of you is on Beta and the other on Stable, and, when the update is yours, **Update to join** opens the update. Afterwards, find their room on the Rooms tab again. Join and Watch by code say the same. While you wait in a room, the banner says which battle version challengers need. If a battle still stops because the two games no longer agree, the message names the game versions to put in your report.

**Watch** a battle under way from the room list, or type its code and choose **Watch**. Your game plays the battle from its start with the same screens and battle camera the players see, without their menus: while they choose, the text box says *Players are selecting moves...*. Come in late and it fast-forwards until it has caught up. You don't need a party to watch, only the same version of the game as the room, and the players see how many are watching. **Stop watching** closes it.

**Pokémon XD** battles online too. Its parties come from the team builder, which reads the Pokémon from your Colosseum disc, so set up Colosseum's disc as well. **Colosseum and XD players can join** is on by default, so a player of either game can take your room (untick it for a room for your own game only), and **Show on the room list** is on too: the two games play one battle, with XD following Colosseum's rules where they differ. XD's online battles have Colosseum's timers, the in-game pick screen with team preview, and the screens around a battle. Both games must have the same battle version, or, for games from before battle versions, come from the same version of the port.

### Game Boy Advance

The game links with a Game Boy Advance as it did through the GCN-GBA cable: register your team from Pokémon Ruby, Sapphire, Emerald, FireRed or LeafGreen for Colosseum Battle, trade Pokémon between the two games, and spend the GBA game's Poké Coupons on prizes.

Under **Settings → Game Boy Advance**, choose your save: the `.sav` (or RetroArch `.srm`) your emulator keeps. The launcher looks in the usual emulator folders and offers what it finds, shows the trainer and party, and says if the save isn't ready to link: Colosseum links only with a game saved inside a Pokémon Center, far enough along (the Pokédex in Ruby, Sapphire and Emerald, the National Pokédex in FireRed and LeafGreen), and in English. When the game asks for the GBA, it answers from the save, as the program it sends the GBA would, and writes trades and prizes back into it as the GBA game saves them. In a trade, your controller also chooses the GBA's side. A copy of the save goes to **GBA saves** in your backup folder before each session. Close your emulator first, so it doesn't save over what the game wrote.

No GBA BIOS or Game Pak is needed. Linking from the save alone has been checked with Emerald; if it doesn't work with your game, open **If linking doesn't work: run the GBA itself** under Advanced and choose a dump of the Game Pak the save belongs to. The GBA then runs inside the game with [mGBA](https://mgba.io), as Dolphin's Integrated GBA does, and the Game Pak does the linking itself, as on a console; a BIOS dump is optional. You also need this to choose moves on a GBA's screen in Colosseum Battle, or to scan e-Reader cards. Colosseum never showed a GBA game itself: on a console the GBA was a separate handheld on the cable, and here its screen sits in a corner instead. Press **G** (**Back** on a controller) to use it and again to go back, and hold it to turn the GBA on or off. The GBA turns on and off by itself when the game asks you to, unless you turn that off. With an e-Reader, drop a card's `.raw` file on the game's window to scan it. Sockets 3 and 4 are for linking three GBAs at once.

### Privacy

The launcher sends nothing personal. Every 10 minutes it checks in with the online count server: your launcher and game versions, OS, update channel, whether the game is running, and a random ID made on first run. That's what the online count in the top bar is made from. Turn off **Share anonymous usage** under Settings → Launcher and you'll still see the count, without being part of it. An online room passes your trainer name and party to the other player through that server, and no address is stored. Otherwise the launcher talks to GitHub and the port's GitLab for updates, the setup files and the HD textures. Your disc image never leaves your computer.

## Need help?

Open the activity log with **Activity log** in the status bar, choose **Copy log**, and [open an issue](https://github.com/chasem-dev/orre-launcher/issues/new/choose) with it. Crash reports are kept in `colo-port/crashes` in your state folder (`%LOCALAPPDATA%` on Windows, `~/.local/state` elsewhere).

## Credits

| | Who | For |
| --- | --- | --- |
| <img src="https://github.com/chasem-dev.png?size=96" width="48" height="48" alt=""> | **[Chase Myers](https://github.com/chasem-dev)** | The launcher and the PC port |
| <img src="https://github.com/snatcherLeo.png?size=96" width="48" height="48" alt=""> | **[snatcherLeo](https://github.com/snatcherLeo)** | Engine expertise |
| <img src="https://github.com/dougchansan.png?size=96" width="48" height="48" alt=""> | **[dougchansan](https://github.com/dougchansan)** | The [pkmn-colosseum](https://github.com/dougchansan/pkmn-colosseum) decompilation the game is built from |
| <img src="https://github.com/imyourhuckleberryponcho.png?size=96" width="48" height="48" alt=""> | **[imyourhuckleberryponcho](https://github.com/imyourhuckleberryponcho)** | The [pokemon-xd-decomp](https://github.com/imyourhuckleberryponcho/pokemon-xd-decomp) decompilation XD is built from |
| <img src="https://github.com/SteamGridDB.png?size=96" width="48" height="48" alt=""> | **[SteamGridDB](https://www.steamgriddb.com)** | The artwork used by **Add to Steam** |
| <img src="https://github.com/StarsMmd.png?size=96" width="48" height="48" alt=""> | **[StarsMmd](https://github.com/StarsMmd)** | Years of work on Colosseum, XD and Battle Revolution's files: the [GoD Tool](https://github.com/StarsMmd/GoD-Tool) and the [Blender add-on for GameCube models](https://github.com/StarsMmd/Blender-Addon-Gamecube-Models), which Battle Revolution Pokémon packs are made with |
| <img src="https://github.com/mgba-emu.png?size=96" width="48" height="48" alt=""> | **[mGBA](https://mgba.io)** | The Game Boy Advance in the game (Mozilla Public License 2.0) |

## For developers

### What it builds

The game is [pokemon-colosseum](https://git.softwareauralabs.com/chase/pokemon-colosseum) (the port, on GitLab), compiled from the [pkmn-colosseum](https://github.com/chasem-dev/pkmn-colosseum) decompilation, with the renderer's sources from [sms-pc-port](https://github.com/chasem-dev/sms-pc-port). `src/game-release.json` pins all of them to exact commits; the game folder holds the port with `deps/pkmn-colosseum` and `deps/sms-pc-port` inside it. The launcher only reads those repositories: its own changes to the port, for its private toolchain and for paths with spaces, are `scripts/port-launcher.patch`, applied to the checkout. `scripts/build-colosseum.sh` runs the port's own `build.sh` there. No game data is in any of those repositories, and the build needs none: the player's disc is read when the game runs.

The launcher is built on [SMS Launcher](https://github.com/chasem-dev/sms-launcher)'s setup: the same three steps, private toolsets and release pipeline, without that game's extras.

### Run locally

```sh
npm ci
npm start
```

Node 22.12 or newer.

### Online battles

The rooms and the online count are [colosseum-server-api](https://github.com/chasem-dev/colosseum-server-api), a Cloudflare Worker. `COLO_TELEMETRY_URL=http://localhost:8787 npm start` points a development launcher at one running with `npm run dev` (a development launcher reports nothing without it). `src/online.js` is the launcher's side, and the game's `host/online.c` lists the lines the two exchange. A room's build is the game's battle version (`colosseum-battle-N`, `xd-battle-N`, `cross-battle-N`), which the game declares in `host/battleversion.h` and the launcher reads from its executable; games from before it are named by their commits. The game's header says when to bump it. `src/formats.js` holds the formats and checks parties; the room server keeps a copy (its `scripts/formats.mjs` makes it from this one), so change it here and make that again.

### Test and package

```sh
npm test
npm run dist -- --linux --x64     # or --win --x64, --mac --universal
```

`node scripts/smoke-build-tools.js` downloads the pinned tools and builds the game as a player's launcher does, from a folder with spaces in its name, then starts it far enough to ask for its disc. **Game build** (`game-build.yml`) runs it on Linux, Windows, and Intel and Apple Silicon Macs.

### Build tools

See [docs/build-tools.md](docs/build-tools.md).

**Your own MSYS2 (Windows, advanced).** Set the environment variable `COLO_MSYS2_ROOT` to an MSYS2 folder (the one containing `usr` and `mingw64`) and restart the launcher. It then uses that MSYS2 for every build and never downloads its own Windows tools. This is for setups the prepared tools cannot run on. Install the packages from MinGW64: `pacman -S --needed mingw-w64-x86_64-gcc mingw-w64-x86_64-cmake mingw-w64-x86_64-SDL2 mingw-w64-x86_64-ninja mingw-w64-x86_64-python patch git rsync curl unzip`. The game's build downloads llvm-mingw into the game folder for its clang. To use another clang 19 or newer, set `COLO_CLANG` to the command (such as `"C:/llvm/bin/clang-19.exe"`) and `COLO_CLANG_INC` to its headers (such as `C:/llvm/lib/clang/19/include`). Unset `COLO_MSYS2_ROOT` to go back to the prepared tools.

### Build caches

Every game version builds in a folder of its own, so a build keeps what it compiled for the next. The game's units go through the port's `tools/unit_cache.py`, keyed on the preprocessed source, flags, symbol tables and tool versions, and the renderer through `ccache`. Results name no path of the build, so they hold in any folder. They live in `compiler-cache` in the launcher's data folder, trimmed to about 2.5 GB, and **Free up space** clears them. A failed build through them is tried once without. **Game build** keeps the same caches between CI runs (`COLO_COMPILER_CACHE_DIR`). A pull request or Beta also skips the build on a system where the exact same inputs already built and started: the game's pins, the tools, the launcher code that builds it and the workflow. Beta's game version names the day, so Beta still builds on each system once a day. Weekly runs and releases always build.

### Versions and releases

The displayed name comes from `productName` in `package.json`. Keep the original package name, app ID, Linux desktop ID and Mac signing identity so existing installations can update in place. Stable and Beta use the same profile. The launcher checks for earlier data folders before taking the single-instance lock.

Every push to `main` also rebuilds the Beta (`refresh-beta.yml`, `build.yml`), which checks hourly for new commits on the port's branch. Beta builds Colosseum and Pokémon XD from that branch's newest commit, each with the decomp the commit names in its `tools/ci/linux-build.sh` (`DECOMP_REF` and `XD_DECOMP_REF`), so a room for both games pairs them. A pull request becomes a preview when **Build launcher** is run by hand with its number. **Game source** under Manage game builds from another port or decomp for testing.

Each published Beta is announced in Discord when the `DISCORD_BETA_WEBHOOK` repository secret holds a channel webhook URL (in Discord: the channel's **Edit Channel → Integrations → Webhooks → New Webhook → Copy Webhook URL**, then `gh secret set DISCORD_BETA_WEBHOOK`). The message has the launcher and game versions, links to the release and both commits, and the notes added to Beta in `changelog.json` since the last Beta (all of them if the last Beta's notes can't be read). Without the secret, or if Discord is unreachable, Beta still publishes.

Pushing a higher `version` in `package.json` to `main` releases it: `release.yml` makes the tag and a draft, packages all three systems and attaches the tool archives while it requires the pinned game to build everywhere (`game-build.yml`), then publishes. That build is skipped when the pull request merged for the release already passed it on every system with exactly the same files, so let its checks finish before merging for a faster release.

`npm run update:game` selects the newest commit of the port's branch and the decomp and renderer commits it pins, bumps the version and drafts the changelog. It moves Pokémon XD's pin (`src/xd-release.json`) to the same commit, with the `XD_DECOMP_REF` that commit names, because rooms for both games pair only builds of one port commit; commit `src/xd-release.json` with the rest. `npm test` fails for a release from 0.4.1 on whose XD pin isn't at Colosseum's commit. For a launcher-only release, `npm run update:game -- <the commit in src/game-release.json>` moves only XD there, without a version bump. Stable stays on the x86_64 game until then: `"rosetta": true` in `src/game-release.json` marks a game from before the native Apple Silicon build, and on that mark the launcher keeps Rosetta and Vulkan and CI expects x86_64. Beta's build drops the mark, and so does moving the pin, which brings Apple Silicon to Stable. See [AGENTS.md](AGENTS.md) for the changelog's rules.

### Launcher updates and Mac signing

Updates come from this repository's releases through `electron-updater`. Mac updates need every release signed with one certificate: `scripts/make-mac-cert.sh` makes a self-signed one, and the repository's `MAC_CSC_LINK` and `MAC_CSC_KEY_PASSWORD` secrets hold it. Keep its folder: a new certificate breaks updates for every install. The app is not notarized, so macOS asks to confirm the first time it opens.
