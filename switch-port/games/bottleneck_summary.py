#!/usr/bin/env python3
"""Turns a Switch log with COLO_BOTTLENECK=1 lines ("bn: window", "bn: hitch": host/bottleneck.c) into a table: how
many frames were slow and for what, the threads' and the GPU's time, and the worst hitches with their cause.

    python3 bottleneck_summary.py LOG [LOG ...] [--worst 10]"""
import argparse, re, sys

VERDICTS = ['GPU', 'game', 'GX', 'driver', 'loading', 'unclear']
TIMES = [('game', 'game thread CPU'), ('gx', 'GX thread CPU'), ('gl', 'GL (driver) thread CPU'), ('gpu', 'GPU'),
         ('present', 'waiting: display (acquire/present)'), ('ring', 'waiting: GPU fence, free command list'),
         ('sync', 'waiting: GPU fence, reading back'), ('retrace', 'waiting: game for its retrace'),
         ('gamewait', 'waiting: game for GX thread'), ('gxwait', 'waiting: GX for GL thread')]
WORK = [('draws', 'GPU draws'), ('blend', '  of them blended'), ('barriers', 'GPU barriers'), ('fullbarriers', '  of them full (drain the GPU)'),
        ('blits', 'GPU image copies/blits'), ('blitfull', '  of them over the whole destination'), ('readbacks', 'GPU readbacks')]


def fields(line):
    """the key=value words of a bn line; count/KiB/ms triples as tuples, na as None"""
    out = {}
    for k, v in re.findall(r'(\S+?)=(\S+)', line):
        if v == 'na': out[k] = None
        elif '/' in v: out[k] = tuple(float(x) for x in v.split('/'))
        else:
            try: out[k] = float(v)
            except ValueError: out[k] = v
    return out


def cause(h):
    """what a hitch's line says it was, in words"""
    v = h['verdict']
    parts = []
    for key, what in (('compile', 'shader compiles'), ('file', 'file reads'), ('decomp', 'decompression'),
                      ('upload', 'texture uploads'), ('bgfile', 'reads beside the game')):
        n, kib, ms = h.get(key, (0, 0, 0))
        if ms >= 2.0: parts.append((ms, '%s %.0fx %.1f ms' % (what, n, ms) + (' %.0f KiB' % kib if kib else '')))
    parts = [p for _, p in sorted(parts, reverse=True)]
    key = {'GPU': 'gpu', 'game': 'game', 'GX': 'gx', 'driver': 'gl'}.get(v)
    if key and h.get(key) is not None: parts.insert(0, '%s %.1f ms' % ('GPU' if key == 'gpu' else v + ' thread', h[key]))
    return ', '.join(parts) if parts else 'nothing measured stands out'


def summarise(lines, worst):
    windows, hitches = [], []
    for line in lines:
        m = re.search(r'bn: (window|hitch) (.*)', line)
        if m: (windows if m.group(1) == 'window' else hitches).append(fields(m.group(2)))
    # (a line cut off at the log's size limit, or two logs run together: without its keys it counts for nothing)
    windows = [w for w in windows if 'n' in w and 'v_unclear' in w]
    hitches = [h for h in hitches if 'ms' in h and 'verdict' in h and 'skipped' in h]
    if not windows and not hitches: return 'no "bn:" lines: is COLO_BOTTLENECK=1 in settings.txt?'
    frames = sum(w['n'] for w in windows)
    slow = {v: sum(w.get('v_' + v, 0) for w in windows) for v in VERDICTS}
    nslow = sum(slow.values())
    out = ['frames %d, slow %d (%.1f %%)' % (frames, nslow, 100 * nslow / frames if frames else 0), '',
           '%-10s %8s %12s %12s' % ('verdict', 'frames', '% of slow', '% of all')]
    for v in sorted(VERDICTS, key=lambda v: -slow[v]):
        out.append('%-10s %8d %11.1f%% %11.1f%%' % (v, slow[v], 100 * slow[v] / nslow if nslow else 0,
                                                   100 * slow[v] / frames if frames else 0))
    out += ['', 'ms per frame, over all frames (worst 5 s window in brackets)']
    for key, what in TIMES:
        have = [w for w in windows if w.get(key) is not None]
        n = sum(w['n'] for w in have)
        if not n: out.append('  %-40s not measured' % what)
        else: out.append('  %-40s %6.1f  (%.1f)' % (what, sum(w[key] * w['n'] for w in have) / n, max(w[key] for w in have)))
    have = [w for w in windows if 'draws' in w]   # (an older log has none of these)
    n = sum(w['n'] for w in have)
    if n:
        def avg(key): return sum(w.get(key, 0) * w['n'] for w in have) / n
        out += ['', 'drawn and copied, per frame']
        out += ['  %-40s %8.1f' % (what, avg(key)) for key, what in WORK]
    skipped = sum(h['skipped'] for h in hitches)
    out += ['', 'hitches (over 25 ms): %d printed, %d more not printed (at most 2 a second)' % (len(hitches), skipped)]
    for h in sorted(hitches, key=lambda h: -h['ms'])[:worst]:
        out.append('  t=%7.1f s %7.1f ms  %-8s %s' % (h.get('t', 0), h['ms'], h['verdict'], cause(h)))
    return '\n'.join(out)


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('logs', nargs='+')
    ap.add_argument('--worst', type=int, default=10)
    a = ap.parse_args()
    for p in a.logs:
        if len(a.logs) > 1: print('== %s' % p)
        print(summarise(open(p, errors='replace'), a.worst))


if __name__ == '__main__':
    main()
