#!/usr/bin/env python3
"""Makes switch/work/<game>/tree: the port (the checkout this switch/ folder sits in, its files as they are now) with
the Switch port's changes on it. The port's own files are never changed, so `git pull` brings its updates in
without conflicts; the Switch port's changes are all in this folder:

  switch/port-patches/NN-name.patch   changes to the port's files, applied in number order (patch_key; patch -p1)
  switch/src/<path>                   files only the Switch port has, at the path they take in the tree
  switch/decomp-patches/NN-name.patch the Switch port's changes to the game's code, put after the port's own
                                      patches/series (tools/decomp_patch.py applies them to build/mirror)
  switch/*                            the scripts and data (build-impl.sh, build-host.sh, seeds, bindings ...)

Patches that no longer apply after a pull (or apply only with fuzz) are all named at once, and nothing is built: only those need redoing.
The tree is updated in place, and only files whose contents changed are written, so the build (in
switch/work/<game>/tree/build) stays incremental. Files the last run put there and this one does not are removed."""
import re
import os, shutil, subprocess, sys, filecmp

S = os.path.dirname(os.path.abspath(__file__))
R = os.path.dirname(S)
SRCS = [os.path.join(S, 'src')]   # Switch-only files (the launcher is its own NRO: launcher/orre)
# one folder for both games: the game is the checkout this switch/ link sits in, or COLO_GAME
GAME = 'xd' if os.environ.get('COLO_GAME') == 'xd' or os.path.basename(R) == 'pokemon-colosseum-xd' else 'colosseum'
# (run as switch-port/games/<script> in the launcher repo, where the port is fetched to switch-port/work)
CHECKOUT = 'pokemon-colosseum-xd' if GAME == 'xd' else 'pokemon-colosseum'
if not os.path.isdir(os.path.join(R, '.git')) and os.path.isdir(os.path.join(R, 'work', CHECKOUT, '.git')):
    R = os.path.join(R, 'work', CHECKOUT)
WORK = os.path.join(S, 'work', GAME)
W = os.path.join(WORK, 'tree')
STAGE = os.path.join(WORK, 'stage')
LIST = os.path.join(W, '.switch-files')
# what of switch/ itself is not copied into the tree (the tree is built by build-impl.sh, not by build.sh)
SKIP_TOP = {'work', 'build.sh', 'prepare.py', '__pycache__'}


def patch_key(name):
    """port-patches' order: by number, then by the letters after it (58 < 58a < 58b < 59 < 100), then by name.
    Plain name order would put 100 before 20."""
    m = re.match(r'(\d+)([a-z]*)', name)
    return (int(m.group(1)), m.group(2), name) if m else (1 << 30, '', name)


def copy(src, dst):
    os.makedirs(os.path.dirname(dst), exist_ok=True)
    shutil.copyfile(src, dst)   # (a new mtime, so that ninja sees the change)
    shutil.copymode(src, dst)


