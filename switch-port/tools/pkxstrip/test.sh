#!/bin/sh
# why: pkxstrip's tests. Always the gate test on synthetic models (test_pkxstrip.py, no game data, under a second);
# with a models folder (the PC launcher's usum-models/models) also every model there: stripped into a scratch mirror,
# then verify.py's proof (same length, bytes changed only in display lists, same triangles per PObj by our reader and,
# when the PC launcher's build-tools python and addon are found, by the addon's own importer; with gcc and node by
# the Switch launcher's dexhsd.c too) and the vertex counts.
#
#   switch-port/tools/pkxstrip/test.sh [<models folder> [<scratch folder>]]
set -e
H=$(cd "$(dirname "$0")" && pwd)
python3 "$H/test_pkxstrip.py"
[ -n "$1" ] || exit 0
MODELS=$1
OUT=${2:-${TMPDIR:-/tmp}/pkxstrip-test}
python3 "$H/pkxstrip.py" --tree "$MODELS" "$OUT"
DATA=$(dirname "$(dirname "$MODELS")")            # (usum-models/models -> the launcher's data folder)
PY=$(ls -d "$DATA"/build-tools/*/env/bin/python3 2>/dev/null | head -n 1)
ADDON=$(dirname "$MODELS")/addon
STUBS=$H/../../../scripts/3ds2pkx/stubs
if [ -x "$PY" ] && [ -d "$ADDON" ] && [ -d "$STUBS" ]; then
  PYTHONPATH=$STUBS "$PY" "$H/verify.py" "$MODELS" "$OUT" --addon "$ADDON"
else
  echo "(no build-tools python or addon beside $MODELS: our reader only)"
  python3 "$H/verify.py" "$MODELS" "$OUT"
fi
if command -v gcc >/dev/null && command -v node >/dev/null; then
  sh "$H/dexhsd-check.sh" --tree "$MODELS" "$OUT"   # (the Switch launcher's own reader, dexhsd.c)
else
  echo "(no gcc or node: dexhsd-check.sh left out)"
fi
