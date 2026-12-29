'use strict';
// Every text of the window. {name} is a value.
(function (root) {
  const en = {
    lead: "Makes on your PC what the Switch can't make itself: the HD textures, the 3DS models and the extras. Then you copy one folder to the SD card.",
    what: 'What should be made?', files: 'Your files', folder: 'Folder',
    colosseum: 'HD textures for Colosseum', xd: 'HD textures for XD', models: '3DS models for both games', own3ds: '3DS models for the games\' own Pokémon', pbr: 'Battle Revolution models (untested)', extras: 'Extras for both games',
    colosseumAbout: 'Downloads the pack ({size}) and builds textures.pak from it.', xdAbout: 'Downloads the pack ({size}) and builds textures.pak from it.',
    modelsAbout: 'Makes the models of the later Pokémon, Mega Evolutions and forms from your 3DS game, the walks of the Pokémon that follows you, the items\' pictures, and the new names in German, French, Italian and Spanish.',
    own3dsAbout: 'Makes 3DS models for the 386 Pokémon Colosseum and XD already have, to choose instead of their own.',
    pbrAbout: 'Makes models for the games\' own 386 Pokémon and generation 4\'s from your Pokémon Battle Revolution. Nobody has tried these on a Switch yet.',
    extrasAbout: 'Makes what the Story editor, the Pokémon editor, the other heroes, the Pokédex\'s walks and the pronouns need, from your discs, and what the Orre Launcher would otherwise make at its first start (title screen, music, logos). For XD\'s, choose your Pokémon XD too.',
    there: 'made already', choose: 'Choose…', start: 'Start', stop: 'Stop', stopping: 'Stopping…', back: 'Back', openFolder: 'Open folder', again: 'Continue',
    iso: 'Pokémon Colosseum (ISO)', xdiso: 'Pokémon XD (ISO), optional', rom: 'Pokémon Ultra Sun, Ultra Moon, Sun or Moon (.3ds)', wii: 'Pokémon Battle Revolution (ISO, RVZ or WBFS), only for its models', out: 'The folder for the SD card is made here',
    isoTitle: 'Choose your Pokémon Colosseum', xdisoTitle: 'Choose your Pokémon XD', romTitle: 'Choose your 3DS Pokémon game', wiiTitle: 'Choose your Pokémon Battle Revolution', outTitle: 'Choose a folder', allFiles: 'All files',
    filesFor: 'Needed for the models and the extras; the extras also work without the 3DS game. The files are only read and stay on your PC.',
    space: 'Needs up to {need} free while it works, {free} are free.', spaceNone: 'Everything chosen is made already, {free} are free.',
    cantOpen: "This file can't be opened.", archive: "That's an archive. Extract it and choose the file inside.",
    isoPacked: "That's a compressed image (RVZ, WBFS or similar). Convert it to an .iso with Dolphin.", isoNot: "That isn't a GameCube game.",
    isoRegion: "That's another region's version. The North American one (GC6E01) is needed.", isoXd: "That's Pokémon XD. Pokémon Colosseum is needed here.",
    isoRegionXd: "That's another region's version. The North American one (GXXE01) is needed.", isoColosseum: "That's Pokémon Colosseum. Pokémon XD is needed here.",
    isoOther: "That's another GameCube game.", isoRevision: "That's another pressing of the disc. The first one (revision 0) is needed.", isoShort: 'This ISO is incomplete or trimmed. The whole image (1.46 GB) is needed.',
    romEncrypted: 'This game is still encrypted. Decrypt it first, for example with GodMode9 on your 3DS.', romCia: "That's a .cia file. A decrypted .3ds image is needed.",
    romOther: "That's another 3DS game.", romDamaged: 'This file is incomplete or damaged.', romNot: "That isn't a 3DS game (.3ds).", romShort: 'The file seems to be incomplete. It may still work.',
    outMissing: 'Choose a folder.', outWrong: "That isn't a full path.", outFull: 'Not enough space here: {need} are needed, {free} are free.',
    'step-download': '{what}: download', 'step-unpack': '{what}: check and unpack', 'step-pak': '{what}: convert for the Switch',
    'step-make': '{what}: make from your game', 'step-strip': '{what}: optimize for the Switch', 'step-file': '{what}: write the files for the Switch',
    'step-discs': 'Extras: make from your discs',
    connecting: 'Connecting', downloading: 'Downloading', retrying: 'Connection lost, trying again ({why})', checksum: 'Checking the download for errors', unpacking: 'Unpacking images',
    converting: 'Converting images', toolsDownload: 'Downloading the model tools', toolsPrepare: 'Preparing the model tools', readingRom: 'Reading your 3DS game', readingWii: 'Reading your Battle Revolution disc',
    makingFirst: 'Making the first Pokémon, these take longest', making: 'Making Pokémon', makingAgain: 'Trying {count} Pokémon again, {jobs} at once',
    readingDisc: 'Reading your Pokémon Colosseum', stripping: 'Optimizing models', filing: 'Writing files', itemPictures: 'Making the item pictures', readingWalks: 'Reading the walks from your 3DS game', makingWalks: 'Making the walks', makingIndexes: 'Preparing the first start', makingNames: 'Writing the names in the other languages', makingExtras: 'Making the extras',
    waiting: 'waiting', doneStep: 'done', failedStep: 'failed', stoppedStep: 'stopped', took: 'done after {time}',
    of: '{done} of {total}', perSecond: '{rate}/s', left: 'about {time} left', since: 'running for {time}', total: 'Step {at} of {count}, {time} in all',
    seconds: '{s} s', minutes: '{m} min {s} s', hours: '{h} h {m} min',
    log: "The tools' log", runTitle: 'Working', doneTitle: 'Done', stoppedTitle: 'Stopped', failedTitle: "That didn't work",
    goesOnLater: 'The next start goes on where it stopped.',
    copy: 'Now copy the folder "switch" to the root of your SD card and let the folders be merged.', copyModels: "Turn the models on in the game's launcher under Settings → Later generations: generation 7's battle rules and the Pokémon of generations 4, 6 and 7.",
    copyLooks: "Choose the other models for the games' own Pokémon and generation 4's in the game's launcher under Settings → Later generations → Pokémon models.",
    diskFull: 'The disk is full. Make room or choose another folder.', failedAt: 'At the step "{step}":', logAt: 'Everything is in sd-maker.log in the folder.',
    pokemonMissing: "{count} Pokémon couldn't be made ({list}) and keep their stand-in models.", imageUnreadable: "This image couldn't be read and is missing: {file}",
    quitWhile: 'It is still working. Quit anyway?', keepGoing: 'Keep working', stopAndQuit: 'Stop and quit'
  };
  const text = (key, vars = {}) => (en[key] ?? key).replace(/\{(\w+)\}/g, (whole, name) => vars[name] ?? whole);
  const out = { all: en, text };
  if (typeof module === 'object') module.exports = out; else root.texts = out;
})(typeof window === 'object' ? window : globalThis);
