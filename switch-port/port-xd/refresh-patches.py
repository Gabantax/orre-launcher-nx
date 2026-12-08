#!/usr/bin/env python3
"""Brings changes made in switch/work/tree back into switch/, so that prepare.py makes the same tree again.
The port itself is never changed.

Each patch of switch/port-patches has one purpose (docs/DEVELOPMENT.md of the port), and a file may be
changed by several of them. A change made in the tree goes into the last patch that touches its file, or into
the one named with --into; files of switch/src are copied back. A changed port file that no patch touches yet
needs --into.

  switch/refresh-patches.py                      as above
  switch/refresh-patches.py --into NN-name f ... these files' changes go into patch NN-name.patch
                                                 (it must be the last patch to touch them, or a new one: then
                                                 give the purpose as its first line, `# why`, by hand)"""
import os, re, shutil, subprocess, sys, tempfile

S = os.path.dirname(os.path.abspath(__file__))
R = os.path.dirname(S)
# (run as switch-port/port/<script> in the launcher repo, where the port is fetched to switch-port/work)
if not os.path.isdir(os.path.join(R, '.git')) and os.path.isdir(os.path.join(R, 'work', 'pokemon-colosseum-xd', '.git')):
    R = os.path.join(R, 'work', 'pokemon-colosseum-xd')
W = os.path.join(S, 'work', 'tree')
PD = os.path.join(S, 'port-patches')


def touched(text):
    return set(re.findall(r'^\+\+\+ b/(\S+)', text, re.M))


def split_by_file(text):
    """a patch's comment lines, and its sections by file"""
    head = ''.join(l for l in text.splitlines(True) if l.startswith('#') and not l.startswith('#!'))
    parts = {}
    for sec in re.split(r'(?m)^(?=diff --git )', text):
        m = re.match(r'diff --git a/(\S+)', sec)
        if m: parts[m.group(1)] = sec
    return head.split('diff --git')[0], parts


def udiff(f, before, after):
    with tempfile.TemporaryDirectory() as t:
        a, b = os.path.join(t, 'a'), os.path.join(t, 'b')
        open(a, 'w').write(before); open(b, 'w').write(after)
        r = subprocess.run(['git', 'diff', '--no-index', '--', a, b], capture_output=True, text=True).stdout
    out = []
    for line in r.splitlines(True):
        if line.startswith('diff --git '): line = 'diff --git a/%s b/%s\n' % (f, f)
        elif line.startswith('--- '): line = '--- a/%s\n' % f
        elif line.startswith('+++ '): line = '+++ b/%s\n' % f
        elif line.startswith('index '): continue
        out.append(line)
    return ''.join(out)


def apply(section, text, f):
    with tempfile.TemporaryDirectory() as t:
        os.makedirs(os.path.dirname(os.path.join(t, f)), exist_ok=True)
        open(os.path.join(t, f), 'w').write(text)
        r = subprocess.run(['patch', '-p1', '-s', '-N', '--no-backup-if-mismatch', '-r', '-', '-d', t],
                           input=section, capture_output=True, text=True)
        if r.returncode: sys.exit('refresh-patches.py: a patch no longer applies to %s:\n%s%s' % (f, r.stdout, r.stderr))
        return open(os.path.join(t, f)).read()


def main():
    args = sys.argv[1:]
    into = None
    if args[:1] == ['--into']:
        into = args[1] if args[1].endswith('.patch') else args[1] + '.patch'
        args = args[2:]
    names = sorted(n for n in os.listdir(PD) if n.endswith('.patch'))
    texts = {n: open(os.path.join(PD, n)).read() for n in names}
    if into and into not in texts: names.append(into); names.sort(); texts[into] = ''
    heads, sections = {}, {}
    for n in names: heads[n], sections[n] = split_by_file(texts[n])
    files = set(args)
    for n in names: files |= set(sections[n])
    changed = set()
    tracked = set(subprocess.run(['git', '-C', R, 'ls-files'], capture_output=True, text=True, check=True).stdout.split())
    for f in sorted(files):
        if not os.path.isfile(os.path.join(W, f)): continue
        users = [n for n in names if f in sections[n]]
        target = into if (into and f in args) else (users[-1] if users else None)
        if target is None:
            continue
        if users and target != users[-1] and target < users[-1]:
            sys.exit('refresh-patches.py: %s is changed after %s by %s: put the change into that one' % (f, target, users[-1]))
        # (a Switch-only file a patch changes too, as 59a gx_tegra.cpp: its base is switch/src's, which prepare.py puts first)
        base = os.path.join(S, 'src', f) if os.path.isfile(os.path.join(S, 'src', f)) else os.path.join(R, f)
        state = open(base).read() if os.path.isfile(base) else ''
        for n in names:
            if n == target: break
            if f in sections[n]: state = apply(sections[n][f], state, f)
        new = udiff(f, state, open(os.path.join(W, f)).read())
        if new != sections[target].get(f, ''):
            if new: sections[target][f] = new
            else: sections[target].pop(f, None)
            changed.add(target)
    for n in sorted(changed):
        body = ''.join(sections[n][f] for f in sorted(sections[n]))
        open(os.path.join(PD, n), 'w').write(heads[n] + body)
        print('refresh-patches.py: %s made anew' % n)
    # the Switch port's own files back into switch/src (not those a patch changes: the tree has the patch in them)
    src = os.path.join(S, 'src')
    patched = set()
    for n in names: patched |= set(sections[n])
    for root, _, fs in os.walk(src):
        for name in fs:
            sp = os.path.join(root, name)
            if os.path.relpath(sp, src) in patched: continue
            wp = os.path.join(W, os.path.relpath(sp, src))
            if os.path.isfile(wp) and open(wp, 'rb').read() != open(sp, 'rb').read():
                shutil.copyfile(wp, sp)
                print('refresh-patches.py: switch/src/%s copied back' % os.path.relpath(sp, src))
    # port files changed in the tree that no patch carries
    carried = set()
    for n in names: carried |= set(sections[n])
    for f in sorted(tracked - carried):
        if f.startswith('switch/') or not os.path.isfile(os.path.join(W, f)): continue
        if open(os.path.join(W, f), 'rb').read() != open(os.path.join(R, f), 'rb').read():
            print('refresh-patches.py: %s is changed in the tree, but no patch carries it (--into NN-name %s)' % (f, f))


main()
