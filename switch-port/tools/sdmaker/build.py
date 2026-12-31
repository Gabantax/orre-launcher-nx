#!/usr/bin/env python3
"""Builds the Orre SD Maker for Windows, Linux and the Mac: work/sdmaker/dist/Orre-SD-Maker-{windows.zip,linux.tar.gz,mac.tar.gz}.

usage: tools/sdmaker/build.py [windows] [linux] [mac]     (all when none is named; needs ./setup.sh build once, and podman but for the Mac's)

Each package holds everything it runs, so a player installs nothing: Electron (the window, and Node for sd-extras.js), a
standalone Python (the port's and the launcher's scripts), texpak, orre-bake, and those scripts themselves. No game data is in it, and
not the model tools' GPL add-on nor the texture packs: the program downloads those on the player's PC, as the launcher does.
"""
import hashlib, json, os, plistlib, re, shutil, stat, subprocess, sys, tarfile, urllib.request, zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
PORT = os.path.dirname(os.path.dirname(HERE))
REPO = os.path.dirname(PORT)
WORK = os.path.join(PORT, 'work', 'sdmaker')
LAUNCHER = os.path.join(PORT, 'work', 'launcher-src', 'src')   # (at the game's pin, as sd-extras.js takes it)
GAME = os.path.join(PORT, 'work', 'pokemon-colosseum')
ENCODERS = os.path.join(PORT, 'work', 'deps', 'bc7enc_rdo')
STB = os.path.join(GAME, 'ext', 'sms_gx', 'src', 'third_party')

ELECTRON = 'https://github.com/electron/electron/releases/download/v45.8.2/electron-v45.8.2-'
PYTHON = 'https://github.com/astral-sh/python-build-standalone/releases/download/20261215/cpython-3.13.18%2B20261215-'
SYSTEMS = {
    'windows': {
        'electron': (ELECTRON + 'win32-x64.zip', '995589212d0daceb6e37e828dcc565765c343aba9bf2b7acbc4f912c8b1be3b3'),
        'python': (PYTHON + 'x86_64-pc-windows-msvc-install_only_stripped.tar.gz', '8eeb270d51cc9cd544cb6c314719f170b251859b61016ec7915494d016ef5932'),
    },
    'linux': {
        'electron': (ELECTRON + 'linux-x64.zip', 'fac4e412c83c71d4fe78c098aba46486db84e76e7511bce28dfe914ee2c737a3'),
        'python': (PYTHON + 'x86_64-unknown-linux-gnu-install_only_stripped.tar.gz', 'ff74eb4cbfedf13968cb04545b4626bbcd1c05bf976f7dbaa625cb5143ef44b7'),
    },
    'mac': {   # (Apple silicon)
        'electron': (ELECTRON + 'darwin-arm64.zip', '4b70082b29acbb746d1a0d4f20290ca7f988f2c07a29a2082b2b3b88bac79b1e'),
        'python': (PYTHON + 'aarch64-apple-darwin-install_only_stripped.tar.gz', 'd48c41b0e03bb060c3a87e18b00e4b1947671fb0286fa6c9066e1637f40c82c8'),
    },
}
# What makes the Mac package without a Mac: a compiler for its texpak, and a signer (Apple silicon runs nothing unsigned)
ZIG = ('https://files.pythonhosted.org/packages/59/e3/2a34676370a11c36b7cd04ffb2439c1089c0530cf4b01408c77cf7f8d9c3/ziglang-0.17.1-py3-none-manylinux_2_12_x86_64.manylinux2010_x86_64.musllinux_1_1_x86_64.whl',
       'ea6cc5d87b033cf0aedfbc8f9549a908cae6c50ac31f1698188fa48a74524b54')
RCODESIGN = ('https://github.com/indygreg/apple-platform-rs/releases/download/apple-codesign/0.29.0/apple-codesign-0.29.0-x86_64-unknown-linux-musl.tar.gz', 'dbe85cedd8ee4217b64e9a0e4c2aef92ab8bcaaa41f20bde99781ff02e600002')
MAC_APP = 'Orre SD Maker.app'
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
    """texpak and orre-bake for both systems and Linux's start program, all without libraries of their own"""
    out = os.path.join(WORK, 'programs')
    os.makedirs(out, exist_ok=True)
    try: host(['podman', 'image', 'exists', IMAGE])
    except subprocess.CalledProcessError: host(['podman', 'build', '-t', IMAGE, '-'], input=CONTAINERFILE.encode())
    sources = '/texpak/texpak.cpp /bc7/bc7enc.cpp /bc7/rgbcx.cpp -I/stb -I/bc7 -O2 -std=c++17 -static -s'
    host(['podman', 'run', '--rm', '--security-opt', 'label=disable', '-v', PORT + '/tools/texpak:/texpak:ro', '-v', ENCODERS + ':/bc7:ro',
          '-v', STB + ':/stb:ro', '-v', HERE + ':/here:ro', '-v', PORT + ':/port:ro', '-v', out + ':/out', IMAGE, 'sh', '-ec',
          'g++ -pthread %s -o /out/texpak & a=$!; x86_64-w64-mingw32-g++-posix -D__USE_MINGW_ANSI_STDIO=1 %s -o /out/texpak.exe & b=$!; '
          'CC=gcc CXX=g++ LDFLAGS="-static -s" sh /port/launcher/export/build.sh /out/orre-bake & c=$!; '
          'SYSTEM=windows CC=x86_64-w64-mingw32-gcc-posix CXX=x86_64-w64-mingw32-g++-posix WINDRES=x86_64-w64-mingw32-windres LDFLAGS="-static -s" sh /port/launcher/export/build.sh /out/orre-bake.exe & d=$!; '
          'gcc -O2 -Wall -static -no-pie -s /here/start.c -o /out/start; wait $a; wait $b; wait $c; wait $d' % (sources, sources)])
    return out


