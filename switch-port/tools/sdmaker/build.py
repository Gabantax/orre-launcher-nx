#!/usr/bin/env python3
"""Builds the Orre SD Maker for Windows and Linux: work/sdmaker/dist/Orre-SD-Maker-{windows.zip,linux.tar.gz}.

usage: tools/sdmaker/build.py [windows] [linux]     (both when none is named; needs podman and ./setup.sh fetch)

Each package holds everything it runs, so a player installs nothing: Electron (the window, and Node for sd-extras.js), a
standalone Python (the port's and the launcher's scripts), texpak, and those scripts themselves. No game data is in it, and
not the model tools' GPL add-on nor the texture packs: the program downloads those on the player's PC, as the launcher does.
"""
import hashlib, json, os, re, shutil, stat, subprocess, sys, tarfile, urllib.request, zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
PORT = os.path.dirname(os.path.dirname(HERE))
REPO = os.path.dirname(PORT)
WORK = os.path.join(PORT, 'work', 'sdmaker')
LAUNCHER = os.path.join(PORT, 'work', 'launcher-src', 'src')   # (at the game's pin, as sd-extras.js takes it)
GAME = os.path.join(PORT, 'work', 'pokemon-colosseum')
ENCODERS = os.path.join(PORT, 'work', 'deps', 'bc7enc_rdo')
STB = os.path.join(GAME, 'ext', 'sms_gx', 'src', 'third_party')

ELECTRON = 'https://github.com/electron/electron/releases/download/v45.8.2/electron-v45.8.2-'
PYTHON = 'https://github.com/astral-sh/python-build-standalone/releases/download/20261215/cpython-3.13.18%2B20261215-x86_64-'
SYSTEMS = {
    'windows': {
        'electron': (ELECTRON + 'win32-x64.zip', '995589212d0daceb6e37e828dcc565765c343aba9bf2b7acbc4f912c8b1be3b3'),
        'python': (PYTHON + 'pc-windows-msvc-install_only_stripped.tar.gz', '8eeb270d51cc9cd544cb6c314719f170b251859b61016ec7915494d016ef5932'),
    },
    'linux': {
        'electron': (ELECTRON + 'linux-x64.zip', 'fac4e412c83c71d4fe78c098aba46486db84e76e7511bce28dfe914ee2c737a3'),
        'python': (PYTHON + 'unknown-linux-gnu-install_only_stripped.tar.gz', 'ff74eb4cbfedf13968cb04545b4626bbcd1c05bf976f7dbaa625cb5143ef44b7'),
    },
}
IMAGE = 'localhost/orre-sdmaker-build'
CONTAINERFILE = '''FROM docker.io/library/ubuntu:24.04
RUN apt-get update && apt-get install -y --no-install-recommends g++ g++-mingw-w64-x86-64-posix && rm -rf /var/lib/apt/lists/*
'''
# Python's parts none of the scripts use
PYTHON_LEFT_OUT = re.compile(r'/(test|idlelib|tkinter|turtledemo|ensurepip|site-packages|lib2to3|include|share|tcl|tcl8|tcl8\.6|tk8\.6|itcl[\d.]*|thread[\d.]*|pkgconfig)(/|$)|/(lib)?(tcl|tk)\d[^/]*$|/_tkinter\.')


def say(text): print('sdmaker: ' + text, flush=True)


def fetch(url, digest):
    out = os.path.join(WORK, 'downloads', os.path.basename(url).replace('%2B', '+'))
    def right():
        h = hashlib.sha256()
        with open(out, 'rb') as f:
            for block in iter(lambda: f.read(1 << 20), b''): h.update(block)
        return h.hexdigest() == digest
    if os.path.exists(out) and right(): return out
    os.makedirs(os.path.dirname(out), exist_ok=True)
    say('downloading ' + url)
    with urllib.request.urlopen(url, timeout=60) as r, open(out, 'wb') as f: shutil.copyfileobj(r, f, 1 << 20)
    if not right(): os.remove(out); raise SystemExit('%s is not the pinned file' % url)
    return out


