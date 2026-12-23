#!/bin/bash
# Run one of lou-lib's tools (manifest.py, build-matrix.sh, release-candidate.sh, ...) on this
# base. The tools live once, in lou-lib/tools, at the lou-lib this base pins.
#
#   tools/lou-tool.sh <tool> [args ...]       e.g. tools/lou-tool.sh build-matrix.sh -n
#
# lou-lib is found as tools/lou-tests.sh finds it: $LOU_LIB, else the `[lou] lib = symlink://<path>`
# in platformio.local.ini, else the library PlatformIO installed for env:native
# (.pio/libdeps/native/lou, installed if missing). The tool runs in the caller's directory with
# LOU_BASE set to this base (unless set already), so relative arguments keep their meaning.
# Exit 2 when no lou-lib or no such tool is found; otherwise the tool's own exit status.
set -euo pipefail
BASE="$(cd "$(dirname "$0")/.." && pwd)"
TOOL="${1:?usage: tools/lou-tool.sh <tool> [args ...]}"
shift

LIB="${LOU_LIB:-}"
if [ -z "$LIB" ]; then
  LIB=$(sed -n 's|^[[:space:]]*lib = symlink://||p' "$BASE/platformio.local.ini" 2>/dev/null | head -1 || true)
  [ -z "$LIB" ] || LIB=$(cd "$BASE" && cd "$LIB" && pwd)
fi
if [ -z "$LIB" ]; then
  LIB="$BASE/.pio/libdeps/native/lou"
  [ -d "$LIB" ] || (cd "$BASE" && pio pkg install -e native >/dev/null)
fi
[ -f "$LIB/tools/$TOOL" ] || { echo "no tool $TOOL in $LIB/tools" >&2; exit 2; }

export LOU_BASE="${LOU_BASE:-$BASE}" LOU_LIB="$LIB"
case "$TOOL" in
  *.py) exec "${PYTHON:-python3}" "$LIB/tools/$TOOL" "$@" ;;
  *)    exec bash "$LIB/tools/$TOOL" "$@" ;;
esac
