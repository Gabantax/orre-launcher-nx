#!/bin/sh
# Gate test, on the PC: the in-game screens in the Orre Launcher's look (games/src/host/orrelook.h, orrepanel.[ch],
# orresettings.h, orrequit.h, orresaves.h; port patches 142/n/o/p). Three checks:
#  1. the look's numbers are still the launcher's (launcher/src/host/ui/skin.h, launcher.c font sizes)
#  2. Settings, Quit and the save list, built as the Switch builds them (harness.c, stubs.c), for Colosseum and XD:
#     where the look puts things, the sounds, the draw time; PANELS_OUT=<dir> writes each screen as a PNG
#     (PANELS_BACKDROP=<P6 .ppm>: a picture of the game behind)
#  3. the PC builds the same code as before: each patched file preprocessed without __SWITCH__, with and without the
#     Orre look patches, token for token
# $1: the patched tree (default: Colosseum's, after a build or games/prepare.py).
set -e
D=$(cd "$(dirname "$0")" && pwd)
G=$(cd "$D/../.." && pwd)
TREE=${1:-$G/work/colosseum/tree}
SKIN=$G/../launcher/src/host/ui/skin.h
LNC=$G/../launcher/src/host/launcher.c
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
fail=0

# 1. the numbers
look() { sed -n "s/^#define $1 \([0-9a-fA-Fx]*\)U.*/\1/p" "$G/src/host/orrelook.h"; }
skin() { sed -n "s/^#define $1 \([0-9a-fA-Fx]*\)U.*/\1/p" "$SKIN"; }
for pair in ORRE_GOLD:NUI_GOLD ORRE_GOLD_LIGHT:NUI_GOLD_LIGHT ORRE_GREY:NUI_GREY ORRE_DIM:NUI_DIM; do
    a=$(look "${pair%%:*}"); b=$(skin "${pair##*:}")
    [ -n "$a" ] && [ "$a" = "$b" ] || { echo "FAIL: ${pair%%:*} is '$a', the launcher's ${pair##*:} '$b'"; fail=1; }
done
grep -q "^#define NUI_FOCUS_LINE $(sed -n 's/^#define ORRE_FOCUS_LINE \([0-9]*\).*/\1/p' "$G/src/host/orrelook.h")\$" "$SKIN" || { echo "FAIL: the focus line's height differs from skin.h"; fail=1; }
grep -q "NUI_HINT_MID $(sed -n 's/^#define ORRE_HINT_MID \([0-9.]*\)f.*/\1/p' "$G/src/host/orrelook.h")f" "$SKIN" || { echo "FAIL: the foot line's place differs from skin.h"; fail=1; }
grep -q "{0, NUI_GOLD, NUI_GOLD_LIGHT, $(sed -n 's/^#define ORRE_LINE \(0x[0-9a-f]*\)U.*/\1/p' "$G/src/host/orrelook.h"), " "$SKIN" || { echo "FAIL: the rows' line colour differs from skin.h"; fail=1; }
grep -q "0xf2f2f4" "$SKIN" && grep -q "ORRE_KEY_FACE 0xf2f2f4U" "$G/src/host/orrelook.h" || { echo "FAIL: the buttons' face differs from skin.h"; fail=1; }
sizes=$(sed -n 's/.*font_size\[NFONTS\] = {\([0-9, ]*\)}.*/\1/p' "$LNC" | tr -d ' ')
ours=$(for f in TINY SMALL BODY LABEL H2 PLAY H1; do sed -n "s/^#define ORRE_F_$f \([0-9]*\)\.0f/\1/p" "$G/src/host/orrelook.h"; done | paste -sd,)
[ "$sizes" = "$ours" ] || { echo "FAIL: the font sizes are $ours, the launcher's $sizes"; fail=1; }
grep -q "ui_list = (UiListPlace){0, 84, 1112, 116, 52}" "$G/../launcher/src/host/ui/home.h" || { echo "FAIL: the launcher's Settings list moved (home.h nui_settings): orrelook.h ORRE_LIST_*"; fail=1; }
[ $fail = 0 ] && echo "look: the launcher's numbers"

# 2. the screens, both games
for xd in 0 1; do
    ${CC:-cc} -std=gnu11 -O1 -g -Wall -Wno-unused-function -Wno-unused-variable -Wno-unused-but-set-variable -fsanitize=address,undefined \
        -D__SWITCH__ -D_GNU_SOURCE -DCOLO_XD=$xd -I"$D/include" -I"$D" -I"$G/src/host" -I"$TREE/host" -I"$TREE" -I"$TREE/ext/port_headers" -I"$TREE/ext" \
        -Wa,-I"$TREE/ext/inter" -o "$T/panels$xd" "$D/harness.c" "$D/stubs.c" "$TREE/host/settingsmenu.c" "$TREE/host/quitmenu.c" \
        "$TREE/host/saveslots.c" "$G/src/host/orrepanel.c" "$G/src/host/shaderpage.c" "$G/src/host/i18n.c" -lm 2>"$T/cc$xd" || { cat "$T/cc$xd"; exit 1; }
    if [ -n "$PANELS_OUT" ]; then mkdir -p "$PANELS_OUT/$( [ $xd = 1 ] && echo xd || echo colosseum)"; fi
    PANELS_OUT=${PANELS_OUT:+$PANELS_OUT/$( [ $xd = 1 ] && echo xd || echo colosseum)} COLO_UI_LANGUAGE= "$T/panels$xd" || fail=1
