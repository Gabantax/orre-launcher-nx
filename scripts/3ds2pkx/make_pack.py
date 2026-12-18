"""A Pokémon pack (models/N/ folders for the launcher) directly from a decrypted 3DS Gen 7 ROM.

usage: make_pack.py [--by-number] [--keep] ROM_3DS OUT_DIR PACK_NAME NUMBER...

Each National Pokédex NUMBER becomes a folder (named after the Pokémon, or with --by-number its
number, as the launcher keeps them) with:
  pokemon.json       Stats, types, abilities, level-up moves, TM moves and evolutions
  model.pkx          3DS battle model converted to GameCube PKX (convert.py)
  model-shiny.pkx    Shiny battle model (reusing geometry/skeleton/animations)
  body.png, body-shiny.png, face.png, face-shiny.png   Menu pictures drawn from the models (portrait.py),
                     or the 3DS's own 2D portraits from /a/2/4/4 where they can't be
  cry.wav            Cry from /a/0/7/3 (cries.py)
  forms/NAME/        Each of its other models, as the 3DS has them: its female one, Megas, Primal Reversion, Zen Mode,
                     Blade Forme, every Vivillon pattern (model.pkx, model-shiny.pkx and the four pictures), and
                     forms/forms.json listing them ([{folder, name, form, female}])
  model-form1.pkx, model-form1-shiny.pkx   The form it changes into in battle (BATTLE_FORMS), which the game shows
  models-version.txt Converter version stamp (remade.json)

A NUMBER below 494 (a Pokémon the game has a model of already) gets only its forms/, unless --whole=N,N,... names it: the
player chose the 3DS games' models for it too (the launcher's Pokémon models), so it gets everything above.
"""
import json
import os
import sys
import traceback

import convert
import cries
import poses
import rom3ds
import usumdata

HERE = os.path.dirname(os.path.abspath(__file__))

CREDITS = (
    "StarsMmd: the models are written by his Blender-Addon-Gamecube-Models (GPL-3.0). "
    "gdkchan: the 3DS GFModel/GFMotion/PICA200 format reference from SPICA."
)
COLOSSEUM_MOVES = 354
COLOSSEUM_ABILITIES = 76
BASES = {
    'Grass': ['Treecko', 'Grovyle', 'Sceptile'],
    'Fire': ['Torchic', 'Combusken', 'Blaziken'],
    'Water': ['Mudkip', 'Marshtomp', 'Swampert'],
    'Normal': ['Zigzagoon', 'Linoone', 'Linoone'],
    'Electric': ['Electrike', 'Manectric', 'Manectric'],
    'Bug': ['Wurmple', 'Silcoon', 'Beautifly'],
    'Flying': ['Taillow', 'Swellow', 'Swellow'],
    'Psychic': ['Ralts', 'Kirlia', 'Gardevoir'],
    'Rock': ['Aron', 'Lairon', 'Aggron'],
    'Ground': ['Trapinch', 'Vibrava', 'Flygon'],
    'Ghost': ['Shuppet', 'Banette', 'Banette'],
    'Ice': ['Snorunt', 'Glalie', 'Glalie'],
    'Dragon': ['Bagon', 'Shelgon', 'Salamence'],
    'Dark': ['Poochyena', 'Mightyena', 'Mightyena'],
    'Steel': ['Beldum', 'Metang', 'Metagross'],
    'Poison': ['Gulpin', 'Swalot', 'Swalot'],
    'Fighting': ['Makuhita', 'Hariyama', 'Hariyama'],
    'Fairy': ['Ralts', 'Kirlia', 'Gardevoir'],
}

