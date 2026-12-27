"""The Nintendo Switch link (tools/link.py hands over here): build/colosseum.nro, homebrew for libnx.

Game objects are arm64 ELF with 32-bit game pointers in a 4 GiB window (tools/befix.py --arm64
--switch). ld.lld links them into an image for a nominal window at COLO_LINK_BASE
(build/link/game.elf, map in game.map). host/horizon.c chooses the real window at start (Horizon
randomises its regions) and maps the image there: game code reaches the window's base through
the symbol colo_wbase, PC-relative, so only the image's absolute words move, and ld.lld lists them
(--emit-relocs: its R_AARCH64_ABS64 relocations). The NRO (devkitA64's gcc, libnx) carries the
image and, beside it (build/link/game_switch.s):

* game -> host: every symbol the image leaves undefined (a host or C library function, a stub of
  link.py's), and every game function the host also defines (the host's wins, as on Linux: the
  game's is weakened), is an import: a jump in the image through a slot that horizon.c fills with
  the host's address (colo_imp_addrs, in the same order);
* host -> game: every function the host names that the image defines is a jump through a slot
  (colo_exp_slots) that horizon.c fills with its address in the window. The host names no game
  data directly: it reaches game memory through G().
"""
import os, re, subprocess

LINK_BASE = 0x4000000000   # the nominal window (256 GiB); host/horizon.c moves the image from it
SPAN_BELOW, SPAN_ABOVE = 0x80000000, 0x102000000