done

# 3. the PC's code unchanged: the Orre look patches undone on a copy, both preprocessed without __SWITCH__
for f in host/settingsmenu.c host/quitmenu.c host/saveslots.c host/exppanel.c host/gamecornerui.h host/pad.cpp \
         ext/sms_gx/src/gx_game_panel.cpp ext/sms_gx/src/gx_render.cpp ext/sms_gx/src/gx_internal.h ext/sms_gx/src/gx_overlay.cpp \
         ext/sms_gx/src/gx_shader.cpp ext/sms_gx/src/gx_warp_menu.cpp ext/sms_gx/src/gx_ext_overlay.cpp host/settings.c \
         ext/sms_gx/src/gx_settings.cpp ext/sms_gx/src/gx_cheat_menu.cpp host/cheathooks.c host/xd/cheathooks.c; do
    mkdir -p "$T/pc/$(dirname "$f")"; cp "$TREE/$f" "$T/pc/$f"
    for p in $(ls -r "$G"/port-patches/133[k-z]*.patch 2>/dev/null); do
        grep -q "^+++ b/$f" "$p" || continue
        python3 "$D/pick.py" "$p" "$f" > "$T/one.patch"
        patch -s -R "$T/pc/$f" < "$T/one.patch" || { echo "FAIL: $(basename "$p") does not undo on $f"; fail=1; }
    done
    # (the file's own code: its #includes left out, both alike, so no header of the PC's is needed here)
    pp() { grep -v '^[[:space:]]*#[[:space:]]*include' "$1" | ${CXX:-c++} -E -P -nostdinc -x "$( case $f in *.cpp|*.h) echo c++;; *) echo c;; esac)" -D_GNU_SOURCE - 2>/dev/null | grep -v '^[[:space:]]*$' || true; }
    pp "$TREE/$f" > "$T/now"; pp "$T/pc/$f" > "$T/before"
    if [ "$(wc -l < "$T/now")" -lt 50 ]; then echo "FAIL: $f did not preprocess"; fail=1
    elif ! cmp -s "$T/now" "$T/before"; then echo "FAIL: the PC's $f changed:"; diff "$T/before" "$T/now" | head -20; fail=1
    else echo "pc: $f as before ($(wc -l < "$T/now") lines)"; fi
done
# 4. asked for (2026-12-20): the cheat and warp menus in the look, in the Switch's buttons ("Open" is the co-op room's
# state in the language file: the warp menu says Select)
for f in ext/sms_gx/src/gx_cheat_menu.cpp ext/sms_gx/src/gx_warp_menu.cpp; do
    sw=$(grep -v '^[[:space:]]*#[[:space:]]*include' "$TREE/$f" | ${CXX:-c++} -E -P -nostdinc -x c++ -D__SWITCH__ - 2>/dev/null)
    echo "$sw" | grep -q 'orre_hints_switch' && ! echo "$sw" | grep -q '"A  Open' && echo "$sw" | grep -q 'orre_sound' \
        || { echo "FAIL: the Switch's $f is not in the Orre look with its buttons and sounds"; fail=1; }
done
#    (earlier the same day:) the performance panel has no gold line; no keyboard keys named in what the Switch shows
grep '^+' "$G"/port-patches/146-sms-gx-switch-orre-perf-panel.patch | grep -q 'ORRE_GOLD' && { echo "FAIL: the performance panel has a gold line again"; fail=1; }
for f in host/settings.c ext/sms_gx/src/gx_settings.cpp ext/sms_gx/src/gx_cheat_menu.cpp ext/sms_gx/src/gx_warp_menu.cpp; do
    grep -v '^[[:space:]]*#[[:space:]]*include' "$TREE/$f" | ${CXX:-c++} -E -P -nostdinc -x c++ -D__SWITCH__ - 2>/dev/null | grep -qE 'F11|F9|F8|Alt\+Enter|Alt and Enter|backtick|Esc\b|Enter\b' \
        && { echo "FAIL: the Switch's $f names a keyboard key"; fail=1; } || echo "switch: $f names no keyboard key"
done
#    (2026-12-27) no Fullscreen row: on the Switch it enlarged the window past the picture
grep -v '^[[:space:]]*#[[:space:]]*include' "$TREE/host/settings.c" | ${CC:-cc} -E -P -nostdinc -x c -D__SWITCH__ - 2>/dev/null > "$T/sw"
if grep -q '"brightness"' "$T/sw" && ! grep -qE '"(fullscreen|fullscreenMode|exclusiveResolution|display|vsync)", "' "$T/sw"; then echo "switch: no Fullscreen, monitor or V-Sync row"
else echo "FAIL: the Switch's Settings have a Fullscreen, monitor or V-Sync row"; fail=1; fi
[ $fail = 0 ] && echo "PASS: panels" || { echo "FAIL: panels"; exit 1; }