def mac_programs():
    """texpak and orre-bake for the Mac, and the signer"""
    tools, out = os.path.join(WORK, 'mac-tools'), os.path.join(WORK, 'programs', 'mac')
    zig, signer = os.path.join(tools, 'ziglang', 'zig'), os.path.join(tools, 'rcodesign')
    os.makedirs(out, exist_ok=True)
    if not os.path.exists(zig):
        with zipfile.ZipFile(fetch(*ZIG)) as z: z.extractall(tools)
        os.chmod(zig, 0o755)
    if not os.path.exists(signer):
        with tarfile.open(fetch(*RCODESIGN)) as tar:
            member = next(m for m in tar.getmembers() if os.path.basename(m.name) == 'rcodesign')
            member.name = 'rcodesign'
            tar.extract(member, tools, filter='data')
    say('mac: texpak and orre-bake')
    env = {**os.environ, 'ZIG_GLOBAL_CACHE_DIR': os.path.join(tools, 'cache'), 'ZIG_LOCAL_CACHE_DIR': os.path.join(tools, 'cache')}
    subprocess.run([zig, 'c++', '-target', 'aarch64-macos.13.0', '-O2', '-std=c++17', '-s', '-I' + STB, '-I' + ENCODERS, os.path.join(PORT, 'tools', 'texpak', 'texpak.cpp'),
                    os.path.join(ENCODERS, 'bc7enc.cpp'), os.path.join(ENCODERS, 'rgbcx.cpp'), '-o', os.path.join(out, 'texpak')], check=True, env=env)
    target = ' -target aarch64-macos.13.0'
    subprocess.run(['sh', os.path.join(PORT, 'launcher', 'export', 'build.sh'), os.path.join(out, 'orre-bake')], check=True,
                   env={**env, 'SYSTEM': 'mac', 'CC': zig + ' cc' + target, 'CXX': zig + ' c++' + target, 'LDFLAGS': '-s'})
    return out, signer


def mac_bundle(bundle, version):
    """Electron.app as this program: its name, and without the languages it doesn't have"""
    contents = os.path.join(bundle, 'Contents')
    for resources in (os.path.join(contents, 'Resources'), os.path.join(contents, 'Frameworks', 'Electron Framework.framework', 'Versions', 'A', 'Resources')):
        for name in os.listdir(resources):
            if name.endswith('.lproj') and name != 'en.lproj': shutil.rmtree(os.path.join(resources, name))
    at = os.path.join(contents, 'Info.plist')
    with open(at, 'rb') as f: info = plistlib.load(f)
    # (the program file and the helpers keep Electron's names, which it looks for itself)
    info.update(CFBundleName='Orre SD Maker', CFBundleDisplayName='Orre SD Maker', CFBundleIdentifier='com.orre.sdmaker', CFBundleShortVersionString=version, CFBundleVersion=version)
    info.pop('ElectronAsarIntegrity', None)   # (of default_app.asar, which is left out)
    with open(at, 'wb') as f: plistlib.dump(info, f)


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
    names = launcher_files(['generations.js', 'pokemon-packs.js', 'language-packs.js', 'games.js', 'mechanics.js', 'story-edits.js', 'usum-rom.js', 'pbr-disc.js', 'hd-sprites.js',
                            'texture-pack.json', 'xd-texture-pack.json', 'pokedex.js', 'walks.js', 'walk-motions.js', 'walk-pool.js', 'walk-worker.js',
                            # sd-extras.js --discs-only and its *-data.js files
                            'trade-convert.js', 'battle-data.js', 'save-pokemon-edit.js', 'team-sets.js', 'gen6-learnsets.js', 'gba-text.js', 'save-import.js',
                            'saves.js', 'hero-field-worker.js', 'hero-vehicle-worker.js', 'hero-pronouns.js'])
    for name in names: shutil.copy2(os.path.join(LAUNCHER, name), src)
    shutil.copy2(os.path.join(os.path.dirname(LAUNCHER), 'package.json'), to)   # (launcher-paths.js reads its name there)
    shutil.copytree(os.path.join(LAUNCHER, 'generations'), os.path.join(src, 'generations'))
    # (the packs as the launcher here pins them: the game's pin may name an older one)
    for name in ('texture-pack.json', 'xd-texture-pack.json'): shutil.copy2(os.path.join(REPO, 'src', name), src)
    shutil.copytree(os.path.join(REPO, 'scripts', '3ds2pkx'), os.path.join(to, 'scripts', '3ds2pkx'), ignore=shutil.ignore_patterns('__pycache__'))
    # (Battle Revolution's converter is the game's own tool, GPL-3.0 with its licence beside it)
    shutil.copytree(os.path.join(GAME, 'tools', 'pbr2pkx'), os.path.join(to, 'scripts', 'pbr2pkx'), ignore=shutil.ignore_patterns('__pycache__'))
    shutil.copy2(os.path.join(REPO, 'scripts', 'install-textures.py'), os.path.join(to, 'scripts'))
    port = os.path.join(to, 'switch-port')
    os.makedirs(os.path.join(port, 'lib'))
    os.makedirs(os.path.join(port, 'tools', 'pkxstrip'))
    for name in ('sd-extras.js', 'walks-data.js', 'story-data.js', 'team-data.js', 'import-data.js', 'rom-names.py'): shutil.copy2(os.path.join(PORT, name), port)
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