def host(args, **more):   # podman lives on the host when this runs in the editor's flatpak
    if not shutil.which(args[0]) and shutil.which('flatpak-spawn'): args = ['flatpak-spawn', '--host', '--directory=/'] + args
    return subprocess.run(args, check=True, **more)


def programs():
    """texpak for both systems and Linux's start program, all without libraries of their own"""
    out = os.path.join(WORK, 'programs')
    os.makedirs(out, exist_ok=True)
    try: host(['podman', 'image', 'exists', IMAGE])
    except subprocess.CalledProcessError: host(['podman', 'build', '-t', IMAGE, '-'], input=CONTAINERFILE.encode())
    sources = '/texpak/texpak.cpp /bc7/bc7enc.cpp /bc7/rgbcx.cpp -I/stb -I/bc7 -O2 -std=c++17 -static -s'
    host(['podman', 'run', '--rm', '--security-opt', 'label=disable', '-v', PORT + '/tools/texpak:/texpak:ro', '-v', ENCODERS + ':/bc7:ro',
          '-v', STB + ':/stb:ro', '-v', HERE + ':/here:ro', '-v', out + ':/out', IMAGE, 'sh', '-ec',
          'g++ -pthread %s -o /out/texpak & a=$!; x86_64-w64-mingw32-g++-posix -D__USE_MINGW_ANSI_STDIO=1 %s -o /out/texpak.exe & b=$!; '
          'gcc -O2 -Wall -static -no-pie -s /here/start.c -o /out/start; wait $a; wait $b' % (sources, sources)])
    return out


def launcher_files(first):
    """`first` and every file they require, in the launcher's src/"""
    seen, left = set(), list(first)
    while left:
        name = left.pop()
        if name in seen: continue
        seen.add(name)
        if not name.endswith('.js'): continue
        with open(os.path.join(LAUNCHER, name), encoding='utf-8') as f: text = f.read()
        for want in re.findall(r"require\('\./([^']+)'\)", text):
            want = want if want.endswith(('.js', '.json')) else want + '.js'
            if not want.startswith('generations/'): left.append(want)
    return sorted(seen)


def engine(to):
    """The port's and the launcher's own scripts, laid out as in the repository"""
    src = os.path.join(to, 'src')
    os.makedirs(src)
    names = launcher_files(['generations.js', 'pokemon-packs.js', 'language-packs.js', 'games.js', 'mechanics.js', 'story-edits.js', 'usum-rom.js',
                            'texture-pack.json', 'xd-texture-pack.json'])
    for name in names: shutil.copy2(os.path.join(LAUNCHER, name), src)
    shutil.copytree(os.path.join(LAUNCHER, 'generations'), os.path.join(src, 'generations'))
    # (the packs as the launcher here pins them: the game's pin may name an older one)
    for name in ('texture-pack.json', 'xd-texture-pack.json'): shutil.copy2(os.path.join(REPO, 'src', name), src)
    shutil.copytree(os.path.join(REPO, 'scripts', '3ds2pkx'), os.path.join(to, 'scripts', '3ds2pkx'), ignore=shutil.ignore_patterns('__pycache__'))
    shutil.copy2(os.path.join(REPO, 'scripts', 'install-textures.py'), os.path.join(to, 'scripts'))
    port = os.path.join(to, 'switch-port')
    os.makedirs(os.path.join(port, 'lib'))
    os.makedirs(os.path.join(port, 'tools', 'pkxstrip'))
    shutil.copy2(os.path.join(PORT, 'sd-extras.js'), port)
    shutil.copy2(os.path.join(PORT, 'lib', 'data-common.js'), os.path.join(port, 'lib'))
    shutil.copy2(os.path.join(PORT, 'tools', 'pkxstrip', 'pkxstrip.py'), os.path.join(port, 'tools', 'pkxstrip'))
    # what sd-extras.js portFacts reads from the game's checkout
    with open(os.path.join(GAME, 'host', 'colo.h'), encoding='utf-8') as f: mib = int(re.search(r'^#define COLO_PACKS_FILE_MIB (\d+)\b', f.read(), re.M)[1])
    with open(os.path.join(GAME, 'host', 'packcries.c'), encoding='utf-8') as f: cries = 'u16 species, u16 form' in f.read()
    with open(os.path.join(port, 'lib', 'port-facts.json'), 'w') as f: json.dump({'limit': mib << 20, 'formCries': cries}, f)


