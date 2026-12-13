#!/usr/bin/env python3
"""Where game code (Apple's arm64 convention, tools/befix.py --switch) and host code (AAPCS64, gcc)
meet with arguments the two conventions place differently: more than 8 integer or 8 floating-point
arguments (stack slots: Apple packs them, AAPCS64 gives each 8 bytes), aggregates by value, varargs.
  abi_audit.py BUILD_DIR"""
import glob, re, sys, collections
B = sys.argv[1]
imports = set(re.findall(r'^\.globl (\S+)$', open(B + '/link/imports.s').read(), re.M))
exports = set(re.findall(r'^\.globl (\S+)$', open(B + '/link/game_switch.s').read(), re.M))
def classify(params):
    gp = fp = 0; agg = False
    depth = 0; cur = ''; parts = []
    for ch in params:
        if ch in '([{<': depth += 1
        if ch in ')]}>': depth -= 1
        if ch == ',' and depth == 0: parts.append(cur); cur = ''
        else: cur += ch
    if cur.strip(): parts.append(cur)
    for p in parts:
        t = p.strip().split(' ')[0]
        if t in ('float', 'double'): fp += 1
        elif t.startswith(('<', '[', '{', '%')) and 'byval' not in p: agg = True; gp += 1
        elif t == '...': pass
        else: gp += 1
    return gp, fp, agg, '...' in params
calls, defs = collections.Counter(), {}
for f in glob.glob(B + '/obj/**/*.be.ll', recursive=True):
    for l in open(f, errors='replace'):
        m = re.match(r'^define [^@]*@([-\w.$"]+)\((.*)\)[^(]*\{$', l.rstrip())
        if m and m.group(1) in exports:
            gp, fp, agg, va = classify(m.group(2))
            if gp > 8 or fp > 8 or agg: defs[m.group(1)] = (gp, fp, agg)
        for m in re.finditer(r'call [^@%]*?(?:\(([^()]*)\) )?@([-\w.$"]+)\(((?:[^()]|\([^()]*\))*)\)', l):
            name = m.group(2)
            if name not in imports: continue
            gp, fp, agg, va = classify(re.sub(r'\b(noundef|nonnull|align \d+|dereferenceable\(\d+\)|signext|zeroext|inreg)\b', '', m.group(3)))
            if gp > 8 or fp > 8 or agg or (m.group(1) and '...' in m.group(1)):
                calls[(name, gp, fp, agg, bool(m.group(1) and '...' in m.group(1)))] += 1
print('game -> host calls the conventions place differently:')
for k, n in sorted(calls.items()): print('  %-32s int %d fp %d aggregate %s variadic %s  (%d calls)' % (k + (n,)))
print('host -> game functions the conventions place differently:')
for k, v in sorted(defs.items()): print('  %-32s int %d fp %d aggregate %s' % ((k,) + v))