def package(system, made, signer=None):
    pins = SYSTEMS[system]
    electron, python = (fetch(*pins[what]) for what in ('electron', 'python'))
    root = os.path.join(WORK, 'stage', system, 'Orre-SD-Maker')
    shutil.rmtree(os.path.dirname(root), ignore_errors=True)
    program = os.path.join(root, 'program') if system == 'linux' else root
    os.makedirs(program)
    say('%s: putting it together' % system)
    with zipfile.ZipFile(electron) as z:
        for item in z.infolist():
            if item.filename.startswith('locales/') and os.path.basename(item.filename) not in ('en-US.pak',): continue
            if os.path.basename(item.filename) == 'default_app.asar': continue
            mode = item.external_attr >> 16
            if stat.S_ISLNK(mode):   # (the Mac's frameworks have them)
                at = os.path.join(program, item.filename)
                os.makedirs(os.path.dirname(at), exist_ok=True)
                os.symlink(z.read(item).decode(), at)
                continue
            at = z.extract(item, program)
            if mode and not item.is_dir(): os.chmod(at, stat.S_IMODE(mode) | 0o600)
    if system == 'mac': os.rename(os.path.join(program, 'Electron.app'), os.path.join(program, MAC_APP))
    to = os.path.join(program, MAC_APP, 'Contents', 'Resources', 'app') if system == 'mac' else os.path.join(program, 'resources', 'app')
    app(to)
    binaries = os.path.join(to, 'bin')
    os.makedirs(binaries)
    with tarfile.open(python) as tar:
        tar.extractall(binaries, [m for m in tar.getmembers() if not PYTHON_LEFT_OUT.search(m.name)], filter='data')
    if system == 'windows':
        for name in ('texpak.exe', 'orre-bake.exe'): shutil.copy2(os.path.join(made, name), binaries)
        os.rename(os.path.join(program, 'electron.exe'), os.path.join(program, 'Orre SD Maker.exe'))
    elif system == 'mac':
        for name in ('texpak', 'orre-bake'): shutil.copy2(os.path.join(made, name), binaries)
        with open(os.path.join(to, 'package.json'), encoding='utf-8') as f: mac_bundle(os.path.join(program, MAC_APP), json.load(f)['version'])
        say('mac: signing')   # (without a certificate: macOS still asks before the first start)
        subprocess.run([signer, 'sign', os.path.join(program, MAC_APP)], check=True)
    else:
        for name in ('texpak', 'orre-bake'): shutil.copy2(os.path.join(made, name), binaries)
        os.rename(os.path.join(program, 'electron'), os.path.join(program, 'orre-sd-maker'))
        shutil.copy2(os.path.join(made, 'start'), os.path.join(root, 'Orre SD Maker'))
    shutil.copy2(os.path.join(HERE, 'README.md'), os.path.join(root, 'README.md'))
    dist = os.path.join(WORK, 'dist')
    os.makedirs(dist, exist_ok=True)
    out = os.path.join(dist, 'Orre-SD-Maker-%s' % ('windows.zip' if system == 'windows' else system + '.tar.gz'))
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
    made = programs() if set(systems) - {'mac'} else None
    for system in systems: package(system, *(mac_programs() if system == 'mac' else (made,)))


if __name__ == '__main__': main()
