#!/usr/bin/env python3
# why: the proof that a generations file made with the stripped models (sd-extras.js --models) is the one made without
# (--no-strips) with each model swapped for its stripped copy and nothing else: same length, every place an original
# .pkx sits in the file without strips holds its stripped copy in the other, and every differing byte lies in such a place.
#
#   compare-generations.py <file --no-strips> <file with strips> <models folder> <stripped mirror>
import hashlib, os, sys


def main(a_path, b_path, src, dst):
    A, B = open(a_path, 'rb').read(), open(b_path, 'rb').read()
    print('sizes %d / %d' % (len(A), len(B)))
    if len(A) != len(B): print('FAIL: the sizes differ'); return 1
    pairs = {}
    for root, _, files in os.walk(src):
        for f in files:
            if not f.endswith('.pkx'): continue
            a = open(os.path.join(root, f), 'rb').read()
            b = open(os.path.join(dst, os.path.relpath(os.path.join(root, f), src)), 'rb').read()
            pairs.setdefault(hashlib.sha1(a).digest(), (a, b, os.path.relpath(os.path.join(root, f), src)))
    covered, found, places, wrong, unused = [], 0, 0, 0, []
    for a, b, name in pairs.values():
        at, hit = A.find(a), False
        while at >= 0:
            hit = True; places += 1
            if B[at:at + len(a)] != b: wrong += 1
            if a != b: covered.append((at, at + len(a)))
            at = A.find(a, at + 1)
        found += hit
        if not hit: unused.append(name)
    print('%d different models, %d found in the file at %d places; %d places hold other bytes than the stripped copy' %
          (len(pairs), found, places, wrong))
    if unused: print('not in the file (models the file does not take): %d, e.g. %s' % (len(unused), ', '.join(sorted(unused)[:6])))
    covered.sort()
    # every differing byte inside a model's place
    outside, diff, ci, step = 0, 0, 0, 1 << 20
    for off in range(0, len(A), step):
        if A[off:off + step] == B[off:off + step]: continue
        for k in range(off, min(off + step, len(A))):
            if A[k] == B[k]: continue
            diff += 1
            while ci < len(covered) and covered[ci][1] <= k: ci += 1
            if not (ci < len(covered) and covered[ci][0] <= k): outside += 1
    print('%d bytes differ, %d of them outside the models' % (diff, outside))
    ok = not wrong and not outside and found > 0
    print('PASS: the file is the one without strips with each model stripped' if ok else 'FAIL')
    return 0 if ok else 1


if __name__ == '__main__':
    if len(sys.argv) != 5: print(__doc__ or 'usage: compare-generations.py A B MODELS MIRROR'); sys.exit(2)
    sys.exit(main(*sys.argv[1:]))
