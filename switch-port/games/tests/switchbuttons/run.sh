#!/bin/sh
# Gate test for the Switch buttons in the games' menu pictures (port patch 210): the table and the painting.
set -e
H=$(cd "$(dirname "$0")" && pwd)
O=${TMPDIR:-/tmp}/switchbuttons-test.$$
g++ -std=c++17 -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined -Wall -o "$O" "$H/test.cpp"
"$O"
SMS_GX_SWITCH_BUTTONS=0 "$O" off
rm -f "$O"
