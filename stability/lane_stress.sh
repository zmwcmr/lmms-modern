#!/bin/bash
# Lane S: random project render cycles (release build).
LANE=stress
source "$(dirname "$0")/lib.sh"
export LMMS_STRESS_CACHE_SEED="$ROOT/stability/cache-seed"
cd "$ROOT" || exit 1

run_one() { # $1=profile $2=cases $3=timeout $4=seedbase $5=runid
  local prof=$1 cases=$2 tmo=$3 seed=$4 rid=$5 out
  out="$LOG/stress-$rid.log"
  timeout $((tmo * cases + 600)) "$PY" tests/stress/run.py --build build-release \
      --profile "$prof" --cases "$cases" --seed-start "$seed" \
      --plugin-ratio 0 --timeout "$tmo" --run-id "$rid" > "$out" 2>&1
  local rc=$?
  if [ $rc -ne 0 ]; then
    note_fail "stress $rid rc=$rc ($out)"
    grep -E " (fail|crash|timeout|sanitizer) " "$out" | head -20 >> "$FAIL"
  fi
  lane_log "$rid rc=$rc $(grep -E '"total"|"by_status"' -A3 "$out" | tr -d '\n ' | head -c 200)"
}

while [ ! -f "$STOP" ]; do
  base=$(( 200000 + $(date +%s) % 100000 ))
  run_one tiny     100 180 "$((base + 0))"    "s-tiny-$base"
  [ -f "$STOP" ] && break
  run_one small    50  240 "$((base + 1000))" "s-small-$base"
  [ -f "$STOP" ] && break
  run_one medium   25  300 "$((base + 2000))" "s-medium-$base"
  [ -f "$STOP" ] && break
  run_one large    8   360 "$((base + 3000))" "s-large-$base"
  [ -f "$STOP" ] && break
  run_one extreme  4   420 "$((base + 4000))" "s-extreme-$base"
  [ -f "$STOP" ] && break
  out="$LOG/replay-$base.log"
  timeout 900 "$PY" tests/stress/run.py --build build-release --replay \
      --run-id "replay-$base" > "$out" 2>&1
  rc=$?
  [ $rc -ne 0 ] && { note_fail "replay-$base rc=$rc ($out)"; grep -E " (fail|crash|timeout|sanitizer) " "$out" | head -20 >> "$FAIL"; }
  lane_log "replay-$base rc=$rc"
  touch "$ROOT/stability/heartbeat-stress"
done
