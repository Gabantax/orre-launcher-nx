#!/usr/bin/env node
// Writes the menu language template (every English text the Orre Launcher and the in-game Settings and Quit screens
// show) as sd-card/switch/orre-launcher/lang/template.txt, and reports what a translation lacks or gets wrong:
//   node launcher/i18n-template.js                  write the template
//   node launcher/i18n-template.js --check FILE     list the texts FILE lacks and the lines no text matches
// Read from the launcher's sources, the built games' launcher data (games/work/<game>/launcher, or --data DIR ...) and
// the game tree's Settings sources; so it is run after a build. The keys are found by their look (texts(), looksLikeText):
// a few that are never shown cost a translator nothing, one that is missed stays English.
'use strict';
const fs = require('fs'), path = require('path');
const HERE = __dirname, SP = path.dirname(HERE);
const OUT = path.join(SP, 'sd-card', 'switch', 'orre-launcher', 'lang', 'template.txt');

// C source to tokens: { s: decoded string } for a literal (adjacent ones joined), { t } for anything else
function tokens(src) {
  const re = /\/\/[^\n]*|\/\*[\s\S]*?\*\/|"((?:\\.|[^"\\\n])*)"|'(?:\\.|[^'\\\n])*'|#[ \t]*include[^\n]*|[A-Za-z_]\w*|\d+|\S/g;
  const out = [];
  for (let m; (m = re.exec(src));) {
    if (m[0].startsWith('//') || m[0].startsWith('/*') || m[0].startsWith('#')  && m[0].includes('include')) continue;
    if (m[1] === undefined) { out.push({ t: m[0] }); continue; }
    const s = unescapeC(m[1]);
    const last = out[out.length - 1];
    if (last && last.s !== undefined) last.s += s; else out.push({ s });
  }
  return out;
}
function unescapeC(s) {
  const bytes = [];
  s.replace(/\\([0-7]{1,3}|x[0-9a-fA-F]{2}|.)|([^\\]+)/g, (_, esc, plain) => {
    if (plain !== undefined) bytes.push(...Buffer.from(plain));
    else if (/^[0-7]/.test(esc)) bytes.push(parseInt(esc, 8));
    else if (esc[0] === 'x' && esc.length > 1) bytes.push(parseInt(esc.slice(1), 16));
    else bytes.push(({ n: 10, t: 9, r: 13 })[esc] ?? esc.charCodeAt(0));
  });
  return Buffer.from(bytes).toString('utf8');
}

