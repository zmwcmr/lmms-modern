#!/bin/bash
# Lane C: audio-thread vs editor-thread mutation stress (non-TSAN build).
LANE=concurrency
source "$(dirname "$0")/lib.sh"
cd "$ROOT" || exit 1
BIN=""
for cand in build-release/tests/stress/StressConcurrency; do
  [ -x "$cand" ] && BIN=$cand && break
done
if [ -z "$BIN" ]; then
  lane_log "StressConcurrency not built yet; waiting"
  while [ -z "$BIN" ] && [ ! -f "$STOP" ]; do
    sleep 60
    for cand in build-release/tests/stress/StressConcurrency; do
      [ -x "$cand" ] && BIN=$cand && break
    done
  done
fi
[ -z "$BIN" ] && exit 0

while [ ! -f "$STOP" ]; do
  for mode in audio-model audio-editor automation mixer; do
    [ -f "$STOP" ] && break
    s=$(date +%s)
    out="$LOG/concurrency-$mode-$s.log"
    timeout 300 "$PY" tests/stress/concurrency/run_concurrency.py --build build-release \
        --mode "$mode" --seconds 60 --run-id "conc-$mode-$s" > "$out" 2>&1
    rc=$?
    [ $rc -ne 0 ] && { note_fail "concurrency $mode rc=$rc ($out)"; tail -20 "$out" >> "$FAIL"; }
    lane_log "concurrency $mode rc=$rc"
  done
  touch "$ROOT/stability/heartbeat-concurrency"
done
