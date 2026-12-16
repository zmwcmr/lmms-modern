#!/bin/bash
# Lane R: render-path stress. One cycle walks the generated project corpus
# (stress profiles), the fuzzers (project XML, numeric attributes, sample
# decoding), the demo-project round-trips and the audio/editor race harness.
#
# These used to run as three independent lanes; they are all render-path tests
# that compete for the same cores, so one lane keeps the matrix simple and
# leaves headroom for the sanitizer and plugin lanes.
LANE=render
source "$(dirname "$0")/lib.sh"
export LMMS_STRESS_CACHE_SEED="$ROOT/stability/cache-seed"
cd "$ROOT" || exit 1

run_one() { # $1=profile $2=cases $3=timeout $4=seedbase $5=runid
  local prof=$1 cases=$2 tmo=$3 seed=$4 rid=$5 out
  out="$LOG/render-$rid.log"
  timeout $((tmo * cases + 600)) "$PY" tests/stress/run.py --build build-release \
      --profile "$prof" --cases "$cases" --seed-start "$seed" \
      --plugin-ratio 0 --timeout "$tmo" --run-id "$rid" > "$out" 2>&1
  local rc=$?
  if [ $rc -ne 0 ]; then
    note_fail "stress $rid rc=$rc ($out)"
    grep -E " (fail|crash|timeout|sanitizer) " "$out" | head -20 >> "$FAIL"
  fi
  lane_log "stress $rid rc=$rc $(grep -E '"total"|"by_status"' -A3 "$out" | tr -d '\n ' | head -c 200)"
  touch "$ROOT/stability/heartbeat-render"
}

run_fuzz() { # $1=script $2=cases $3=timeout $4=seed
  local script=$1 cases=$2 tmo=$3 seed=$4 rid out rc
  rid="fz-$script-$seed"
  out="$LOG/render-$script-$seed.log"
  timeout $((cases * (tmo + 5) + 300)) "$PY" "tests/stress/$script.py" \
      --build build-release --cases "$cases" --seed-start "$seed" \
      --timeout "$tmo" --run-id "$rid" > "$out" 2>&1
  rc=$?
  if [ $rc -ne 0 ]; then
    note_fail "$script seed=$seed rc=$rc ($out)"
    grep -E " (fail|crash|timeout|sanitizer) " "$out" | head -20 >> "$FAIL"
  fi
  lane_log "$script seed=$seed rc=$rc $(grep -cE ' pass ' "$out" 2>/dev/null) pass-lines"
  touch "$ROOT/stability/heartbeat-render"
}

while [ ! -f "$STOP" ]; do
  base=$(( 200000 + $(date +%s) % 100000 ))

  # Generated-project corpus, smallest to largest.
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

  out="$LOG/render-replay-$base.log"
  timeout 900 "$PY" tests/stress/run.py --build build-release --replay \
      --run-id "replay-$base" > "$out" 2>&1
  rc=$?
  [ $rc -ne 0 ] && { note_fail "replay-$base rc=$rc ($out)"; grep -E " (fail|crash|timeout|sanitizer) " "$out" | head -20 >> "$FAIL"; }
  lane_log "replay-$base rc=$rc"
  touch "$ROOT/stability/heartbeat-render"
  [ -f "$STOP" ] && break

  # Malformed project/sample fuzzing.
  s=$(( 500000 + $(date +%s) % 100000 ))
  run_fuzz fuzz_xml     300 30 "$s"
  [ -f "$STOP" ] && break
  run_fuzz fuzz_numbers 150 30 "$s"
  [ -f "$STOP" ] && break
  run_fuzz fuzz_samples 150 20 "$s"
  [ -f "$STOP" ] && break

  # Project load/save round-trips on the bundled demo projects.
  for p in "data/projects/shorties/Crunk(Demo).mmp" data/projects/shorties/DirtyLove.mmpz; do
    [ -f "$STOP" ] && break
    bin=build-release/tests/LmmsRoundTrip
    if [ ! -x "$bin" ]; then
      note_fail "roundtrip executable missing: $bin"
      break
    fi
    out="$LOG/render-roundtrip-$(basename "$p").log"
    LMMS_PLUGIN_DIR="$ROOT/build-release/plugins" QT_QPA_PLATFORM=offscreen \
        LADSPA_PATH="$ROOT/build-release/plugins/ladspa${LADSPA_PATH:+:$LADSPA_PATH}" \
        timeout 600 "$bin" "$p" "$LOG/rt1.mmp" "$LOG/rt2.mmp" 50 \
        >> "$out" 2>&1
    rc=$?
    [ $rc -ne 0 ] && note_fail "roundtrip $p rc=$rc ($out)"
  done
  [ -f "$STOP" ] && break

  # Audio-thread vs editor-thread races on the release build.
  for mode in audio-model audio-editor automation mixer; do
    [ -f "$STOP" ] && break
    out="$LOG/render-concurrency-$mode-$base.log"
    timeout 300 "$PY" tests/stress/concurrency/run_concurrency.py --build build-release \
        --mode "$mode" --seconds 45 --run-id "conc-$mode-$base" > "$out" 2>&1
    rc=$?
    [ $rc -ne 0 ] && { note_fail "concurrency $mode rc=$rc ($out)"; tail -20 "$out" >> "$FAIL"; }
    lane_log "concurrency $mode rc=$rc"
    touch "$ROOT/stability/heartbeat-render"
  done

  lane_log "cycle done"
  touch "$ROOT/stability/heartbeat-render"
done
