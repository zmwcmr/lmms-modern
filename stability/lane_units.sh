#!/bin/bash
# Lane U: repeated ctest cycles (release build).
LANE=units
source "$(dirname "$0")/lib.sh"
cd "$ROOT" || exit 1
round=0
while [ ! -f "$STOP" ]; do
  round=$((round + 1))
  out="$LOG/units-round-$round.log"
  env -u DISPLAY -u WAYLAND_DISPLAY QT_QPA_PLATFORM=offscreen timeout 2400 \
      ctest --test-dir build-release/tests -j6 \
      --output-on-failure --timeout 300 > "$out" 2>&1
  rc=$?
  if [ $rc -ne 0 ]; then
    note_fail "units round $round rc=$rc ($out)"
    grep -E "Failed|\*\*\*" "$out" | head -20 >> "$FAIL"
  fi
  lane_log "round $round rc=$rc $(grep -E 'tests passed|tests failed' "$out" | tail -1)"
  touch "$ROOT/stability/heartbeat-units"
  [ -f "$STOP" ] && break
  sleep 240
done
