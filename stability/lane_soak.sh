#!/bin/bash
# Lane K: single-process soak (load-render-save loops, RSS/FD/thread drift).
LANE=soak
source "$(dirname "$0")/lib.sh"
cd "$ROOT" || exit 1
BIN=""
for cand in build-release/tests/stress/SingleProcessSoak; do
  [ -x "$cand" ] && BIN=$cand && break
done
if [ -z "$BIN" ]; then
  lane_log "SingleProcessSoak not built yet; waiting"
  while [ -z "$BIN" ] && [ ! -f "$STOP" ]; do
    sleep 60
    for cand in build-release/tests/stress/SingleProcessSoak; do
      [ -x "$cand" ] && BIN=$cand && break
    done
  done
fi
[ -z "$BIN" ] && exit 0

while [ ! -f "$STOP" ]; do
  rid="soak-$(date +%Y%m%d%H%M)"
  out="$LOG/soak-$rid.log"
  timeout 4200 "$PY" tests/stress/soak/soak.py --build build-release \
      --project "data/projects/shorties/Crunk(Demo).mmp" \
      --hours 1.1 --chunk-minutes 32 --mix load-render-save \
      --rss-limit-mb 2048 --run-id "$rid" > "$out" 2>&1
  rc=$?
  [ $rc -ne 0 ] && { note_fail "soak $rid rc=$rc ($out)"; tail -20 "$out" >> "$FAIL"; }
  lane_log "soak $rid rc=$rc"
  touch "$ROOT/stability/heartbeat-soak"
done
