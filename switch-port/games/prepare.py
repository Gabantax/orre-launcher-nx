#!/usr/bin/env python3
"""Makes switch/work/<game>/tree: the port (the checkout this switch/ folder sits in, its files as they are now) with
the Switch port's changes on it. The port's own files are never changed, so `git pull` brings its updates in
without conflicts; the Switch port's changes are all in this folder:

  switch/port-patches/NN-name.patch   changes to the port's files, applied in name order (patch -p1)
  switch/src/<path>                   files only the Switch port has, at the path they take in the tree
  switch/decomp-patches/NN-name.patch the Switch port's changes to the game's code, put after the port's own
                                      patches/series (tools/decomp_patch.py applies them to build/mirror)
  switch/*                            the scripts and data (build-impl.sh, build-host.sh, seeds, bindings ...)

A patch that no longer applies after a pull is named, and nothing is built: only that patch needs redoing.
The tree is updated in place, and only files whose contents changed are written, so the build (in
switch/work/<game>/tree/build) stays incremental. Files the last run put there and this one does not are removed."""
import os, shutil, subprocess, sys, filecmp

S = os.path.dirname(os.path.abspath(__file__))
R = os.path.dirname(S)
SRCS = [os.path.join(S, 'src'), os.path.join(os.path.dirname(os.path.realpath(S)), 'launcher', 'src')]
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
    # the Switch port's own files: this game's, then the launcher's both games share (switch-port/launcher/src)
    for src in SRCS:
        for root, _, names in os.walk(src):
            for n in names:
                p = os.path.join(root, n)
                copy(p, os.path.join(STAGE, os.path.relpath(p, src)))
    # the launcher, built from the launcher's own files by switch-port/launcher/gen.js (setup.sh runs it first)
    for n in ('launcher_data.c', 'launcher_text.h', 'launcher_tables.h', 'launcher_langs.h'):
        gen = os.path.join(WORK, 'launcher', n)
        if os.path.isfile(gen): copy(gen, os.path.join(STAGE, 'host', n))
        else: sys.exit('prepare.py: no %s: run ./setup.sh build (it makes it with node launcher/gen.js). Nothing was built.' % gen)
    colors = os.path.join(WORK, 'launcher', 'hero-colors-data.h')
    if os.path.isfile(colors): copy(colors, os.path.join(STAGE, 'host', 'hero-colors-data.h'))
    else: sys.exit('prepare.py: no %s: run ./setup.sh build (it makes it with node launcher/gen.js). Nothing was built.' % colors)
    # its changes to the port's files
    pdir = os.path.join(S, 'port-patches')
    for n in sorted(os.listdir(pdir)) if os.path.isdir(pdir) else []:
        if not n.endswith('.patch'): continue
        r = subprocess.run(['patch', '-p1', '-s', '-N', '--no-backup-if-mismatch', '-r', '-', '-d', STAGE,
                            '-i', os.path.join(pdir, n)], capture_output=True, text=True)
        if r.returncode:
            sys.exit('prepare.py: switch/port-patches/%s no longer applies to the port (after a pull?): redo it '
                     'against the port as it is now. Nothing was built.\n%s%s' % (n, r.stdout, r.stderr))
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