FIRST_3DS = 494   # below, the disc's or Battle Revolution's model is the base one; only the forms come from the 3DS
FORMS = 'forms'
FORM_FILES = ('model.pkx', 'model-shiny.pkx', 'body.png', 'body-shiny.png', 'face.png', 'face-shiny.png')
# The form each changes into in battle, which the game swaps its model to (a pack's model-form1.pkx): Darmanitan's Zen
# Mode, Meloetta's Pirouette Forme and Aegislash's Blade Forme; generation 7's Ash-Greninja (Battle Bond), Zygarde's
# Complete Forme (Power Construct), Wishiwashi's School Form and Mimikyu's Busted Form (the game's host/gen7_abilities.inc)
BATTLE_FORMS = {555: 1, 648: 1, 681: 1, 658: 2, 718: 4, 746: 1, 778: 1}
# The form whose model is the base one where it isn't the 3DS's form 0, with form 0 as its battle form: Minior, whose
# species row is its Core (Red Core, form 7) and whose Shields Down shows its Meteor Form (form 0) above half its HP
BASE_FORMS = {774: 7}
# Generation 7's Pokémon (and their forms) draw the materials whose colour their shaders make from constant colours
# from those shaders' result (convert._bake_plan): Lunala's wings, Necrozma's armour, Incineroar's fire belt...
# Earlier generations' models are as they were.
BAKED_FROM = 722
# Forms the games' text names no better than 'One form' or the Pokémon's own name: Unown's letters, Arceus's types,
# Genesect's drives (forms 1 on, in the games' order)
FORM_NAMES = {
    201: ['B', 'C', 'D', 'E', 'F', 'G', 'H', 'I', 'J', 'K', 'L', 'M', 'N', 'O', 'P', 'Q', 'R', 'S', 'T', 'U', 'V', 'W', 'X',
          'Y', 'Z', 'Exclamation Mark', 'Question Mark'],
    493: ['Fighting', 'Flying', 'Poison', 'Ground', 'Rock', 'Bug', 'Ghost', 'Steel', 'Fire', 'Water', 'Grass', 'Electric',
          'Psychic', 'Ice', 'Dragon', 'Dark', 'Fairy'],
    649: ['Douse Drive', 'Shock Drive', 'Burn Drive', 'Chill Drive'],
}
REMADE = json.load(open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'remade.json'), encoding='utf-8'))
STAMP = 'models-version.txt'
here = {}


def outdated(folder, n):
    try:
        made_by = int(open(os.path.join(folder, STAMP)).read().strip())
    except (OSError, ValueError):
        made_by = 1
    return any(int(version) > made_by and n in numbers for version, numbers in REMADE['remade'].items())


def slug(text):
    out = ''.join(c if c.isalnum() and c.isascii() else '-' for c in text.lower().replace('%', ''))
    return '-'.join(part for part in out.split('-') if part)[:40]


def write(path, blob):
    with open(path + '.part', 'wb') as f:
        f.write(blob)
    os.replace(path + '.part', path)


