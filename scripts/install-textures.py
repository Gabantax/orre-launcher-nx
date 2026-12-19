#!/usr/bin/env python3
"""Download the HD texture pack, check it and unpack it.

Usage: install-textures.py TEXTURES_FOLDER URL SHA256 SIZE PACK_FOLDER [URL SHA256 SIZE ...]
                          [--patch URL SHA256 SIZE]

A pack too big for one release file (XD's) comes in parts: each further URL, SHA256 and SIZE is
another zip, downloaded and checked like the first and unpacked into the same folder. A download
that stops continues from where it was the next time. The pack goes to TEXTURES_FOLDER/PACK_FOLDER,
which is complete once its .release marker (the first zip's SHA-256) exists: an unpack that stops
leaves the marker out, and the launcher sets the pack up again.

--patch: fixed images published after the pack, one zip of the same layout unpacked over it, so a
player who has the pack downloads only them. With the pack already there (its marker names the
first zip) only the patch is fetched; else the pack is set up first. The marker then names the
patch too ("patch": its SHA-256). A patch holds every image changed since its pack was published,
so a newer one replaces it.
"""
try:
    import hashlib, json, os, shutil, sys, time, urllib.error, urllib.request, zipfile
    # What downloading needs beyond those, loaded now so a refused one is told here: HTTPS, and encodings.idna for the
    # host's name. A refused unicodedata otherwise shows only as "LookupError: unknown encoding: idna" once connecting.
    import ssl, encodings.idna
except ImportError as error:
    # On Windows an Application Control policy (Smart App Control, or one an organisation sets) or antivirus can refuse
    # Python's modules (.pyd files) though Python itself starts: "DLL load failed while importing _socket: ...".
    raise SystemExit("Python failed to load %s, which the HD texture download needs (%s). Windows or antivirus "
                     "most likely blocked it: allow the launcher's folder in your antivirus, then try again. Smart App "
                     "Control (Windows Security, App & browser control) blocks the launcher's build tools too, and the "
                     "game built with them, while it is on."
                     % ('its %s module' % error.name if error.name else 'one of its modules', error))

CHUNK = 1 << 20


def say(text):
    print(text, flush=True)


def download(url, part, size, before=0, total=None):
    """Fetch url into part (size bytes). before and total: the bytes of the pack's earlier parts and
    of all its parts, so the progress counts the whole pack."""
    total = total or size
    for attempt in range(1, 6):
        have = os.path.getsize(part) if os.path.exists(part) else 0
        if have >= size: return
        request = urllib.request.Request(url, headers={'User-Agent': 'colosseum-launcher', 'Range': 'bytes=%d-' % have})
        try:
            with urllib.request.urlopen(request, timeout=60) as response:
                if have and response.status != 206: have = 0   # the server sent the whole file
                with open(part, 'ab' if have else 'wb') as out:
                    last = 0
                    while True:
                        data = response.read(CHUNK)
                        if not data: break
                        out.write(data)
                        have += len(data)
                        if time.monotonic() - last > 0.5:
                            last = time.monotonic()
                            say('Texture download: %d/%d bytes' % (before + have, total))
            say('Texture download: %d/%d bytes' % (before + have, total))
            if have >= size: return
        except urllib.error.HTTPError as error:
            if error.code == 416: os.remove(part)   # what is there is not the start of this file
            elif error.code < 500: raise SystemExit('The HD texture download returned HTTP %d.' % error.code)
        except OSError as error:
            say('The HD texture download stopped (%s). Trying again.' % error)
        time.sleep(attempt * 3)
    raise SystemExit('The HD texture download kept stopping. Check your connection and try again: it continues where it stopped.')


def main():
    args = sys.argv[1:]
    patch = None
    if '--patch' in args:
        at = args.index('--patch')
        if len(args) < at + 4: raise SystemExit('install-textures.py: --patch needs its URL, SHA-256 and size.')
        patch = (args[at + 1], args[at + 2], int(args[at + 3]))
        del args[at:at + 4]
    textures, url, sha256, size, folder = args[:5]
    parts = [(url, sha256, int(size))]
    extra = args[5:]
    if len(extra) % 3: raise SystemExit('install-textures.py: each further part needs its URL, SHA-256 and size.')
    parts += [(extra[i], extra[i + 1], int(extra[i + 2])) for i in range(0, len(extra), 3)]
    target = os.path.join(textures, folder)
    try:
        with open(os.path.join(target, '.release')) as marker:
            have = json.load(marker)
    except (OSError, ValueError):
        have = {}
    if patch and have.get('sha256') == sha256:
        parts = []   # the pack is there: only the patch is fetched
    total = sum(p[2] for p in parts + ([patch] if patch else []))
    os.makedirs(textures, exist_ok=True)
    files = [os.path.join(textures, 'pack-%s.zip.part' % p[1][:12]) for p in parts + ([patch] if patch else [])]
    # A stopped download of an earlier pack is never finished once the launcher pins a newer one.
    for name in os.listdir(textures):
        if name.startswith('pack-') and name.endswith('.zip.part') and os.path.join(textures, name) not in files:
            os.remove(os.path.join(textures, name))
    prefix = 'mods/textures/%s/' % folder
    say('Checking HD texture download')
    before = 0
    every = parts + ([patch] if patch else [])
    for (part_url, _, part_size), part in zip(every, files):
        download(part_url, part, part_size, before, total)
        before += part_size
    say('Checking the HD textures')
    for (_, part_sha, _), part in zip(every, files):
        digest = hashlib.sha256()
        with open(part, 'rb') as data:
            for block in iter(lambda: data.read(CHUNK), b''): digest.update(block)
        if digest.hexdigest() != part_sha:
            os.remove(part)
            raise SystemExit('The HD texture download failed its SHA-256 check. Try again.')
    if parts:   # the whole pack: set up afresh
        shutil.rmtree(target, ignore_errors=True)
        os.makedirs(target)
    else:       # the patch over the pack there: the marker names no patch until it is all in, so a stopped
        # unpack fetches the patch again, not the pack
        with open(os.path.join(target, '.release'), 'w') as marker:
            json.dump({'sha256': sha256}, marker)
    packs = [zipfile.ZipFile(part) for part in files]
    names = [(pack, item) for pack in packs for item in pack.infolist() if item.filename.startswith(prefix) and not item.is_dir()]
    if not names: raise SystemExit('The HD texture pack holds no textures.')
    for count, (pack, item) in enumerate(names, 1):
        name = os.path.basename(item.filename)   # the pack is flat: no path leaves the folder
        # written beside and moved into place: a patch's image replaces the pack's whole, never half written
        with pack.open(item) as source, open(os.path.join(target, name + '.part'), 'wb') as out:
            shutil.copyfileobj(source, out, CHUNK)
        os.replace(os.path.join(target, name + '.part'), os.path.join(target, name))
        if count % 100 == 0 or count == len(names):
            say('Installing HD textures: %d/%d' % (count, len(names)))
    for pack in packs: pack.close()
    with open(os.path.join(target, '.release'), 'w') as marker:
        json.dump({'sha256': sha256, **({'patch': patch[1]} if patch else {})}, marker)
    for part in files: os.remove(part)
    say(('Installed %d textures' if parts else 'Installed %d fixed textures') % len(names))


main()
