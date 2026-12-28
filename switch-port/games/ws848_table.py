#!/usr/bin/env python3
"""Makes games/src/host/ws848.h: the 16:9 values a community widescreen patch for Colosseum's USA disc
(pokecolosseumws.xdelta, applied to the player's own GC6E01.iso) gives the game's data, for host/ws848.c.

Not run by the build (the header is checked in); kept to show where the numbers come from and to redo them.

The patch lays the game's 2D out on an 848-wide screen. In start.dol's data (.data, .sdata, .sdata2) it changes
halfwords: the 2D x scale lbl_80478B10 (1.0 -> 640/848, read by spriteSetEnv's sprite camera and the scissor),
the menu items' x and width (lbl_802EF0A8), the party menu's slot places (lbl_802E4E58), the window slide targets
(lbl_802E6428), full-screen sprite widths (lbl_802E7CE8), a few window places and constants. Written down here is
each changed halfword's address and new value: numbers, none of the patch's code. Its code changes (a Gecko code
loader, NOPed memsets, instruction constants) are not taken.

Usage: ws848_table.py <GC6E01.iso> <the patched iso> [out.h]
"""
import struct
import sys

# start.dol's data sections the patch changes (.data, .sdata, .sdata2). .rodata (section 9) is left out: its one
# change is the exception-vector table, made room for its code loader.
SECTIONS = (10, 11, 12)
# Left out: the field party menu's slot windows' places (lbl_802E4E58: menuPokemon's slots, right column x 297 -> 505).
# Only the party menu reads them, and it stays 4:3; written while the summary was open, the party menu coming back
# from it slid its right column to the 16:9 place (console, 2026-12-23).
LEFT_OUT = ((0x802E4E58, 0x802E4EB8),)
# and the party menu's own window (0x6b: "Choose a POKeMON", Exit), which it opens again while the summary closes:
# its Exit stayed at the right edge. Its items in the item table (menuItemBiosGetPtr's: 0x1C bytes an item, next at
# +0x18, bit 0x40 of byte 0 = the window's last; a window's first item at +4 of its 0x1C record in lbl_802E2DB8).
LEFT_OUT_WINDOWS = (0x6b,)
ITEMS, WINDOWS = 0x802EF0A8, 0x802E2DB8
# The world map (window 0xbd). The patch brings a new, wider map picture; the port must use the disc's own (640 columns),
# so its picture item keeps its width (the renderer shows it across the frame: port patch 204), and each place's
# marker (the window's 33 x 33 items) goes where its place is on the stretched picture: its centre times 848/640, in
# place of the patch's own places for its picture.
MAP_WINDOW, MAP_PICTURE = 0xbd, (640, 480)
MAP_MARKER = (33, 33)
SPRITES = 0x802E7CE8   # (lbl_802E7CE8: 0x18 bytes a sprite)


def window_items(rd, w):
    idx, seen = struct.unpack('>h', rd(WINDOWS + w * 0x1C + 4, 2))[0], set()
    while idx >= 0 and idx not in seen:
        seen.add(idx)
        item = ITEMS + idx * 0x1C
        yield item
        if rd(item, 1)[0] & 0x40:
            break
        idx = struct.unpack('>h', rd(item + 0x18, 2))[0]


# The P*DA's top bar (user, 2026-12-23, console: with the bar left at the left edge and its button prompts moved to the
# right edge, the prompts no longer sat in the bar). The bar stays 640 columns wide and goes to the middle with all
# that sits in it: every item of these windows in the bar's rows moves 104 columns, none is widened.
PDA_BAR_WINDOWS, PDA_BAR_ROWS = (0x71, 0x96, 0xa2), 78