def make_forms(n, folder, lines):
    """Every other model of the Pokémon (rom3ds.variations) into forms/, each in a folder named after it."""
    rom, game, base = here['rom'], here['game'], here['folders'][n]
    stale, listing, used, voice = outdated(folder, n), [], {slug(game.species(n)['name']), FORMS}, {}
    for form, female, _asset in rom.variations(n):
        own = FORM_NAMES.get(n, [])
        name = 'Female' if female else own[form - 1] if form <= len(own) else game.form_name(n, form) or 'Form %d' % form
        key = 'female' if female else slug(name) or 'form-%d' % form
        if key in used:   # Genesect's drives are all named Genesect; Zygarde has two 10% Formes
            key = '%s-%d' % (key, form)
        used.add(key)
        entry = {'folder': key, 'name': name, 'form': form, 'female': female,
                 'kind': 'female' if female else 'battle' if BATTLE_FORMS.get(n) == form
                 else 'mega' if name.startswith(('Mega ', 'Primal')) else 'form'}
        mega = entry['kind'] == 'mega'   # both Mega Evolution and Primal Reversion have a reveal
        info = None if female else game.form_info(n, form)
        if n == 493 and not female:   # Arceus's type is its plate's, so its forms share its personal data
            info = {'types': [name]}
        if info:
            entry.update(info)
        listing.append(entry)
        sub = os.path.join(folder, FORMS, key)
        battle = not female and BATTLE_FORMS.get(n) == form
        # its own cry, where the ROM has one for the form (Shaymin's Sky Forme): else it cries as its species does
        if not female and (stale or not here['keep'] or not os.path.exists(os.path.join(sub, 'cry.wav'))):
            if 'label' not in voice:
                voice['label'] = cries.cry_label(rom, here['cry_map'], n)
            # Most Mega cries use M (PV006_M01 and M02 for Charizard X and Y). Rayquaza and
            # the two Primal forms use F like other forms (e.g. Primal Groudon's PV383_F01).
            entry_id = cries.form_cry_entry(here['cry_map'], voice['label'], form, mega)
            if entry_id is not None:
                wav_bytes, seconds = cries.cry_wav(rom.garc('/a/0/7/3').get_entry(entry_id, decomp=False))
                os.makedirs(sub, exist_ok=True)
                write(os.path.join(sub, 'cry.wav'), wav_bytes)
                lines.append('  %s/%s/cry.wav: %.2f s' % (FORMS, key, seconds))
        tops = [os.path.join(folder, 'model-form1.pkx'), os.path.join(folder, 'model-form1-shiny.pkx')] if battle else []
        if here['keep'] and not stale and all(os.path.exists(p) for p in [os.path.join(sub, f) for f in FORM_FILES] + tops):
            continue
        os.makedirs(sub, exist_ok=True)
        drawn = {}
        first, second = convert.convert_pair(rom.read_pokemon_slot(n, form, female), '%s_%s' % (base, key)[:30],
                                             '%s_%s_rare' % (base, key)[:30], log=lambda *a: None, portraits=drawn,
                                             bake=n >= BAKED_FROM, mega=mega,
                                             posed=poses.FORMS.get((n, form), (None, None)))
        normal, shiny = drawn.get('normal') or {}, drawn.get('shiny') or {}
        for fname, blob in zip(FORM_FILES, (first, second, normal.get('body'), shiny.get('body'), normal.get('face'), shiny.get('face'))):
            if blob:
                write(os.path.join(sub, fname), blob)
        for path, blob in zip(tops, (first, second)):
            write(path, blob)
        lines.append('  %s/%s: %s, %d bytes%s' % (FORMS, key, name, len(first), ' (its battle form)' if battle else ''))
    if listing:
        os.makedirs(os.path.join(folder, FORMS), exist_ok=True)
        with open(os.path.join(folder, FORMS, 'forms.json'), 'w', encoding='utf-8') as f:
            json.dump(listing, f, indent=2, ensure_ascii=False)
        drop_unlisted(os.path.join(folder, FORMS), {entry['folder'] for entry in listing})


def drop_unlisted(forms, listed):
    """Removes form folders the listing no longer has: ones an older converter named otherwise (a Sun or Moon ROM's
    forms were named after other text, the folder too). Only a folder holding nothing but this converter's files."""
    ours = set(FORM_FILES) | {'cry.wav'}
    for key in os.listdir(forms):
        sub = os.path.join(forms, key)
        if key in listed or not os.path.isdir(sub) or os.path.islink(sub):
            continue
        files = os.listdir(sub)
        if any((name[:-5] if name.endswith('.part') else name) not in ours or not os.path.isfile(os.path.join(sub, name)) for name in files):
            continue
        for name in files:
            os.remove(os.path.join(sub, name))
        os.rmdir(sub)


