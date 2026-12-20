#!/usr/bin/env python3
"""The later generations' names in the launcher's languages, for the Switch launcher's Pokédex and Pokémon pages, read
from the player's own Pokémon Ultra Sun / Ultra Moon (or Sun / Moon) ROM: the same ROM the PC launcher makes the 3DS
models from (scripts/3ds2pkx, whose ROM and text readers this uses). Nothing of it is shipped: the files are made on
the player's PC for their SD card.

    python3 switch-port/rom-names.py <ROM .3ds> [--sd <folder holding orre-launcher/, default switch-sd/switch>]

Writes orre-launcher/generations/names/<code>.txt for fr, it, de, es (the menu languages whose letters the launcher's
fonts draw), one line a name the language writes differently from the English, tab-separated:
    <N|M|A|I|T|F> <English> <the language's>
N a Pokémon, M a move, A an ability, I an item, T a nature, F a form's name. The launcher (ui/dexlang.h) shows them in
place of the English for the chosen menu language; the Colosseum language pack's words go first where both have one.
sd-extras.js --names <ROM> runs this too.
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..', 'scripts', '3ds2pkx'))
import rom3ds     # noqa: E402  (the PC launcher's own readers: not changed here)
import usumdata   # noqa: E402

# /a/0/3/<n>: the games' text, one archive a language (3 French, 4 Italian, 5 German, 6 Spanish; 2 English)
LANGUAGES = {'fr': 3, 'it': 4, 'de': 5, 'es': 6}
ENGLISH = 2
# the text files, Ultra Sun / Ultra Moon's numbers (Sun and Moon have five fewer before them: usumdata.TEXT_FILES)
FILES = {'N': 'species', 'A': 'abilities', 'M': 'moves', 'F': 'forms', 'I': 40, 'T': 92}


def text_files(rom, archive, ultra):
    """{section: [lines]} of one language's archive"""
    garc_path = '/a/0/3/%d' % archive
    rom3ds.PLAIN_GARCS.add(garc_path)   # (text archives are plain tables, as /a/0/3/2)
    garc = rom.garc(garc_path)
    numbers = usumdata.TEXT_FILES[ultra]
    out = {}
    for section, which in FILES.items():
        index = numbers[which] if isinstance(which, str) else which - (0 if ultra else 5)
        out[section] = usumdata.decode_text_file(garc.get_entry(index))
    return out


def pairs(english, other):
    """(section, English, the language's) for each line the two write differently. An English name the language writes
    two ways (the form name Normal: Castform's, Deoxys's, Arceus's...) is left out: the English alone can't say which."""
    for section in FILES:
        words = {}
        for at, (en, tr) in enumerate(zip(english[section], other[section])):
            if at == 0 and section in 'NMAI':   # (line 0: no Pokémon, move, ability or item; "None", "Egg": menu words)
                continue
            if en and tr and '\t' not in en + tr and en not in ('???', '-----'):
                words.setdefault(en, set()).add(tr)
        for en, trs in words.items():
            # (a form the language names by its Pokémon alone, Castform's Normal as Formeo, would rename other Normals)
            if section == 'F' and trs & set(other['N']):
                continue
            if len(trs) == 1 and en not in trs:
                yield section, en, next(iter(trs))


def main():
    args = sys.argv[1:]
    if not args or args[0] in ('-h', '--help'):
        sys.exit(__doc__)
    rom_path, sd = args[0], os.path.join(os.getcwd(), 'switch-sd', 'switch')
    if '--sd' in args:
        sd = args[args.index('--sd') + 1]
    rom = rom3ds.Rom3DS(rom_path)
    ultra = usumdata.is_ultra(rom)
    english = text_files(rom, ENGLISH, ultra)
    if len(english['N']) < 800 or english['N'][1] != 'Bulbasaur':
        sys.exit('%s: not an English-readable Pokémon Sun, Moon, Ultra Sun or Ultra Moon ROM' % rom_path)
    out_dir = os.path.join(sd, 'orre-launcher', 'generations', 'names')
    os.makedirs(out_dir, exist_ok=True)
    for code, archive in LANGUAGES.items():
        lines = ['# The Pokémon names in this language, made by switch-port/rom-names.py from your own ROM. Keep it to yourself.']
        count = {}
        for section, en, tr in pairs(english, text_files(rom, archive, ultra)):
            lines.append('%s\t%s\t%s' % (section, en, tr))
            count[section] = count.get(section, 0) + 1
        path = os.path.join(out_dir, code + '.txt')
        with open(path, 'w', encoding='utf-8', newline='\n') as f:
            f.write('\n'.join(lines) + '\n')
        print('rom-names: %s: %s' % (os.path.relpath(path, sd), ', '.join('%s %d' % kv for kv in sorted(count.items()))))


if __name__ == '__main__':
    main()
