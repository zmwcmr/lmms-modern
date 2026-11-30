#!/bin/bash
# Lane P: real third-party plugins (VST2/LV2 on this host), host-kill recovery.
LANE=plugins
source "$(dirname "$0")/lib.sh"
export LMMS_STRESS_CACHE_SEED="$ROOT/stability/cache-seed"
cd "$ROOT" || exit 1
export LMMS_TEST_ZYN="/usr/lib/vst/ZynAddSubFX.so"
export LMMS_TEST_SURGE="/usr/lib/lv2/Surge XT.lv2"

while [ ! -f "$STOP" ]; do
  s=$(( 300000 + $(date +%s) % 90000 ))

  out="$LOG/probe-$s.log"
  timeout 1200 "$PY" tests/stress/plugins/probe_plugins.py --build build-release \
      --include-optional --run-id "probe-$s" > "$out" 2>&1
  rc=$?
  [ $rc -ne 0 ] && { note_fail "probe $s rc=$rc ($out)"; grep -E "fail|crash|timeout|sanitizer" "$out" | head -20 >> "$FAIL"; }
  lane_log "probe $s rc=$rc"
  [ -f "$STOP" ] && break

  for spec in "tiny 40 240" "medium 15 360"; do
    set -- $spec
    out="$LOG/plugins-$1-$s.log"
    timeout 3000 "$PY" tests/stress/run.py --build build-release --profile "$1" \
        --cases "$2" --seed-start "$s" --plugin-ratio 0.5 --timeout "$3" \
        --run-id "plug-$1-$s" > "$out" 2>&1
    rc=$?
    [ $rc -ne 0 ] && { note_fail "plugin stress $1 $s rc=$rc ($out)"; grep -E " (fail|crash|timeout|sanitizer) " "$out" | head -20 >> "$FAIL"; }
    lane_log "plugin stress $1 $s rc=$rc"
    [ -f "$STOP" ] && break
  done

  # New SFZ player: real samples, bad paths, include chains, extremes.
  out="$LOG/sfizz-$s.log"
  timeout 1200 "$PY" tests/stress/features/sfizz_stress.py --build build-release \
      --cases 12 --timeout 120 --run-id "sfizz-$s" > "$out" 2>&1
  rc=$?
  [ $rc -ne 0 ] && { note_fail "sfizz $s rc=$rc ($out)"; grep -E " (fail|crash|timeout|sanitizer) " "$out" | head -10 >> "$FAIL"; }
  lane_log "sfizz $s rc=$rc"
  [ -f "$STOP" ] && break

  # Real SFZ libraries (large kits, FLAC samples, includes) when present.
  out="$LOG/sfizz-real-$s.log"
  timeout 2400 "$PY" tests/stress/features/sfizz_real.py --build build-release \
      --cases 12 --offset "$s" --timeout 300 --run-id "sfizz-real-$s" > "$out" 2>&1
  rc=$?
  [ $rc -ne 0 ] && { note_fail "sfizz real $s rc=$rc ($out)"; grep -E " (fail|crash|timeout|sanitizer) " "$out" | head -10 >> "$FAIL"; }
  lane_log "sfizz real $s rc=$rc"
  [ -f "$STOP" ] && break

  # Rotating LADSPA/LV2/VST3 effect probe (273 effects installed).
  out="$LOG/probe-effects-$s.log"
  offset=$(( (s / 100) % 273 ))
  timeout 1200 "$PY" tests/stress/plugins/probe_effects.py --build build-release \
      --include-optional --max-effects 8 --effect-offset "$offset" \
      --timeout 90 --run-id "effects-$s" > "$out" 2>&1
  rc=$?
  [ $rc -ne 0 ] && { note_fail "probe_effects $s rc=$rc ($out)"; grep -E "fail|crash|timeout|sanitizer" "$out" | head -10 >> "$FAIL"; }
  lane_log "probe_effects $s rc=$rc"

  # Multiple instances of one instrument host.
  for pair in "surge-xt-vst3 1,4" "surge-xt 1,4"; do
    set -- $pair
    out="$LOG/multi-$1-$s.log"
    timeout 900 "$PY" tests/stress/plugins/multi_instance.py --build build-release \
        --plugin "$1" --counts "$2" --timeout 120 --run-id "multi-$1-$s" > "$out" 2>&1
    rc=$?
    [ $rc -ne 0 ] && { note_fail "multi_instance $1 $s rc=$rc ($out)"; tail -8 "$out" >> "$FAIL"; }
    lane_log "multi_instance $1 $s rc=$rc"
    [ -f "$STOP" ] && break
  done

  # Plugin state save/restore fuzz (instrument + effect).
  for spec in "surge-xt-vst3 instrument" "surge-xt instrument" "surge-xt-effects-vst3 effect"; do
    set -- $spec
    out="$LOG/statefuzz-$1-$s.log"
    timeout 900 "$PY" tests/stress/plugins/state_fuzz.py --build build-release \
        --plugin "$1" --kind "$2" --cases 4 --timeout 90 \
        --run-id "state-$1-$s" > "$out" 2>&1
    rc=$?
    [ $rc -ne 0 ] && { note_fail "state_fuzz $1 $s rc=$rc ($out)"; tail -8 "$out" >> "$FAIL"; }
    lane_log "state_fuzz $1 $s rc=$rc"
    [ -f "$STOP" ] && break
  done

  for pair in "zyn-add-sub-fx vst2" "surge-xt lv2" "surge-xt-vst3 vst3"; do
    set -- $pair
    out="$LOG/hostkill-$1-$s.log"
    timeout 300 "$PY" tests/stress/plugins/host_kill.py --build build-release \
        --plugin "$1" --mode "$2" --delay 2 --timeout 90 \
        --run-id "kill-$1-$s" > "$out" 2>&1
    rc=$?
    if [ $rc -eq 2 ] && grep -q "plugin not in inventory" "$out"; then
      lane_log "host_kill $1 skipped (not in inventory)"
    elif [ $rc -ne 0 ]; then
      note_fail "host_kill $1 $s rc=$rc ($out)"; tail -15 "$out" >> "$FAIL"
    fi
    lane_log "host_kill $1 $s rc=$rc"
    [ -f "$STOP" ] && break
  done
  touch "$ROOT/stability/heartbeat-plugins"
done
