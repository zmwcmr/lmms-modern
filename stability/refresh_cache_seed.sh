#!/bin/bash
# Rebuild the warm plugin-scan cache used by every isolated stress case.
# A rebuild changes the app identity, which invalidates the cached scan and
# makes each fresh case pay the 20-30 s cold scan (and miss tight timeouts).
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
TMP=$(mktemp -d /tmp/opencode/cache-seed-XXXXXX)
trap 'rm -rf "$TMP"' EXIT
mkdir -p "$TMP"/{home,config,data,cache}
QT_QPA_PLATFORM=offscreen HOME="$TMP/home" \
	XDG_CONFIG_HOME="$TMP/config" XDG_DATA_HOME="$TMP/data" \
	XDG_CACHE_HOME="$TMP/cache" \
	"$ROOT/build-release/lmms" render "$ROOT/tests/emptyproject.mmp" \
	-o "$TMP/out.wav" -f wav > /dev/null 2>&1 || true
rm -rf "$ROOT/stability/cache-seed"
cp -r "$TMP/cache" "$ROOT/stability/cache-seed"
echo "cache seed refreshed: $(du -sh "$ROOT/stability/cache-seed" | cut -f1)"