def main():
    files = subprocess.run(['git', '-C', R, 'ls-files', '-z'], capture_output=True, check=True).stdout.decode().split('\0')
    files = [f for f in files if f and not f.startswith('switch/')]
    if os.path.isdir(STAGE): shutil.rmtree(STAGE)
    for f in files:
        if os.path.isfile(os.path.join(R, f)): copy(os.path.join(R, f), os.path.join(STAGE, f))
    # the Switch port's own files
    for src in SRCS:
        for root, _, names in os.walk(src):
            for n in names:
                p = os.path.join(root, n)
                copy(p, os.path.join(STAGE, os.path.relpath(p, src)))
    # its changes to the port's files
    pdir = os.path.join(S, 'port-patches')
    # ALL patches are tried and every one that does not fit is named at once (a pull may break several). A hunk that only fits with
    # fuzz (the port's lines around it changed) is named too, loudly: the patch applied to code it was not made against. COLO_STRICT_PATCHES=1
    # makes fuzz a stop like a failed patch (for a release build). Nothing is built when a patch failed.
    failed, fuzzed = [], []
    for n in sorted(os.listdir(pdir), key=patch_key) if os.path.isdir(pdir) else []:
        if not n.endswith('.patch'): continue
        r = subprocess.run(['patch', '-p1', '-N', '--no-backup-if-mismatch', '-r', '-', '-d', STAGE,
                            '-i', os.path.join(pdir, n)], capture_output=True, text=True)
        if r.returncode:
            failed.append((n, r.stdout + r.stderr))
        elif 'fuzz' in r.stdout:
            fuzzed.append((n, [l for l in r.stdout.splitlines() if 'fuzz' in l]))
    strict = os.environ.get('COLO_STRICT_PATCHES') == '1'
    if fuzzed:
        print('prepare.py: WARNING: applied only with fuzz (not to the lines they were made against), refresh them (games/refresh-patches.py):', file=sys.stderr)
        for n, lines in fuzzed: print('  %s: %s' % (n, '; '.join(l.strip() for l in lines[:3])), file=sys.stderr)
    if failed or (fuzzed and strict):
        msg = ['prepare.py: switch/port-patches that no longer fit the port (after a pull?): redo them against the port as it is now (README.md). Nothing was built.']
        for n, out in failed:
            msg.append('  DOES NOT APPLY: %s\n%s' % (n, ''.join('      ' + l + '\n' for l in out.strip().splitlines()[:12])))
        if strict:
            for n, lines in fuzzed: msg.append('  FUZZ (COLO_STRICT_PATCHES=1): %s' % n)
        sys.exit('\n'.join(msg).rstrip())
    # its changes to the game's code, after the port's own
    ddir = os.path.join(S, 'decomp-patches')
    for n in sorted(os.listdir(ddir)) if os.path.isdir(ddir) else []:
        if n.endswith('.patch'): copy(os.path.join(ddir, n), os.path.join(STAGE, 'patches', 'series', n))
    # XD's own (its series is patches/series-xd; decomp-patches holds Colosseum's, which XD's build does not read)
    xdir = os.path.join(S, 'decomp-patches-xd')
    for n in sorted(os.listdir(xdir)) if GAME == 'xd' and os.path.isdir(xdir) else []:
        if n.endswith('.patch'): copy(os.path.join(xdir, n), os.path.join(STAGE, 'patches', 'series-xd', n))
    # the scripts and data
    for root, dirs, names in os.walk(S):
        rel = os.path.relpath(root, S)
        if rel == '.':
            dirs[:] = [d for d in dirs if d not in SKIP_TOP and not d.startswith('backup')]
            names = [n for n in names if n not in SKIP_TOP]
        dirs[:] = [d for d in dirs if d != '__pycache__']
        for n in names:
            copy(os.path.join(root, n), os.path.join(STAGE, 'switch', rel, n))

    # the stage into the tree: only what changed
    staged = []
    for root, _, names in os.walk(STAGE):
        for n in names:
            staged.append(os.path.relpath(os.path.join(root, n), STAGE))
    written = 0
    for f in staged:
        a, b = os.path.join(STAGE, f), os.path.join(W, f)
        if not os.path.isfile(b) or not filecmp.cmp(a, b, shallow=False):
            copy(a, b)
            written += 1
    old = open(LIST).read().split('\n') if os.path.isfile(LIST) else []
    keep = set(staged)
    removed = 0
    for f in old:
        if f and f not in keep and os.path.isfile(os.path.join(W, f)):
            os.remove(os.path.join(W, f))
            removed += 1
            d = os.path.dirname(os.path.join(W, f))   # (a moved file's old folder: empty now)
            try:
                while d != W: os.rmdir(d); d = os.path.dirname(d)
            except OSError: pass
    with open(LIST, 'w') as out: out.write('\n'.join(sorted(staged)))
    shutil.rmtree(STAGE)
    print('prepare.py: %s: %d files, %d written, %d removed' % (os.path.relpath(W, R), len(staged), written, removed))


main()