def pokemon_json(game, number, folders):
    s = game.species(number)
    # Stand-in types for standalone pack.json (Fairy falls back to Psychic for base Colosseum)
    types = ['Psychic' if t == 'Fairy' else t for t in s['types']]
    types = list(dict.fromkeys(types)) or ['Normal']
    base = BASES.get(s['types'][0], BASES['Normal'])[game.stage_of(number) - 1]
    gender = s['gender']
    spec = {
        'base': base,
        'name': s['name'][:10],
        'description': 'From Pokémon Ultra Sun / Ultra Moon, National Pokédex #%d.' % number,
        'types': types,
        'stats': s['stats'],
        'evYield': s['evYield'],
        'catchRate': s['catchRate'],
        'baseExp': s['baseExp'],
        'baseFriendship': s['baseFriendship'],
        'growthRate': s['growthRate'],
        'gender': 'genderless' if gender == 255 else 100 if gender == 254 else 0 if gender == 0 else round((gender + 1) / 2.56, 1),
        'height': s['height'],
        'weight': s['weight'],
        'moves': [[lvl, mid] for lvl, mid in s['moves'] if mid <= COLOSSEUM_MOVES][:20] or [[1, 33]],
        'tmMoves': sorted({mid for mid in s['tms'] if mid <= COLOSSEUM_MOVES}),
    }
    abilities = [a for a in s['abilities'] if 0 < a <= COLOSSEUM_ABILITIES]
    if abilities:
        spec['abilities'] = abilities[:2]
    evolutions = []
    for method, param, into, _form, level in s['evolutions']:
        target = folders.get(into, into if into <= 386 else None)
        if target is None:
            continue
        if method == 4 and level:
            evolutions.append({'into': target, 'level': level})
        elif method in (1, 2, 3):
            evolutions.append({'into': target, 'friendship': True})
        elif method == 5:
            evolutions.append({'into': target, 'trade': True})
    if evolutions:
        spec['evolutions'] = evolutions[:5]
    return spec


def start(setup, separate=False):
    rom_path, out, by_number, keep, numbers, cry_map, pokepic_index, whole = setup
    rom = rom3ds.Rom3DS(rom_path)
    game = usumdata.USUMData(rom)
    game._pokepic_index = pokepic_index
    folders = {n: str(n) if by_number else game.species(n)['name'].lower().replace(' ', '-') for n in numbers}
    here.update(rom=rom, game=game, out=out, keep=keep, folders=folders, cry_map=cry_map, whole=whole, separate=separate)


