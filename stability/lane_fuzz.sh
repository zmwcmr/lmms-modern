#!/bin/bash
# Lane F: headless fuzzing (project XML, numeric attributes, sample files).
LANE=fuzz
source "$(dirname "$0")/lib.sh"
export LMMS_STRESS_CACHE_SEED="$ROOT/stability/cache-seed"
cd "$ROOT" || exit 1

run_fuzz() { # $1=script $2=cases $3=timeout $4=seed
  local script=$1 cases=$2 tmo=$3 seed=$4 rid out rc
  rid="fz-$script-$seed"
  out="$LOG/fuzz-$script-$seed.log"
  timeout $((cases * (tmo + 5) + 300)) "$PY" "tests/stress/$script.py" \
      --build build-release --cases "$cases" --seed-start "$seed" \
      --timeout "$tmo" --run-id "$rid" > "$out" 2>&1
  rc=$?
  if [ $rc -ne 0 ]; then
    note_fail "$script seed=$seed rc=$rc ($out)"
    grep -E " (fail|crash|timeout|sanitizer) " "$out" | head -20 >> "$FAIL"
  fi
  lane_log "$script seed=$seed rc=$rc $(grep -cE ' pass ' "$out" 2>/dev/null) pass-lines"
}

while [ ! -f "$STOP" ]; do
  s=$(( 500000 + $(date +%s) % 100000 ))
  run_fuzz fuzz_xml     300 120 "$s"
  [ -f "$STOP" ] && break
  run_fuzz fuzz_numbers 150 120 "$s"
  [ -f "$STOP" ] && break
  run_fuzz fuzz_samples 150 60 "$s"
  [ -f "$STOP" ] && break

  # Project load/save round-trips on the bundled demo projects.
  for p in "data/projects/shorties/Crunk(Demo).mmp" data/projects/shorties/DirtyLove.mmpz; do
    [ -f "$STOP" ] && break
    bin=$(ls build-release/tests/stress/LmmsRoundTrip 2>/dev/null | head -1)
    [ -z "$bin" ] && break
    out="$LOG/roundtrip-$(basename "$p").log"
    QT_QPA_PLATFORM=offscreen timeout 600 "$bin" "$p" /tmp/opencode/rt1.mmp /tmp/opencode/rt2.mmp 50 \
        >> "$out" 2>&1
    rc=$?
    [ $rc -ne 0 ] && note_fail "roundtrip $p rc=$rc ($out)"
  done
  lane_log "cycle done"
  touch "$ROOT/stability/heartbeat-fuzz"
done
