#!/bin/bash
# Lane G: offscreen GUI startup/load/quit cycles.
LANE=gui
source "$(dirname "$0")/lib.sh"
export LMMS_STRESS_CACHE_SEED="$ROOT/stability/cache-seed"
cd "$ROOT" || exit 1

while [ ! -f "$STOP" ]; do
  s=$(( 700000 + $(date +%s) % 100000 ))
  out="$LOG/gui-smoke-$s.log"
  timeout 1800 "$PY" tests/stress/gui_smoke.py --build build-release \
      --cases 30 --seed-start "$s" --profile tiny --plugin-ratio 0 \
      --settle 3 --timeout 20 --run-id "gui-$s" > "$out" 2>&1
  rc=$?
  [ $rc -ne 0 ] && { note_fail "gui_smoke $s rc=$rc ($out)"; grep -E " (fail|crash|timeout|sanitizer) " "$out" | head -20 >> "$FAIL"; }
  lane_log "gui_smoke $s rc=$rc"

  out="$LOG/gui-noproj-$s.log"
  timeout 600 "$PY" tests/stress/gui_smoke.py --build build-release \
      --cases 8 --seed-start "$s" --no-project --settle 2 --timeout 15 \
      --run-id "guinp-$s" > "$out" 2>&1
  rc=$?
  [ $rc -ne 0 ] && note_fail "gui_smoke(no-project) $s rc=$rc ($out)"
  lane_log "gui_noproj $s rc=$rc"

  # MIDI import through the GUI (offscreen).
  out="$LOG/gui-import-$s.log"
  timeout 900 "$PY" tests/stress/imports/import_runner.py --build build-release \
      --cases 12 --timeout 20 --run-id "gui-imp-$s" > "$out" 2>&1
  rc=$?
  [ $rc -ne 0 ] && { note_fail "gui imports $s rc=$rc ($out)"; tail -8 "$out" >> "$FAIL"; }
  lane_log "gui_imports $s rc=$rc"

  # In-process scenarios, if the helper has been built.
  if [ -x build-release/tests/stress/GuiStress ]; then
    out="$LOG/gui-scenarios-$s.log"
    timeout 1800 "$PY" tests/stress/gui/gui_scenarios.py --build build-release \
        --run-id "guisc-$s" > "$out" 2>&1
    rc=$?
    [ $rc -ne 0 ] && note_fail "gui_scenarios $s rc=$rc ($out)"
    lane_log "gui_scenarios $s rc=$rc"
  fi
  touch "$ROOT/stability/heartbeat-gui"
done
