#!/bin/bash
# Put lou-lib's host suites and their data into this base's test/, where `pio test` finds them.
# lou-lib's test/ is the only copy; the one here is git-ignored and replaced on every run.
#
#   tools/lou-tests.sh [lou-lib checkout]
#
# Default: $LOU_LIB, else the `[lou] lib = symlink://<path>` in platformio.local.ini, else the library
# PlatformIO installed for env:native (.pio/libdeps/native/lou, installed if missing).
# Exit 2 when no lou-lib is found, 1 when a target here is tracked or not git-ignored.
set -euo pipefail
cd "$(dirname "$0")/.."

LIB="${1:-${LOU_LIB:-}}"
if [ -z "$LIB" ]; then
  LIB=$(sed -n 's|^[[:space:]]*lib = symlink://||p' platformio.local.ini 2>/dev/null | head -1 || true)
fi
if [ -z "$LIB" ]; then
  LIB=.pio/libdeps/native/lou
  [ -d "$LIB" ] || pio pkg install -e native >/dev/null
fi
[ -d "$LIB/test" ] || { echo "no lou-lib test/ at $LIB" >&2; exit 2; }

# A path here may only be replaced if git ignores it and does not track it.
ours() {
  if git ls-files --error-unmatch -- "$1" >/dev/null 2>&1 || ! git check-ignore -q -- "$1"; then
    echo "$1 is tracked or not git-ignored here; refusing to replace it" >&2
    exit 1
  fi
}

n=0
for src in "$LIB"/test/test_*/ "$LIB"/test/stubs/; do
  dst=test/$(basename "$src")
  ours "$dst/"
  rm -rf "$dst"
  cp -R "$src" "$dst"
  n=$((n + 1))
done
mkdir -p test/data
for src in "$LIB"/test/data/*; do
  dst=test/data/$(basename "$src")
  ours "$dst"
  cp "$src" "$dst"
  n=$((n + 1))
done
echo "lou-tests: $n suites, stubs and data files from $LIB"
