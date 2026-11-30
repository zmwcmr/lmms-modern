#!/bin/bash
# Lane A: AddressSanitizer unit tests + fuzzing + soak on the ASan build.
LANE=asan
source "$(dirname "$0")/lib.sh"
export LMMS_STRESS_CACHE_SEED="$ROOT/stability/cache-seed"
cd "$ROOT" || exit 1

# Wait for the sanitizer build to appear (started separately).
while [ ! -x build-asan/lmms ] && [ ! -f "$STOP" ]; do sleep 60; done
[ -f "$STOP" ] && exit 0

export ASAN_OPTIONS="detect_leaks=1:abort_on_error=1:strict_string_checks=1:check_initialization_order=1"
export LSAN_OPTIONS="suppressions=$ROOT/tests/stress/lsan.supp:print_suppressions=0"
export UBSAN_OPTIONS="print_stacktrace=1:halt_on_error=0"

round=0
while [ ! -f "$STOP" ]; do
  round=$((round + 1))
  # Vst2CrashTest needs its own host-process setup; SfizzPlayerViewTest
  # intentionally leaves the upstream GUI singleton alive (LSan noise), so it
  # is covered by the release ctest and the ASan GUI smoke instead.
  out="$LOG/asan-units-$round.log"
  env -u DISPLAY -u WAYLAND_DISPLAY QT_QPA_PLATFORM=offscreen timeout 3600 \
      ctest --test-dir build-asan/tests -j4 \
      --output-on-failure --timeout 600 -E "Vst2CrashTest|SfizzPlayerViewTest" > "$out" 2>&1
  rc=$?
  [ $rc -ne 0 ] && { note_fail "asan units round $round rc=$rc ($out)"; grep -E "Failed|ERROR: |SUMMARY: " "$out" | head -20 >> "$FAIL"; }
  lane_log "units round $round rc=$rc"

  s=$(( 900000 + $(date +%s) % 90000 ))
  for spec in "fuzz_xml 120 45" "fuzz_numbers 80 180" "fuzz_samples 80 60"; do
    set -- $spec
    out="$LOG/asan-$1-$s.log"
    timeout 3600 "$PY" "tests/stress/$1.py" --build build-asan --cases "$2" \
        --seed-start "$s" --timeout "$3" --run-id "asan-$1-$s" > "$out" 2>&1
    rc=$?
    [ $rc -ne 0 ] && { note_fail "asan $1 $s rc=$rc ($out)"; grep -E " (fail|crash|timeout|sanitizer) |ERROR: " "$out" | head -20 >> "$FAIL"; }
    lane_log "asan $1 $s rc=$rc"
    [ -f "$STOP" ] && break
  done

  # Memory-check LADSPA/VST3/LV2 effects (in-process LADSPA is the most
  # likely place for ownership bugs). Three effects per cycle, rotating.
  out="$LOG/asan-sfizz-$s.log"
  timeout 1800 "$PY" tests/stress/features/sfizz_stress.py --build build-asan \
      --cases 4 --timeout 300 --run-id "asan-sfizz-$s" > "$out" 2>&1
  rc=$?
  [ $rc -ne 0 ] && { note_fail "asan sfizz $s rc=$rc ($out)"; grep -E " (fail|crash|timeout|sanitizer) " "$out" | head -10 >> "$FAIL"; }
  lane_log "asan sfizz $s rc=$rc"

  out="$LOG/asan-sfizz-real-$s.log"
  timeout 2400 "$PY" tests/stress/features/sfizz_real.py --build build-asan \
      --cases 3 --offset "$s" --timeout 900 --repeat-determinism 0 \
      --run-id "asan-sfizz-real-$s" > "$out" 2>&1
  rc=$?
  [ $rc -ne 0 ] && { note_fail "asan sfizz real $s rc=$rc ($out)"; grep -E " (fail|crash|timeout|sanitizer) " "$out" | head -10 >> "$FAIL"; }
  lane_log "asan sfizz real $s rc=$rc"

  out="$LOG/asan-effects-$s.log"
  offset=$(( (s / 100) % 273 ))
  timeout 1800 "$PY" tests/stress/plugins/probe_effects.py --build build-asan \
      --include-optional --max-effects 3 --effect-offset "$offset" \
      --timeout 240 --run-id "asan-effects-$s" > "$out" 2>&1
  rc=$?
  [ $rc -ne 0 ] && { note_fail "asan effects $s rc=$rc ($out)"; grep -E "crash|fail|timeout|sanitizer" "$out" | head -10 >> "$FAIL"; }
  lane_log "asan effects $s rc=$rc"

  # Memory-check the real VST2/LV2/VST3 host paths too.
  out="$LOG/asan-plugins-$s.log"
  timeout 1800 "$PY" tests/stress/run.py --build build-asan --profile tiny \
      --cases 4 --seed-start "$s" --plugin-ratio 0.5 --timeout 300 \
      --run-id "asan-plugins-$s" > "$out" 2>&1
  rc=$?
  [ $rc -ne 0 ] && { note_fail "asan plugins $s rc=$rc ($out)"; grep -E " (fail|crash|timeout|sanitizer) " "$out" | head -10 >> "$FAIL"; }
  lane_log "asan plugins $s rc=$rc"

  out="$LOG/asan-stress-$s.log"
  timeout 3600 "$PY" tests/stress/run.py --build build-asan --profile tiny \
      --cases 40 --seed-start "$s" --plugin-ratio 0 --timeout 180 \
      --run-id "asan-stress-$s" > "$out" 2>&1
  rc=$?
  [ $rc -ne 0 ] && { note_fail "asan stress $s rc=$rc ($out)"; grep -E " (fail|crash|timeout|sanitizer) " "$out" | head -20 >> "$FAIL"; }
  lane_log "asan stress $s rc=$rc"
  touch "$ROOT/stability/heartbeat-asan"
done