def pda_bar_rows(data):
    """(left out ranges, own rows) for the P*DA's top bar"""
    (base, d) = data[10]
    rd = lambda a, n: d[a - base:a - base + n]
    left, own, seen = [], [], set()
    for win in PDA_BAR_WINDOWS:
        for item in window_items(rd, win):
            x, y, wd, h = struct.unpack('>4h', rd(item + 2, 8))
            if y >= PDA_BAR_ROWS or h > 100 or item in seen:
                continue
            seen.add(item)
            left += [(item + 2, item + 4), (item + 6, item + 8)]
            own.append((item + 2, x & 0xFFFF, (x + 104) & 0xFFFF))
            sprite = SPRITES + struct.unpack('>H', rd(item + 10, 2))[0] * 0x18
            if struct.unpack('>h', rd(sprite + 12, 2))[0] == 640:   # (a full-width sprite: its own 640 columns kept)
                left.append((sprite + 12, sprite + 14))
    return tuple(left), own


# The bag (windows 0x59-0x62: list, pockets, description, Use/Give/Toss, quantity) under an 848 screen: the PC's
# Deposit Items opens it over the PC (user, 2026-12-23, console: its description stood at the left edge, away from the
# list). The community patch moved only the list's items to the right edge (+208); every other item of these windows
# goes along by the same +208, so the bag is one block at the right edge as in the field (where the renderer moves it:
# host/widescreen.c, kind 2). A full-width item (the backdrop) is left to the patch.
BAG_WINDOWS = range(0x59, 0x63)


def bag_rows(data, done):
    """rows for the bag's items the patch left at the left edge (done: addresses the table already writes)"""
    (base, d) = data[10]
    rd = lambda a, n: d[a - base:a - base + n]
    own, seen = [], set()
    for win in BAG_WINDOWS:
        for item in window_items(rd, win):
            x, y, wd, h = struct.unpack('>4h', rd(item + 2, 8))
            if item in seen or item + 2 in done or abs(wd) >= 640:
                continue
            seen.add(item)
            own.append((item + 2, x & 0xFFFF, (x + 208) & 0xFFFF))
    return own


# Two pages the community patch forgot (user, 2026-12-28, console: "learn a move" in battle stood 4:3 wide in the 16:9
# picture): the moves page with a fifth, new move (0x56) and a Shadow Pokemon's info page (0x55). Their items are copies
# of the summary's moves page (0x57) and info page (0x54), only on other rows, so an item takes the place and width its
# twin with the same x, width and sprite has. TWIN_OWN: the few without a twin, by item number.
TWINS = ((0x56, 0x57), (0x55, 0x54))
TWIN_OWN = {345: (232, 597), 394: (203, 51),                     # five rows' list; "NEW"
            1392: (248, 140), 1398: (388, 32), 1402: (420, 20), 1430: (240, 169),   # the heart gauge's title, left
            1393: (440, 378),                                    # the frame from there to the right edge
            1428: (636, 195), 1429: (638, 36), 4792: (677, 36), 4793: (716, 36), 4794: (755, 36), 4795: (794, 36)}   # the gauge