def link(g):
    P, B, L = g['P'], g['B'], g['L']
    objs, host_objs, gen_objs = g['objs'], g['host_objs'], g['gen_objs']
    hd, hu, hwhere, gwhere = g['hd'], g['hu'], g['hwhere'], g['gwhere']
    libc, stub_funcs = g['libc'], set(g['stub_funcs'])
    # A stubbed __wrap_ means an object from another pin or patch set: it was renamed in place (below) for a wrap the
    # host no longer has, ninja does not rebuild it, and the game calls nothing there (models unseen, black screens).
    stale = sorted(n for n in stub_funcs if n.startswith('__wrap_'))
    if stale:
        raise SystemExit('stale game objects call wraps that are gone: %s\nDelete games/work/<game>/tree/build and build again.' % ', '.join(stale))
    OBJCOPY, NM, LLD, sh = g['OBJCOPY'], g['NM'], g['LLD'], g['sh']
    wrapped = re.findall(r'--wrap=(\w+)', g['WRAP'])
    DKP, PORTLIBS = g['DKP'], g['PORTLIBS']
    from concurrent.futures import ThreadPoolExecutor

    def write_if_changed(path, text):
        if not os.path.exists(path) or open(path).read() != text: open(path, 'w').write(text)

    def asm_name(n):
        return n if re.match(r'^[A-Za-z_.$][A-Za-z0-9_.$]*$', n) else '"%s"' % n

    # ---- the host's own definitions win over the game's
    host_obj_defs = {n for n, ws in hwhere.items() if any('.a:' not in w and '.a[' not in w for w in ws)}
    weakened = set(open(L + '/weaken.txt').read().split()) if os.path.exists(L + '/weaken.txt') else set()
    dup = sorted(n for n in host_obj_defs if (n in gwhere or n in weakened and n in g['gd']) and n != 'main')
    write_if_changed(L + '/weaken.txt', ''.join(n + '\n' for n in dup))
    weak_objs = sorted({o for n in dup for o in gwhere.get(n, ())})
    def weaken(o):
        subprocess.run([OBJCOPY, '--weaken-symbols=' + L + '/weaken.txt', o], check=True)
    list(ThreadPoolExecutor(os.cpu_count() or 4).map(weaken, weak_objs))
    g['stage']('weakening')

    # ---- --wrap=<name>, as GNU ld does it, on the game objects
    wset = set(wrapped)
    refs = {}
    for batch in g['batches'](objs):
        for l in subprocess.run([NM, '-A', '-u'] + batch, capture_output=True, text=True).stdout.splitlines():
            p = l.split()
            if len(p) >= 2 and p[-1] in wset: refs.setdefault(g['nm_file'](l), set()).add(p[-1])
    def wrap(item):
        o, names = item
        subprocess.run([OBJCOPY] + ['--redefine-sym=%s=__wrap_%s' % (n, n) for n in sorted(names)] + [o], check=True)
    list(ThreadPoolExecutor(os.cpu_count() or 4).map(wrap, sorted(refs.items())))
    g['stage']('wrapping')
    script = ['colo_wbase = 0x%X;\n' % LINK_BASE]
    for l in open(L + '/syms.ld'):
        m = re.match(r'^(\S+) = ([A-Za-z_]\w*);$', l.strip())
        a = re.match(r'^(\S+) = 0x([0-9A-Fa-f]+);$', l.strip())
        script.append('%s = __wrap_%s;\n' % (m.group(1), m.group(2)) if m and m.group(2) in wset
                      else '%s = 0x%X;\n' % (a.group(1), LINK_BASE + int(a.group(2), 16)) if a else l)
    write_if_changed(L + '/syms_elf.ld', ''.join(script))

    # ---- the image
    LLD_FLAGS = ['--image-base=0x%X' % (LINK_BASE + 0x20000000), '-z', 'max-page-size=0x1000', '-z', 'separate-code', '-z', 'norelro',
                 '--build-id=none', '--no-demangle', '--allow-multiple-definition', '--error-limit=0', '-e', 'colo_imp_tab', '--emit-relocs']
    REFS = ('# symbols the host reads from the image: the linker defines them when they are named\n'
            '.section .data.colo_refs,"aw"\n.p2align 3\n'
            '.weak __init_array_start\n.weak __init_array_end\n.quad __init_array_start, __init_array_end\n'
            '.weak __start_colo_fixups\n.weak __stop_colo_fixups\n.quad __start_colo_fixups, __stop_colo_fixups\n')
    def imports_s(names):
        s = ['# generated by tools/link_switch.py: the image\'s imports, a jump through a slot host/horizon.c fills', '.text']
        for i, n in enumerate(names):
            s += ['.p2align 3', '.globl %s' % asm_name(n), '.type %s,@function' % asm_name(n), '%s:' % asm_name(n),
                  '  adrp x16, colo_imp_tab+%d' % (8 * i), '  ldr x16, [x16, :lo12:colo_imp_tab+%d]' % (8 * i), '  br x16']
        s += ['.data', '.p2align 3', '.globl colo_imp_tab', 'colo_imp_tab:', '  .zero %d' % max(8, 8 * len(names)), REFS]
        return '\n'.join(s) + '\n'
    def elf_link(imports, out, mapfile=None):
        src = L + '/imports.s'
        write_if_changed(src, imports_s(imports))
        sh(g['CLANG_ELF'] + ['-c', src, '-o', L + '/imports.o'])
        cmd = [LLD, '-o', out] + LLD_FLAGS + (['-Map', mapfile] if mapfile else []) + objs + [L + '/imports.o', L + '/syms_elf.ld']
        open(L + '/game.rsp', 'w').write(g['rsp'](cmd[1:]))
        return subprocess.run([LLD, '@' + L + '/game.rsp'], capture_output=True, text=True)

    r = elf_link([], L + '/game.pass1.elf')
    undefined = sorted(set(re.findall(r'undefined symbol: (\S+)', r.stderr)) | set(re.findall(r'symbol not found: (\S+)', r.stderr)))
    other = [l for l in r.stderr.splitlines() if 'error' in l and 'undefined symbol' not in l and 'symbol not found' not in l]
    if other: print('\n'.join(other[:40])); raise SystemExit('the game image failed to link')
    imports = sorted(set(undefined) | set(dup))
    missing = [n for n in imports if n not in hd and n not in libc and n not in stub_funcs]
    if missing:
        print('game code calls these, which neither the host nor the C library defines:\n  ' + '\n  '.join(missing[:60]))
        raise SystemExit(1)
    data = [n for n in imports if n in hd and hd[n] not in 'TtWI']
    if data:
        print('game code names host data, which the image cannot reach through a slot:\n  ' + '\n  '.join('%s (%s)' % (n, hd[n]) for n in data))
        raise SystemExit(1)
    g['stage']('first link')
    r = elf_link(imports, L + '/game.elf', L + '/game.map')
    open(L + '/game.log', 'w').write(r.stderr)
    if r.returncode:
        print('\n'.join([l for l in r.stderr.splitlines() if 'error' in l][:40]))
        raise SystemExit('the game image failed to link')
    if os.path.exists(L + '/game.pass1.elf'): os.remove(L + '/game.pass1.elf')
    g['stage']('second link')

    # ---- its absolute words: the R_AARCH64_ABS64 relocations ld.lld kept (--emit-relocs)
    relocs, odd = [], {}
    cur_sec = None
    out = subprocess.run(['llvm-readelf', '-r', '-W', L + '/game.elf'], capture_output=True, text=True).stdout
    for l in out.splitlines():
        m = re.match(r"^Relocation section '\.rela(\S*)'", l)
        if m: cur_sec = m.group(1); continue
        p = l.split()
        if len(p) >= 3 and re.match(r'^[0-9a-f]{16}$', p[0]) and p[2].startswith('R_AARCH64_'):
            t = p[2]
            if t == 'R_AARCH64_ABS64': relocs.append(int(p[0], 16))
            elif t in ('R_AARCH64_ABS32', 'R_AARCH64_ABS16') or t.startswith('R_AARCH64_MOVW_UABS'): odd[t] = odd.get(t, 0) + 1
    if odd: print('warning: absolute relocations the loader does not move:', odd)
    # (relocations in sections that are not loaded, as debug info, are not in a segment: horizon.c skips them)
    relocs = sorted(set(relocs))

    esym, elocal, efuncs = {}, {}, set()
    for l in subprocess.run([NM, '--defined-only', L + '/game.elf'], capture_output=True, text=True).stdout.splitlines():
        p = l.split()
        if len(p) < 3: continue
        a, t, n = int(p[0], 16), p[1], p[2]
        (esym if t.isupper() else elocal).setdefault(n, a)
        if t in 'tTwW': efuncs.add(n)
    def eaddr(n): return esym.get(n, elocal.get(n))

    # ---- host -> game
    gen_d, gen_u = g['nm'](gen_objs)
    hd = dict(hd); hd.update(gen_d)
    hu = set(hu) | gen_u
    imp = set(imports)
    exports, aliases, unresolved, data_refs = {}, [], [], []
    for n in sorted(hu):
        if n in hd: continue
        if n.startswith('__real_') and n[7:] in wset:
            if n[7:] in hd: aliases.append((n[7:], n))
            else: exports[n] = eaddr(n[7:])
            continue
        if n in wset: aliases.append(('__wrap_' + n, n)); continue
        if n in imp: continue
        if n in libc: continue   # the C library's own (newlib's __assert, ...): the host keeps it
        a = eaddr(n)
        if a is None: continue
        if n not in efuncs and not n.startswith('__real_'): data_refs.append(n); continue
        exports[n] = a
    for n, a in list(exports.items()):
        if a is None: unresolved.append(n); del exports[n]
    if unresolved: print('warning: the image lacks', ' '.join(unresolved))
    if data_refs:
        print('host code names game data, which it must reach through G() on the Switch:\n  ' + '\n  '.join(data_refs[:60]))
        raise SystemExit(1)
    names = sorted(exports)

    # the C++ static constructors' table (tools/befix.py's section colo_ctors; XD's): from the section headers, as
    # ld.lld defines __start_/__stop_ only for a section something in the image names
    ctors = (0, 0)
    for l in subprocess.run(['llvm-readelf', '-S', '-W', L + '/game.elf'], capture_output=True, text=True).stdout.splitlines():
        m = re.match(r'^\s*\[\s*\d+\]\s+colo_ctors\s+\S+\s+([0-9a-f]+)\s+[0-9a-f]+\s+([0-9a-f]+)', l)
        if m: ctors = (int(m.group(1), 16), int(m.group(1), 16) + int(m.group(2), 16))

    def q(v): return '0x%X' % v
    src = ['# generated by tools/link_switch.py: the game image, what horizon.c needs to place it, and the host\'s ways into it',
           '.section .rodata.colo_game,"a"', '.p2align 12', '.globl colo_game_elf', 'colo_game_elf:',
           '.incbin "%s"' % (L + '/game.elf'), '.globl colo_game_elf_end', 'colo_game_elf_end:',
           '.section .rodata.colo_meta,"a"', '.p2align 3',
           '.globl colo_game_link_base', 'colo_game_link_base: .quad %s' % q(LINK_BASE),
           '.globl colo_game_imp_tab', 'colo_game_imp_tab: .quad %s' % q(eaddr('colo_imp_tab')),
           '.globl colo_game_init_lo', 'colo_game_init_lo: .quad %s' % q(eaddr('__init_array_start') or 0),
           '.globl colo_game_init_hi', 'colo_game_init_hi: .quad %s' % q(eaddr('__init_array_end') or 0),
           '.globl colo_game_fixups_lo', 'colo_game_fixups_lo: .quad %s' % q(eaddr('__start_colo_fixups') or 0),
           '.globl colo_game_fixups_hi', 'colo_game_fixups_hi: .quad %s' % q(eaddr('__stop_colo_fixups') or 0),
           '.globl colo_game_ctors_lo', 'colo_game_ctors_lo: .quad %s' % q(ctors[0]),
           '.globl colo_game_ctors_hi', 'colo_game_ctors_hi: .quad %s' % q(ctors[1]),
           '.globl colo_game_nrelocs', 'colo_game_nrelocs: .long %d' % len(relocs), '.p2align 3',
           '.globl colo_game_relocs', 'colo_game_relocs:'] + ['  .quad %s' % q(a) for a in relocs] + [
           '.globl colo_imp_n', 'colo_imp_n: .long %d' % len(imports), '.p2align 3',
           '.globl colo_exp_n', 'colo_exp_n: .long %d' % len(names), '.p2align 3',
           '.globl colo_exp_addrs', 'colo_exp_addrs:'] + ['  .quad %s' % q(exports[n]) for n in names] + [
           # (the host's addresses: dynamic relocations of the NRO, applied by libnx at start)
           '.section .data.rel.ro.colo_imp,"aw"', '.p2align 3', '.globl colo_imp_addrs', 'colo_imp_addrs:'] + \
          ['  .quad %s' % asm_name(n) for n in imports] + [
           '.section .bss.colo_exp,"aw",@nobits', '.p2align 3', '.globl colo_exp_slots', 'colo_exp_slots:', '  .zero %d' % max(8, 8 * len(names)),
           '.text', '.p2align 2']
    for i, n in enumerate(names):
        src += ['.globl %s' % asm_name(n), '.type %s,@function' % asm_name(n), '%s:' % asm_name(n),
                '  adrp x16, colo_exp_slots+%d' % (8 * i), '  ldr x16, [x16, :lo12:colo_exp_slots+%d]' % (8 * i), '  br x16']
    write_if_changed(L + '/game_switch.s', '\n'.join(src) + '\n')
    sh(g['HOSTCC'] + g['SWITCH_ARCH'] + ['-c', '-x', 'assembler', L + '/game_switch.s', '-o', L + '/game_switch.o'])
    g['stage']('host side')

    # ---- the executable: devkitA64, libnx, SDL2 and Mesa (EGL, OpenGL) from the portlibs
    pkg = subprocess.run([PORTLIBS + '/bin/aarch64-none-elf-pkg-config', '--libs', '--static', 'sdl2', 'egl', 'glapi'],
                         capture_output=True, text=True)
    libs = pkg.stdout.split() if pkg.returncode == 0 else ['-lSDL2', '-lEGL', '-lglapi', '-ldrm_nouveau', '-lnx']
    # COLO_MESA_LIB: a Mesa of our own, built with its shader cache (switch/build-mesa.sh): first in the search
    mesa_dir = os.environ.get('COLO_MESA_LIB', '')
    mesa = ['-L' + mesa_dir] if mesa_dir and os.path.isdir(mesa_dir) else []
    print('mesa:', mesa_dir if mesa else "devkitPro's (no shader cache)")
    exe = g['game'].EXE   # colosseum, or xd (tools/game.py)
    elf = B + '/' + exe + '.elf'
    # sms_gx's GX thread (gx_gxthread.cpp, SMS_GX_THREAD=1): every __wrap_<name> it defines is linked with
    # --wrap=<name>, so the game's and the host's calls are queued there (sms_gx's own calls inside an
    # object of its own are not wrapped: they run on the GX thread)
    gxt = subprocess.run([NM, '-g', '--defined-only', g['GX_LIBS'][0]], capture_output=True, text=True).stdout.split('\n')
    gxt = sorted({p[2][7:] for p in (l.split() for l in gxt) if len(p) == 3 and p[1] == 'T' and p[2].startswith('__wrap_')} - wset - {'threadCreate'})
    print('gx thread: %d calls wrapped' % len(gxt))
    gxt.append('socketInitialize')   # (host/horizon.c: more bsd sessions)
    gxt.append('fsFileRead')   # (host/bottleneck.c: COLO_BOTTLENECK times every file read)
    # (host/horizon.c, Close Game back to the launcher: the waits, where threads end; the GPU driver's objects)
    gxt += ['condvarWaitTimeout', 'svcSleepThread', 'svcWaitSynchronization', 'threadClose', 'nvOpen', 'nvClose', 'nvMapCreate', 'nvMapClose']
    cmd = g['HOSTCXX'] + ['-specs=' + DKP + '/libnx/switch.specs', '-g'] + g['SWITCH_ARCH'] + ['-o', elf, '-Wl,-Map,' + L + '/host.map',
           '-Wl,--gc-sections', '-Wl,--wrap=threadCreate'] + ['-Wl,--wrap=' + n for n in gxt] + \
          ['-Wl,--defsym=%s=%s' % (b, a) for a, b in aliases] + host_objs + gen_objs + [L + '/game_switch.o'] + \
          g['GX_LIBS'] + mesa + ['-L' + PORTLIBS + '/lib', '-L' + DKP + '/libnx/lib'] + libs + (['-lz'] if mesa else []) + ['-lmbedtls', '-lmbedx509', '-lmbedcrypto'] + ['-lnx', '-lm']   # (mbedTLS: host/swonline.c's room server)
    open(L + '/cmd.rsp', 'w').write(g['rsp'](cmd[len(g['HOSTCXX']):]))
    r = subprocess.run(g['HOSTCXX'] + ['@' + L + '/cmd.rsp'], capture_output=True, text=True)
    open(L + '/link.log', 'w').write(r.stderr)
    print('game objs', len(objs), 'data syms', len(g['data_syms']), 'stubs', len(stub_funcs), 'fntab', len(g['funcs']),
          'imports', len(imports), 'exports', len(names), 'absolute words', len(relocs))
    if r.returncode:
        print('\n'.join([l for l in r.stderr.splitlines() if l.strip()][:60]))
        raise SystemExit(1)

    # ---- the NRO: its title, version and icon, the launcher's (switch-port/setup.sh puts them in switch/work/launcher:
    # the version from its package.json, the icon from its build/icon.png; no game art)
    nacp, nro = B + '/' + exe + '.nacp', B + '/' + exe + '.nro'
    gen = os.path.normpath(P + '/../launcher')   # (P is switch/work/tree)
    version = os.environ.get('COLO_VERSION') or (open(gen + '/version.txt').read().strip() if os.path.exists(gen + '/version.txt') else '0.1.0')
    title = 'Pokemon XD (port)' if g['game'].XD else 'Pokemon Colosseum (port)'
    sh(['nacptool', '--create', title, exe + '-port', version, nacp])
    icon = gen + '/icon.jpg'
    sh(['elf2nro', elf, nro, '--nacp=' + nacp] + (['--icon=' + icon] if os.path.exists(icon) else []))
    print('linked', nro, '(%d MiB)' % (os.path.getsize(nro) >> 20))
    g['cache_report']()
