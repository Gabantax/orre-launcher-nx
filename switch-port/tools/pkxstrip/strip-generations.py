#!/usr/bin/env python3
# why: a generations file already on the SD card (made by sd-extras.js --models before tools/pkxstrip) gets the stripped
# models without being made again from the launcher's source (which may have moved on since): every place an original
# .pkx of the models folder sits in the file is overwritten by its stripped copy (pkxstrip.py --tree mirror; same
# length, so nothing else in the file moves). Check the result with compare-generations.py.
#
#   strip-generations.py <generations file> <out file> <models folder> <stripped mirror>
import hashlib, os, sys


def main(a_path, out_path, src, dst):
    A = open(a_path, 'rb').read()
    B = bytearray(A)
    pairs = {}
    for root, _, files in os.walk(src):
        for f in files:
            if f.endswith('.pkx'):
                a = open(os.path.join(root, f), 'rb').read()
                b = open(os.path.join(dst, os.path.relpath(os.path.join(root, f), src)), 'rb').read()
                if len(a) != len(b): print('FAIL: %s has another length stripped' % f); return 1
                if a != b: pairs.setdefault(hashlib.sha1(a).digest(), (a, b))
    places = 0
    for a, b in pairs.values():
        at = A.find(a)
        while at >= 0:
            B[at:at + len(a)] = b; places += 1
            at = A.find(a, at + 1)
    tmp = out_path + '.tmp'
    with open(tmp, 'wb') as f: f.write(B)
    os.replace(tmp, out_path)
    print('%d models stripped at %d places into %s' % (len(pairs), places, out_path))
    return 0


if __name__ == '__main__':
    if len(sys.argv) != 5: print('usage: strip-generations.py FILE OUT MODELS MIRROR', file=sys.stderr); sys.exit(2)
    sys.exit(main(*sys.argv[1:]))