def twin_rows(data, done):
    """rows for the forgotten pages' items (done: {address: 16:9 value} of the table so far)"""
    (base, d) = data[10]
    rd = lambda a, n: d[a - base:a - base + n]

    def place(item):
        x, y, wd, h, sprite = struct.unpack('>5H', rd(item + 2, 10))
        return x, wd, sprite

    own = {}
    for win, twin in TWINS:
        new = {}
        for item in window_items(rd, twin):
            x, wd, sprite = place(item)
            to = (done.get(item + 2, x), done.get(item + 6, wd))
            if new.setdefault((x, wd, sprite), to) != to:
                sys.exit('window %x: two twins disagree' % twin)
        for item in window_items(rd, win):
            x, wd, sprite = place(item)
            to = TWIN_OWN.get((item - ITEMS) // 0x1C) or new.get((x, wd, sprite))
            if not to:
                sys.exit('window %x: item %d has no twin' % (win, (item - ITEMS) // 0x1C))
            for at, was, now in ((item + 2, x, to[0]), (item + 6, wd, to[1])):
                if was != now and at not in done:
                    own[at] = (at, was, now)
    return list(own.values())


def map_rows(data):
    """(left out ranges, own rows) for the world map"""
    (base, d) = data[10]
    rd = lambda a, n: d[a - base:a - base + n]
    left, own = [], []
    for item in window_items(rd, MAP_WINDOW):
        x, y, wd, h = struct.unpack('>4h', rd(item + 2, 8))
        if (wd, h) == MAP_PICTURE:
            left.append((item + 6, item + 8))
            sprite = SPRITES + struct.unpack('>H', rd(item + 10, 2))[0] * 0x18   # (its sprite: +12 the width)
            left.append((sprite + 12, sprite + 14))
        elif (wd, h) == MAP_MARKER:
            left.append((item + 2, item + 4))
            own.append((item + 2, x & 0xFFFF, int(round((x + wd / 2) * 848 / 640 - wd / 2)) & 0xFFFF))
    return tuple(left), own


def window_ranges(data):
    (base, d) = data[10]
    rd = lambda a, n: d[a - base:a - base + n]
    out = []
    for w in LEFT_OUT_WINDOWS:
        idx, seen = struct.unpack('>h', rd(WINDOWS + w * 0x1C + 4, 2))[0], set()
        while idx >= 0 and idx not in seen:
            seen.add(idx)
            item = ITEMS + idx * 0x1C
            out.append((item, item + 0x1C))
            if rd(item, 1)[0] & 0x40:
                break
            idx = struct.unpack('>h', rd(item + 0x18, 2))[0]
    return tuple(out)


def dol_sections(iso):
    with open(iso, 'rb') as f:
        f.seek(0x420)
        dol = struct.unpack('>I', f.read(4))[0]
        f.seek(dol)
        d = f.read(0x100)
        offs = struct.unpack('>18I', d[0:72])
        addrs = struct.unpack('>18I', d[72:144])
        sizes = struct.unpack('>18I', d[144:216])
        out = {}
        for i in SECTIONS:
            f.seek(dol + offs[i])
            out[i] = (addrs[i], f.read(sizes[i]))
    return out


def table(orig, patched):
    a, b = dol_sections(orig), dol_sections(patched)
    map_left, rows = map_rows(a)
    bar_left, bar_rows = pda_bar_rows(a)
    rows += bar_rows
    left_out = LEFT_OUT + window_ranges(a) + map_left + bar_left
    for i in SECTIONS:
        (aa, da), (ab, db) = a[i], b[i]
        if aa != ab or len(da) != len(db):
            sys.exit('section %d moved: not the patch this table was made for' % i)
        for o in range(0, len(da), 2):
            if da[o:o + 2] != db[o:o + 2] and not any(lo <= aa + o < hi for lo, hi in left_out):
                rows.append((aa + o, struct.unpack('>H', da[o:o + 2])[0], struct.unpack('>H', db[o:o + 2])[0]))
    rows += bag_rows(a, set(r[0] for r in rows))
    rows += twin_rows(a, {r[0]: r[2] for r in rows})
    return sorted(rows)


def main():
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    write(table(sys.argv[1], sys.argv[2]), sys.argv[3] if len(sys.argv) > 3 else 'src/host/ws848.h')


def write(rows, out):
    lines = ['/* Made by games/ws848_table.py (see there): every halfword of start.dol\'s data a 16:9 layout of',
             ' * Colosseum\'s 2D (848 columns) changes, {address, 4:3 value, 16:9 value}. host/ws848.c (port patch',
             ' * patch 201) writes the 16:9 values while the summary, the PC or the PC box is open. */',
             '#define WS848_ROWS %d' % len(rows),
             'static const struct { u32 addr; u16 was, now; } kWs848[WS848_ROWS] = {']
    row = []
    for r in rows:
        row.append('{0x%08X,0x%04X,0x%04X}' % r)
        if len(row) == 4:
            lines.append('    ' + ', '.join(row) + ',')
            row = []
    if row:
        lines.append('    ' + ', '.join(row) + ',')
    lines.append('};')
    with open(out, 'w') as f:
        f.write('\n'.join(lines) + '\n')
    print('%s: %d halfwords' % (out, len(rows)))


if __name__ == '__main__':
    main()