def make_one(n):
    rom, game, folders = here['rom'], here['game'], here['folders']
    folder = os.path.join(here['out'], folders[n])
    os.makedirs(folder, exist_ok=True)
    if n < FIRST_3DS and n not in here['whole']:
        lines = ['#%d %s: its forms' % (n, game.species(n)['name'])]
        make_forms(n, folder, lines)
        with open(os.path.join(folder, STAMP), 'w', encoding='utf-8') as f:
            f.write('%d\n' % REMADE['version'])
        return lines
    spec = pokemon_json(game, n, folders)
    with open(os.path.join(folder, 'pokemon.json'), 'w', encoding='utf-8') as f:
        json.dump(spec, f, indent=2, ensure_ascii=False)
    lines = ['#%d %s: base %s' % (n, spec['name'], spec['base'])]

    # Menu pictures: drawn from the models when they are made (below), else the 3DS's own 2D portraits (/a/2/4/4)
    icons = ('body.png', 'body-shiny.png', 'face.png', 'face-shiny.png')
    need_icons = not (here['keep'] and all(os.path.exists(os.path.join(folder, f)) for f in icons)) or outdated(folder, n)

    # Read 3DS model slot once (needed for both Gen 6 cry dev-ID lookup and 3D model conversion)
    slot_data = None
    cry_path = os.path.join(folder, 'cry.wav')
    stale = outdated(folder, n)
    need_cry = not (here['keep'] and os.path.exists(cry_path) and not stale)
    model_path = os.path.join(folder, 'model.pkx')
    shiny_path = os.path.join(folder, 'model-shiny.pkx')
    need_normal = not (here['keep'] and os.path.exists(model_path) and not stale) or need_icons
    need_shiny = not (here['keep'] and os.path.exists(shiny_path) and not stale) or need_icons

    if need_normal or need_shiny or (need_cry and n > 649):
        slot_data = rom.read_pokemon_slot(n, BASE_FORMS.get(n, 0))

    if need_cry:
        cwar_entry = cries.cry_entry_for_species(rom, here['cry_map'], n, slot_data)
        if cwar_entry is not None:
            cwar_data = rom.garc('/a/0/7/3').get_entry(cwar_entry, decomp=False)
            wav_bytes, seconds = cries.cry_wav(cwar_data)
            with open(cry_path + '.part', 'wb') as f:
                f.write(wav_bytes)
            os.replace(cry_path + '.part', cry_path)
            lines.append('  cry.wav: %.2f s' % seconds)
        else:
            lines.append('  cry.wav: none found in the ROM, so a Colosseum Pokémon stands in')

    quiet = lambda *a: None
    made = []
    drawn = {}
    if need_normal and need_shiny and not here.get('separate'):
        first, second = convert.convert_pair(slot_data, folders[n], folders[n] + '_rare', log=quiet, portraits=drawn,
                                             bake=n >= BAKED_FROM, posed=poses.PICTURES.get(n, (None, None)))
        made = [(model_path, first), (shiny_path, second)]
    else:
        # After a worker crash, avoid keeping both builds' geometry and drawing portraits.
        # The ROM supplies the menu pictures below.
        if need_normal:
            made.append((model_path, convert.convert(slot_data, folders[n], shiny=False, log=quiet, bake=n >= BAKED_FROM)))
        if need_shiny:
            made.append((shiny_path, convert.convert(slot_data, folders[n] + '_rare', shiny=True, log=quiet, bake=n >= BAKED_FROM)))

    if need_icons:
        normal, shiny = drawn.get('normal') or {}, drawn.get('shiny') or {}
        pictures = [normal.get('body'), shiny.get('body'), normal.get('face'), shiny.get('face')]
        if not all(pictures):
            own = game.icon_pngs(n)
            lines.append('  pictures: the 3DS\'s own, as the model couldn\'t be drawn')
            pictures = list(own)
        for fname, blob in zip(icons, pictures):
            if blob:
                p = os.path.join(folder, fname)
                with open(p + '.part', 'wb') as f:
                    f.write(blob)
                os.replace(p + '.part', p)

    for path, pkx in made:
        with open(path + '.part', 'wb') as f:
            f.write(pkx)
        os.replace(path + '.part', path)
        lines.append('  %s: %d bytes' % (os.path.basename(path), len(pkx)))

    if n in BASE_FORMS and (need_normal or need_shiny):   # (its form 0, as its battle form)
        first, second = convert.convert_pair(rom.read_pokemon_slot(n, 0), folders[n] + '_f0', folders[n] + '_f0_rare', log=quiet,
                                             bake=n >= BAKED_FROM)
        for name, pkx in (('model-form1.pkx', first), ('model-form1-shiny.pkx', second)):
            write(os.path.join(folder, name), pkx)
            lines.append('  %s: %d bytes (its battle form, the 3DS\'s form 0)' % (name, len(pkx)))

    make_forms(n, folder, lines)
    with open(os.path.join(folder, STAMP), 'w', encoding='utf-8') as f:
        f.write('%d\n' % REMADE['version'])
    return lines


def make_serial(setup, numbers):
    """Keep even the last attempt in a child. A Windows access violation at 467/468 used to
    kill the parent before it could say which Pokémon failed or try a different conversion."""
    from concurrent.futures import ProcessPoolExecutor
    from concurrent.futures.process import BrokenProcessPool

    pending = iter(numbers)
    while True:
        with ProcessPoolExecutor(1, initializer=start, initargs=(setup,)) as pool:
            for n in pending:
                try:
                    result = pool.submit(make_or_say, n).result()
                except BrokenProcessPool:
                    break
                yield result
            else:
                return
        print('#%d: the model worker stopped. Retrying separately with the ROM’s menu pictures.' % n, flush=True)
        with ProcessPoolExecutor(1, initializer=start, initargs=(setup, True)) as retry:
            try:
                result = retry.submit(make_or_say, n).result()
            except BrokenProcessPool:
                result = n, False, ['#%d: the model worker stopped again, even making this Pokémon alone.' % n]
        yield result