// ("2×", "45%" and the like need no translation)
const hasWord = s => /\p{L}{2}/u.test(s.replace(/%[-+ #0]*[\d*]*(\.[\d*]+)?[hljztL]*[a-zA-Z]/g, ''));
// calls whose strings are never shown
const HIDDEN = new Set(['colo_log', 'fopen', 'strcmp', 'strncmp', 'strcasecmp', 'strncasecmp', 'strstr', 'strchr', 'getenv', 'setenv', 'gpath', 'se_path',
  'row_on', 'row_value', 'sscanf', 'strtok', 'opendir', 'mkdir', 'remove', 'printf', 'fprintf', 'sizeof', '__asm__', 'logmsg', 'SDL_SetHint',
  'PKNAME', 'game_name', '_Static_assert', 'bake_fnv', 'jb_disc_has', 'apply_pair']);   // (jb_disc_has: words the Jukebox looks for in a song's name; apply_pair: host/cheats.c's log)   // (a game's names: the player's language pack has them, model/words.h)
function looksLikeText(s) {
  if (!/\p{L}{2}/u.test(s.replace(/%[-+ #0]*[\d*]*(\.[\d*]+)?[hljztL]*[a-zA-Z]/g, ''))) return false;
  if (/COLO_|SMS_|^\/|^--|\\|\{"|":|^#|<\/|^\.\w+$/.test(s)) return false;
  if (/sdmc:|%s\/|\/%s/.test(s) && !/[a-z]{2,} [a-z]{2,}/i.test(s)) return false;   // a path (a sentence that names one is shown)
  if (!/\s/.test(s.trim())) {
    if (/^Sp[A-Z]$/.test(s)) return true;   // the stats' short names (teambuild.c TB_STATS: SpA, SpD), put in through TR
    if (/[=_\/]|\.\w{1,4}$|[a-z][A-Z]|^[a-z0-9.\-]+$/.test(s)) return false;   // ids, files, camelCase
    if (/^[A-Z0-9]{3,}$|^[0-9A-Za-z]{20,}$|^[A-Z]{4}\d\d$/.test(s)) return false;   // file magics, disc ids, digit sets
  }
  if (/\bvec\d|\buniform |\bvarying |\bgl_|precision |\bmix\(|\bclamp\(|\babs\(alpha|^alpha[ <>=!*]|^a [-+*=]|^a\*=|^c = |^ambient|^diffuse |xform%d|blend%d|map%d|^r%d|^%svarying|^body%|^for \(/.test(s)) return false;   // shader code (model/)
  if (/(%d|%x) (%d|%x)|^show |^partner |^id %s|^storyedits |^jukebox-lengths|^end\n|^-W|^vUv|^vColor|^float |^shop %d$|^spot %d$|^row \d|^shadow %d$/.test(s)) return false;   // lines of data files
  if (/\t|^(on|off)\n$|^COLO/.test(s)) return false;   // lines of data files
  if (/^rules%d$|^%spokemon%d$|^%sfairy$|^%srelearner$|UTC$|NXLINK/.test(s)) return false;   // file names, a date
  return !/^[\w\-]+=|^[a-z]+: /.test(s);   // key=value, log lines
}
// every shown-looking literal of a C source
function texts(file) {
  const tk = tokens(fs.readFileSync(file, 'utf8')), out = [], stack = [];
  for (let i = 0; i < tk.length; i++) {
    const { t, s } = tk[i];
    if (t === '(' || t === '{' || t === '[') stack.push(t === '(' && i ? tk[i - 1].t : '');
    else if (t === ')' || t === '}' || t === ']') stack.pop();
    else if (s !== undefined && (stack.includes('TR') || stack.includes('TRF') || stack.includes('i18n_tr') || stack.includes('i18n_trf') || stack.includes('words') || (!stack.some(f => HIDDEN.has(f)) && looksLikeText(s))) && /\p{L}/u.test(s)) out.push(s);
  }
  return out;
}

// gen.js's data: only the fields the launcher draws
function dataTexts(dir) {
  const out = [], src = fs.readFileSync(path.join(dir, 'launcher_data.c'), 'utf8');
  const lit = '"((?:\\\\.|[^"\\\\])*)"';
  const take = (re, ...groups) => { for (const m of src.matchAll(new RegExp(re, 'gm'))) for (const g of groups) if (m[g]) out.push(unescapeC(m[g])); };
  take(`^    \\{${lit}, ${lit}, ${lit}\\},$`, 2);                                  // an option's label
  take(`^    \\{${lit}, ${lit}, ${lit}, ${lit}, LK_`, 2, 3, 4);                    // a row's label, help, group
  take(`^    \\{${lit}, \\d+, \\d+\\},$`, 1);                                      // a tab
  take(`^    \\.\\w+ = ${lit},$`, 1);                                              // LStrings
  take(`lnc_(?:locked_note|autobackup_label|autobackup_help|switch_label) = ${lit};`, 1);
  for (const m of src.matchAll(/lnc_reasons\[\] = \{(.*)\};/g))
    for (const r of m[1].matchAll(new RegExp(`\\{${lit}, ${lit}\\}`, 'g'))) out.push(unescapeC(r[2]));
  for (const m of src.matchAll(new RegExp(`^    \\{${lit}, ${lit}, ${lit}, ${lit}, ${lit}, ${lit}, ${lit}, ${lit}, ${lit}\\},$`, 'gm')))
    out.push(...[m[2], m[3], m[6], m[7], m[8]].map(unescapeC));                      // a game: name, short, tab lines
  // Customize's heroes and their colour parts (gen.js heroColorHeader: the PC's hero-colors.js, switch.json heroColorLabels)
  const colors = path.join(dir, 'hero-colors-data.h');
  if (fs.existsSync(colors)) {
    const h = fs.readFileSync(colors, 'utf8');
    for (const m of h.matchAll(new RegExp(`^  \\{${lit},${lit},${lit},colo_hero_`, 'gm'))) out.push(unescapeC(m[2]));   // a part
    for (const m of h.matchAll(new RegExp(`^  \\{${lit},${lit},\\d+,colo_hero_`, 'gm'))) out.push(unescapeC(m[2]));    // a hero
  }
  const header = path.join(dir, 'launcher_text.h');
  for (const m of fs.readFileSync(header, 'utf8').matchAll(new RegExp(`^#define T_\\w+ ${lit}$`, 'gm'))) out.push(JSON.parse(`"${m[1]}"`));
  return out;
}

// The texts the port adds inside the games (games/src/host/trtext.h, port patch 155-switch-ingame-language): in
// each file, the literals inside the named calls, tables (`name[] = {...}`) and assignments (`name = ...;`); a name
// "snprintf:x" is an snprintf into x. These files' other strings are logs and protocol lines. The panel files'
// (drawn through host/panelkit.h, which translates every text it draws) are read as the Settings screens' are.
// games/src/host/orrepanel.c's calls that translate what they draw (orre_hints: "A  Select   B  Back", each word)
const ORRE_CALLS = ['orre_text', 'orre_text_width', 'orre_fit', 'orre_wrap', 'orre_header', 'orre_row', 'orre_key', 'orre_hints',
  'orre_hints_at', 'orre_hints_switch', 'orre_dialog', 'orre_toast', 'orre_loading'];
// the in-game screens in the Orre Launcher's look (Settings, Quit, the save list, loading screens): every text they draw
const ORRE_FILES = ['host/orrelook.h', 'host/orrepanel.c', 'host/orresettings.h', 'host/orrequit.h', 'host/orresaves.h', 'host/preload.cpp'];
// a hint line's words, as orre_hints_at draws them ("A  Select   B  Back": Select, Back)
const hintWords = s => /^\S+( \S+)?  \S/.test(s) ? s.split(/   +/).map(p => p.split(/  +/)[1] || '').filter(Boolean) : [s];
const INGAME = [
  ['host/starters.c', ['texts', 'text_add']],                            // Custom Start: the starters' choice
  ['host/player.c', ['HEROES', 'TR', 'TRF']],                            // the hero picker
  ['host/xd/player.c', ['LABELS', 'FROM', 'TR', 'TRF']],
  ['host/partymoves.c', ['labels', 'message', 'warning']],               // the party's Remember Moves page
  ['host/evolutions.c', ['texts']],                                      // the Move Deleter's lines
  ['host/saveanywhere.c', ['texts']],                                    // the pause menu's SETTINGS and QUIT
  ['host/xd/settingsitem.c', ['texts']],
  ['host/coop.c', ['notice', 'names', 'TR', 'TRF']],                     // split-screen co-op's notes
  ['host/xd/coop.c', ['notice', 'LABELS', 'TR', 'TRF']],
  ['host/coopbattle.c', ['GXPC_ExtOverlaySet']],
  ['host/netcoop.c', ['notice', 'TRF', 'why', 'snprintf:live_error']],   // online co-op's notes and refusals
  ['host/online.c', ['TR', 'TRF']],                                      // online battles' notes
  ['host/xd/online.c', ['TR', 'TRF', 'lines']],
  ['host/horizon.c', ['GXPC_ExtOverlaySet']],                            // the HD textures shortcut's note
  ['host/pokemonpacks.c', ['colo_preload_progress']],                    // the loading screens
  ['host/xd/packs.c', ['colo_preload_progress']],
  ['host/xd/cries.c', ['colo_preload_progress']],
  ['ext/sms_gx/src/gx_shader.cpp', ['orre_loading']],
  ['ext/sms_gx/src/gx_ext_overlay.cpp', ORRE_CALLS],                     // the notes over the game, the warp menu
  ['ext/sms_gx/src/gx_warp_menu.cpp', ORRE_CALLS],
  ['ext/sms_gx/src/gx_cheat_menu.cpp', ORRE_CALLS],                      // the cheat menu (its rows: host/cheats.c below)
  ['host/cheathooks.c', ['TRF']],                                        // the warp menu's fallback place name
];
const INGAME_PANELS = ['host/gamecorner.c', 'host/gamecorner_prizes.h', 'host/gamecornerui.h', 'host/exppanel.c', 'host/saveslots.c', 'host/cheats.c'];
// what those files have that is no menu text: move names (the player's language pack has them), counters, log tags
const INGAME_NOT = new Set(['DAZZLING GLEAM', 'POWER-UP PUNCH', 'TM%02u %s', 'ITEM %u', 'TM', 'ball exchange', 'TM item count',
  'ZL', 'ZR', 'quit menu', '%llu / %llu MB']);
function named(file, names) {
  const tk = tokens(fs.readFileSync(file, 'utf8')), out = [], stack = [];
  let assign = null;   // [name, depth] of a `name = ...;` being read
  for (let i = 0; i < tk.length; i++) {
    const { t, s } = tk[i];
    if (t === '(') stack.push(tk[i - 1]?.t === 'snprintf' && tk[i + 1]?.t ? `snprintf:${tk[i + 1].t}` : tk[i - 1]?.t ?? '');
    else if (t === '{' || t === '[') {
      let name = '';
      if (t === '{' && tk[i - 1]?.t === '=') {   // name[...] = {
        let j = i - 2;
        while (tk[j]?.t === ']') { for (let d = 0; j >= 0; j--) { if (tk[j].t === ']') d++; else if (tk[j].t === '[' && !--d) break; } j--; }   // ([] [2])
        name = tk[j]?.t ?? '';
      }
      stack.push(name);
    } else if (t === ')' || t === '}' || t === ']') stack.pop();
    else if (t === ';' && assign && stack.length === assign[1]) assign = null;
    else if (t && names.includes(t) && tk[i + 1]?.t === '=' && tk[i + 2]?.t !== '=' && !assign) assign = [t, stack.length];
    else if (s !== undefined && (assign || stack.some(f => names.includes(f)))) out.push(s.slice(leadControls(s)));
  }
  return out.filter(s => hasWord(s) && !/^[a-z0-9_.\-]+$/.test(s) && !/^Lv\d+$/.test(s));
}
// a game message's leading control codes ({XX}, {XX:YY}) are not part of its key (trtext.h tr_msg)
const leadControls = s => { const m = s.match(/^(\{[0-9A-Fa-f]{2}(:[0-9A-Fa-f]{2})?\})*/); return m ? m[0].length : 0; };
function ingameTexts(tree) {
  const out = [];
  for (const [f, names] of INGAME) if (fs.existsSync(path.join(tree, f)))
    out.push(...named(path.join(tree, f), names).flatMap(names === ORRE_CALLS ? hintWords : t => [t]));
  for (const f of INGAME_PANELS) if (fs.existsSync(path.join(tree, f))) out.push(...texts(path.join(tree, f)));
  for (const f of ORRE_FILES) if (fs.existsSync(path.join(tree, f)))
    out.push(...[...texts(path.join(tree, f)), ...named(path.join(tree, f), [...ORRE_CALLS, 'tag'])].flatMap(hintWords));   // (named: CONTINUE, OVERWRITE, which texts() takes for file magics)
  // the cheat menu's values and groups (host/cheats.c), which look like file magics to texts()
  out.push('OFF', 'HEAL', 'BATTLE', 'ITEMS', 'PARTY', 'FIELD');
  return out.filter(s => !INGAME_NOT.has(s));
}

const walk = d => fs.readdirSync(d, { withFileTypes: true }).flatMap(e => e.isDirectory() ? walk(path.join(d, e.name)) : /\.(c|h)$/.test(e.name) ? [path.join(d, e.name)] : []).sort();

// the shipped shader packs' notes and option labels; their names stay as they are (sd-card/.../shaderpacks/*/pack.txt, docs/shader-packs.md)
function shaderPackTexts() {
  const dir = path.join(SP, 'sd-card', 'switch', 'orre-launcher', 'shaderpacks'), out = [];
  for (const p of fs.readdirSync(dir).filter(n => !/^[._]/.test(n)).sort())
    for (const l of fs.readFileSync(path.join(dir, p, 'pack.txt'), 'utf8').split('\n')) {
      const m = l.match(/^\s*(about|option)\s*=\s*(.*)$/);
      if (m) out.push(m[1] === 'option' ? m[2].split('|')[1].trim() : m[2].trim());
    }
  return out;
}

function collect(dataDirs, tree) {
  const sections = [];
  sections.push(['Launcher: settings', dataDirs.flatMap(dataTexts)]);
  // (model/: converters' own messages reach the screen through the pages; lists of game names are data, not menu text)
  sections.push(['Launcher: pages', walk(path.join(HERE, 'src', 'host'))
    .filter(f => !/(gamenums|netparse|hero-colors|caveats|uilang|launcher\.h$|colo_sha1|i18n|model\/mapbg\.c|gfx\/lgfx\.c)/.test(f)).flatMap(texts)]);   // (mapbg.c: log lines only, lgfx.c: an #error)
  const game = ['host/settings.c', 'host/settingsmenu.c', 'host/quitmenu.c', 'host/arrival.c', 'host/shaderpage.c'].flatMap(f => texts(path.join(tree, f)));
  game.push(...shaderPackTexts());
  // the renderer's value names (the rows' own names and hints are settings.c's)
  for (const f of ['gx_settings.cpp', 'gx_settings_extra.cpp']) {
    const src = fs.readFileSync(path.join(tree, 'ext/sms_gx/src', f), 'utf8');
    for (const m of src.matchAll(/(?:listNames\(\w+, |kNames\[\] = )\{([^}]*)\}/g)) game.push(...[...m[1].matchAll(/"([^"]*)"/g)].map(x => x[1]));
  }
  game.push('Native', 'Desktop', 'Off', 'On', 'Display', 'Graphics', 'Sound', 'Shaders', 'Load');
  sections.push(['In-game Settings and Quit screens', game]);
  sections.push(['In-game texts', ingameTexts(tree)]);
  const seen = new Set();
  return sections.map(([name, list]) => [name, list.filter(s => s && hasWord(s) && !seen.has(s) && seen.add(s))]);
}

const escapeKey = s => s.replace(/\\/g, '\\\\').replace(/\n/g, '\\n').replace(/=>/g, '=\\>').replace(/^#/, '\\#').replace(/^ | $/g, '\\s').replace(/^ | $/g, '\\s');
const keysOf = file => fs.readFileSync(file, 'utf8').split('\n').filter(l => l.trim() && !l.trim().startsWith('#') && l.includes('=>'))
  .map(l => [l.slice(0, l.indexOf('=>')).trim(), l.slice(l.indexOf('=>') + 2).trim()]);

function main() {
  const args = process.argv.slice(2);
  const opt = (name, def) => { const i = args.indexOf(name); return i < 0 ? def : args[i + 1]; };
  const data = opt('--data') ? opt('--data').split(',') : ['colosseum', 'xd'].map(g => path.join(SP, 'games', 'work', g, 'launcher'));
  const sections = collect(data.map(d => path.resolve(d)), path.resolve(opt('--tree', path.join(SP, 'games', 'work', 'colosseum', 'tree'))));
  const all = sections.flatMap(s => s[1]).map(escapeKey);
  if (args.includes('--check')) {
    const have = new Map(keysOf(opt('--check')));
    const missing = all.filter(k => !have.get(k)), unused = [...have.keys()].filter(k => !all.includes(k));
    for (const k of missing) console.log('missing: ' + k);
    for (const k of unused) console.log('no such text: ' + k);
    // (a text drawn twice, a toast or a word put into a line, would be translated again)
    for (const [k, v] of have) if (v && have.get(v) && have.get(v) !== v) console.log(`may be translated twice: ${k} => ${v} => ${have.get(v)}`);
    console.log(`${all.length} texts, ${missing.length} not translated, ${unused.length} lines match none`);
    return;
  }
  const out = ['# Menu language of the Orre Launcher, and the games\' own screens (Settings, Quit, Custom Start) when the game runs in this language.',
    '# Copy this file to a name of your language (de.txt, Deutsch.txt), in this folder, and write each translation after =>.',
    '# Then choose it in the launcher: Settings, Launcher, Menu language. Lines left empty show in English.',
    '# UTF-8. Keep every %s, %d ... as in the English, in the same order (%.0s in place of a %s leaves that word out).',
    '# \\n is a new line, \\s a space at the start or end. Written by switch-port/launcher/i18n-template.js; do not edit this copy.',
    '# The line "# name: ..." below is what the Menu language list shows for your file (write your language\'s own name,',
    '# e.g. Deutsch); without it the list shows the file\'s name.',
    '# name: '];
  for (const [name, list] of sections) out.push('', `# ---- ${name}`, ...list.map(s => `${escapeKey(s)} =>`));
  fs.mkdirSync(path.dirname(OUT), { recursive: true });
  fs.writeFileSync(OUT, out.join('\n') + '\n');
  console.log(`${path.relative(SP, OUT)}: ${all.length} texts (${sections.map(s => `${s[0]} ${s[1].length}`).join(', ')})`);
}
main();
