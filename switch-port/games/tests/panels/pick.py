#!/usr/bin/env python3
"""pick.py PATCH PATH: the part of a multi-file patch that changes PATH (a/PATH b/PATH), on stdout"""
import sys, re
patch, want = sys.argv[1], sys.argv[2]
lines = open(patch, encoding='utf-8').read().split('\n')
out, cur, keep = [], None, False
i = 0
while i < len(lines):
    l = lines[i]
    if l.startswith('--- ') and i + 1 < len(lines) and lines[i+1].startswith('+++ '):
        name = lines[i+1][4:].split('\t')[0]
        name = name[2:] if name.startswith('b/') else name
        keep = name == want
        if keep: out += [lines[i], lines[i+1]]
        i += 2; continue
    if l.startswith('diff ') or l.startswith('index '):
        keep = False if l.startswith('diff ') else keep
        i += 1; continue
    if keep: out.append(l)
    i += 1
sys.stdout.write('\n'.join(out) + '\n')