def main():
    args = sys.argv[1:]
    by_number = '--by-number' in args
    keep = '--keep' in args or bool(os.environ.get('KEEP_MODELS'))
    # the Pokémon below 494 to make whole, not only their forms (see above)
    whole = {int(n) for a in args if a.startswith('--whole=') for n in a[len('--whole='):].split(',') if n.strip()}
    args = [a for a in args if a not in ('--by-number', '--keep') and not a.startswith('--whole=')]
    rom_path, out, pack_name, numbers = args[0], args[1], args[2], [int(n) for n in args[3:]]
    os.makedirs(out, exist_ok=True)
    with open(os.path.join(out, 'pack.json'), 'w', encoding='utf-8') as f:
        json.dump({'name': pack_name, 'author': '3ds2pkx, from Pokémon Ultra Sun / Ultra Moon',
                   'credits': CREDITS}, f, indent=2, ensure_ascii=False)

    # Precompute cry map once in parent so workers skip scanning /a/0/7/3.
    # Pokepic index (/a/2/4/4) stays lazy: portrait.py draws icons itself and only falls back on error.
    with rom3ds.Rom3DS(rom_path) as rom:
        # Sun and Moon stop at #802: #803 to #807 came in Ultra Sun and Ultra Moon (player report Dec 7, a Sun ROM)
        last = len(rom.model_index()[0])
        missing = [n for n in numbers if n > last]
        if missing:
            print('This ROM has no models past #%d, so #%s keep their stand-ins (Ultra Sun and Ultra Moon have them)'
                  % (last, ', #'.join(map(str, missing))), flush=True)
            numbers = [n for n in numbers if n <= last]
        cry_map = cries.build_cry_map(rom)
        weights = {
            n: len(rom.variations(n)) + (1 if (n >= FIRST_3DS or n in whole) else 0) + (1 if n in BASE_FORMS else 0)
            for n in numbers
        }
    pokepic_index = None

    # (the launcher sets USUM2PKX_JOBS by the memory free: each worker holds a model or two of its own)
    count = int(os.environ.get('USUM2PKX_JOBS') or 0) or min(16, os.cpu_count() or 1)
    if not numbers:
        return
    count = max(1, min(count, len(numbers)))
    setup = (rom_path, out, by_number, keep, numbers, cry_map, pokepic_index, whole)
    # Heavy multi-form Pokémon first, so the workers stay balanced to the end
    left = sorted(numbers, key=lambda n: -weights.get(n, 1))
    done, errors, damage = [0], {}, {}

    def finished(n, ok, lines, damaged=()):
        if ok:
            done[0] += 1
            print('\n'.join(lines + ['Made %d of %d Pokémon' % (done[0], len(numbers))]), flush=True)   # the launcher's progress
        else:
            errors[n] = lines
            damage[n] = list(damaged)

    # A Pokémon that fails is made again, with half the workers, then alone: a run of hundreds stopped at the first one,
    # and a computer short of memory for so many workers failed one in a different way each time (a MemoryError, then
    # Python's own "Executing a cache", "'cell' and 'float'", player report Dec 6)
    while left:
        errors = {}
        if count == 1:
            for result in make_serial(setup, left):
                finished(*result)
        else:
            from concurrent.futures import ProcessPoolExecutor, as_completed
            from concurrent.futures.process import BrokenProcessPool
            with ProcessPoolExecutor(count, initializer=start, initargs=(setup,)) as pool:
                futures = {}
                for n in left:
                    try:
                        futures[pool.submit(make_or_say, n)] = n
                    except BrokenProcessPool:  # a worker died before every job was queued
                        errors[n] = ['#%d: the model worker stopped' % n]
                for fut in as_completed(futures):
                    try:
                        finished(*fut.result())
                    except Exception as error:   # noqa: BLE001 (a worker that died: BrokenProcessPool, and the rest after it)
                        errors[futures[fut]] = ['#%d: %s: %s' % (futures[fut], type(error).__name__, error)]
        failed = [n for n in left if n in errors]
        if failed and count > 1:
            print('%d Pokémon weren\'t made with %d at once; making them again with %d' % (len(failed), count, max(1, count // 2)), flush=True)
        elif failed:
            for n in failed:
                print('\n'.join(errors[n]), flush=True)
            raise SystemExit(failure_summary(failed, damage))
        left, count = failed, max(1, count // 2)


def gigabytes(offset):
    return '%.2f GB' % (offset / 1e9)


def damaged_parts(n):
    """The damaged byte ranges of the ROM file (rom3ds.damaged) among what Pokémon n and its forms are made from."""
    rom = here['rom']
    forms = [(BASE_FORMS.get(n, 0), False)] + [(form, female) for form, female, _ in rom.variations(n)]
    return rom3ds.merge_ranges(r for form, female in forms for r in rom.pokemon_damaged(n, form, female))


def numbers_listed(numbers, most=4):
    """The Pokémon numbers as runs, a few at most: "#558 to #600, #602, #610 to #655", or "..., and 3 more" (a run of
    a hundred listed one by one pushed the reason out of the launcher's message, player report a7ca1a3c)."""
    runs = []
    for n in sorted(set(numbers)):
        if runs and n == runs[-1][1] + 1:
            runs[-1][1] = n
        else:
            runs.append([n, n])
    said = ['#%d' % a if a == b else '#%d to #%d' % (a, b) for a, b in runs]
    if len(said) > most:
        rest = sum(b - a + 1 for a, b in runs[most - 1:])
        said = said[:most - 1] + ['and %d more' % rest]
    return ', '.join(said)


def failure_summary(failed, damage):
    """What the run ends with when Pokémon couldn't be made: a damaged ROM file says so, and what to do, first (the
    launcher shows the start of this line; each Pokémon's own line is above it in the activity log)."""
    listed = numbers_listed(failed)
    ranges = [r for n in failed for r in damage.get(n, [])]
    if not ranges:
        return '%d Pokémon couldn\'t be made (%s); the others were. Please report it.' % (len(failed), listed)
    hurt = [n for n in failed if damage.get(n)]
    where = 'from %s to %s into the file' % (gigabytes(min(r[0] for r in ranges)), gigabytes(max(r[1] for r in ranges)))
    rest = '' if len(hurt) == len(failed) else ' The rest failed for another reason: please report it.'
    return ('%d Pokémon couldn\'t be made (%s): your 3DS ROM file is damaged where %s models are, %s. Decrypt your '
            'cartridge\'s ROM again, choose the new file under Settings → Later generations, and make them again.%s '
            'Its data there doesn\'t match the checksums the ROM itself holds, as when a ROM wasn\'t decrypted or '
            'copied completely.' % (len(failed), listed, 'their' if not rest else '%d of their' % len(hurt), where, rest))


def make_or_say(n):
    """make_one, or where this Pokémon can't be made, a line that says why (n, made, its lines, the damaged parts of the
    ROM file it's made from): a damaged ROM file, or the error and the line of these scripts it came from."""
    try:
        lines = make_one(n)
        # made, but partly from a damaged part of the file (player report 9328a928: Dwebble's shiny textures and motions)
        try:
            damaged = damaged_parts(n)
        except Exception:   # noqa: BLE001 (the check is only for a better message)
            damaged = []
        if damaged:
            lines.append('  but your 3DS ROM file is damaged where some of it is kept (%s), so it may look wrong until '
                         'it is made again from a good copy' % ', '.join('bytes 0x%x to 0x%x' % r for r in damaged))
        return n, True, lines
    except Exception as error:   # noqa: BLE001 (any converter error is one Pokémon's)
        try:
            damaged = damaged_parts(n)
        except Exception:   # noqa: BLE001 (the check is only for a better message)
            damaged = []
        if damaged:
            return n, False, ['#%d: couldn\'t be made: your 3DS ROM file is damaged where it\'s kept (%s)'
                              % (n, ', '.join('bytes 0x%x to 0x%x' % r for r in damaged))], damaged
        ours = [frame for frame in traceback.extract_tb(error.__traceback__)[1:] if os.path.dirname(os.path.abspath(frame.filename)) == HERE]
        at = ' (%s line %d)' % (os.path.basename(ours[-1].filename), ours[-1].lineno) if ours else ''
        return n, False, ['#%d: couldn\'t be made: %s: %s%s' % (n, type(error).__name__, error, at)], []


if __name__ == '__main__':
    main()