def app(to):
    shutil.copytree(os.path.join(HERE, 'app'), to, ignore=shutil.ignore_patterns('engine', 'bin'))
    engine(os.path.join(to, 'engine'))
    shutil.copy2(os.path.join(REPO, 'LICENSE'), to)
    shutil.copy2(os.path.join(ENCODERS, 'LICENSE'), os.path.join(to, 'LICENSE-bc7enc_rdo'))


def package(system, made):
    pins = SYSTEMS[system]
    electron, python = (fetch(*pins[what]) for what in ('electron', 'python'))
    root = os.path.join(WORK, 'stage', system, 'Orre-SD-Maker')
    shutil.rmtree(os.path.dirname(root), ignore_errors=True)
    program = root if system == 'windows' else os.path.join(root, 'program')
    os.makedirs(program)
    say('%s: putting it together' % system)
    with zipfile.ZipFile(electron) as z:
        for item in z.infolist():
            if item.filename.startswith('locales/') and os.path.basename(item.filename) not in ('en-US.pak',): continue
            if item.filename == 'resources/default_app.asar': continue
            at = z.extract(item, program)
            mode = item.external_attr >> 16
            if mode and not item.is_dir(): os.chmod(at, stat.S_IMODE(mode) | 0o600)
    to = os.path.join(program, 'resources', 'app')
    app(to)
    binaries = os.path.join(to, 'bin')
    os.makedirs(binaries)
    with tarfile.open(python) as tar:
        tar.extractall(binaries, [m for m in tar.getmembers() if not PYTHON_LEFT_OUT.search(m.name)], filter='data')
    if system == 'windows':
        shutil.copy2(os.path.join(made, 'texpak.exe'), binaries)
        os.rename(os.path.join(program, 'electron.exe'), os.path.join(program, 'Orre SD Maker.exe'))
    else:
        shutil.copy2(os.path.join(made, 'texpak'), binaries)
        os.rename(os.path.join(program, 'electron'), os.path.join(program, 'orre-sd-maker'))
        shutil.copy2(os.path.join(made, 'start'), os.path.join(root, 'Orre SD Maker'))
    shutil.copy2(os.path.join(HERE, 'README.md'), os.path.join(root, 'README.md'))
    dist = os.path.join(WORK, 'dist')
    os.makedirs(dist, exist_ok=True)
    out = os.path.join(dist, 'Orre-SD-Maker-%s' % ('windows.zip' if system == 'windows' else 'linux.tar.gz'))
    say('%s: packing' % system)
    if system == 'windows':
        with zipfile.ZipFile(out + '.part', 'w', zipfile.ZIP_DEFLATED, compresslevel=6) as z:
            for folder, _, files in os.walk(root):
                for f in sorted(files): z.write(os.path.join(folder, f), os.path.relpath(os.path.join(folder, f), os.path.dirname(root)))
    else:
        def nobody(info): info.uid = info.gid = 0; info.uname = info.gname = ''; return info   # (no name of whoever built it)
        with tarfile.open(out + '.part', 'w:gz', compresslevel=6) as tar: tar.add(root, os.path.basename(root), filter=nobody)
    os.replace(out + '.part', out)
    say('%s: %s, %.0f MB' % (system, out, os.path.getsize(out) / 1e6))


def main():
    systems = sys.argv[1:] or list(SYSTEMS)
    if any(s not in SYSTEMS for s in systems): raise SystemExit(__doc__)
    for need in (LAUNCHER, GAME, STB):
        if not os.path.isdir(need): raise SystemExit('sdmaker: no %s: run ./setup.sh fetch first' % need)
    if not os.path.isdir(ENCODERS): subprocess.run(['git', 'clone', '-q', '--depth', '1', 'https://github.com/richgel999/bc7enc_rdo.git', ENCODERS], check=True)
    made = programs()
    for system in systems: package(system, made)


if __name__ == '__main__': main()
