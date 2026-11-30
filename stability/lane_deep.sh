#!/bin/bash
# Lane D: periodic full-regression sweep (ctest, replay, GUI, concurrency, perf).
LANE=deep
source "$(dirname "$0")/lib.sh"
cd "$ROOT" || exit 1
export LMMS_STRESS_CACHE_SEED="$ROOT/stability/cache-seed"
export QT_QPA_PLATFORM=offscreen
export ASAN_OPTIONS="detect_leaks=1:abort_on_error=1"
export LSAN_OPTIONS="suppressions=$ROOT/tests/stress/lsan.supp:print_suppressions=0"
export UBSAN_OPTIONS="print_stacktrace=1:halt_on_error=0"

run_step() { # name, timeout_seconds, command...
	local name=$1 tmo=$2
	shift 2
	local out="$LOG/deep-$(date +%Y%m%d%H%M)-$name.log"
	timeout "$tmo" "$@" > "$out" 2>&1
	local rc=$?
	if [ $rc -ne 0 ]; then
		note_fail "deep $name rc=$rc ($out)"
		grep -E "tests failed|FAILED|failures\": [1-9]| (crash|timeout|sanitizer) " "$out" | head -10 >> "$FAIL"
	fi
	lane_log "deep $name rc=$rc"
}

while [ ! -f "$STOP" ]; do
	rid=$(date +%Y%m%d%H%M)

	run_step ctest-release 1200 ctest --test-dir build-release/tests -j6 --timeout 300
	run_step ctest-asan 1800 ctest --test-dir build-asan/tests -j4 --timeout 600 -E "Vst2CrashTest|SfizzPlayerViewTest"
	run_step replay 900 "$PY" tests/stress/run.py --build build-release --replay --run-id "deep-replay-$rid"
	run_step gui 1200 "$PY" tests/stress/gui/gui_scenarios.py --build build-release --run-id "deep-gui-$rid"
	for mode in audio-model audio-editor automation mixer; do
		run_step "conc-$mode" 300 "$PY" tests/stress/concurrency/run_concurrency.py \
			--build build-release --mode "$mode" --seconds 30 --run-id "deep-conc-$mode-$rid"
	done
	run_step perf 900 "$PY" tests/stress/run.py --build build-release --profile tiny \
		--cases 10 --seed-start 4000 --timeout 180 --run-id "deep-perf-$rid"
	run_step asan-smoke 900 "$PY" tests/stress/run.py --build build-asan --profile tiny \
		--cases 4 --seed-start 7100 --timeout 300 --run-id "deep-asan-$rid"
	# TSAN is informational: many historically known model/GUI races are
	# reported; look for new LMMS frames in the saved logs.
	for tsan_mode in audio-model audio-editor automation mixer; do
		out="$LOG/tsan-$tsan_mode-$(date +%Y%m%d%H%M).log"
		TSAN_OPTIONS="halt_on_error=0:exitcode=0:second_deadlock_stack=1:suppressions=$ROOT/tests/stress/tsan.supp" \
			timeout 300 "$PY" tests/stress/concurrency/run_concurrency.py \
			--build build-tsan --mode "$tsan_mode" --seconds 20 \
			--run-id "deep-tsan-$tsan_mode-$rid" > "$out" 2>&1
		races=$(grep -c "WARNING: ThreadSanitizer" "$out" 2>/dev/null || true)
		lane_log "tsan $tsan_mode races=$races"
	done

	run_step sfizz-real 2400 "$PY" tests/stress/features/sfizz_real.py --build build-release --cases 20 --offset "$rid" --timeout 300 --run-id "deep-sfizz-real-$rid"
	REAL_SFZ_UI="$HOME/SFZ/Black-And-Green-Guitars/Programs/01-green_keyswitch.sfz"
	if [ -f "$REAL_SFZ_UI" ]; then
		run_step sfizz-real-ui 600 env \
			LMMS_PLUGIN_DIR="$ROOT/build-release/plugins" \
			XDG_CACHE_HOME="$ROOT/build-release/tests/test-cache" \
			LMMS_SFZ_UI_SAMPLE="$REAL_SFZ_UI" \
			build-release/tests/SfizzPlayerTest parsesRealSforzandoInstrument
		run_step sfizz-real-view 600 env \
			LMMS_PLUGIN_DIR="$ROOT/build-release/plugins" \
			XDG_CACHE_HOME="$ROOT/build-release/tests/test-cache" \
			LMMS_SFZ_UI_SAMPLE="$REAL_SFZ_UI" \
			build-release/tests/SfizzPlayerViewTest paintsRealInstrumentUi
	fi
	run_step refresh-cache 300 bash "$ROOT/stability/refresh_cache_seed.sh"
	run_step fingerprint 1200 "$PY" stability/fingerprint.py --build build-release
	timeout 180 "$PY" tests/stress/triage.py --build build-release \
		--failures "$ROOT/tests/stress/failures" > "$ROOT/stability/FAILURE-SUMMARY.md" 2>&1
	lane_log "triage $(grep -c '^\[' "$ROOT/stability/FAILURE-SUMMARY.md" 2>/dev/null || echo 0) clusters"

	# Keep the work area bounded for a long-running campaign. Extreme fuzz
	# cases can leave sub-GB partial WAVs; the case project is the evidence.
	find /tmp/opencode/lmms-stress/runs -type f -name '*.wav' -size +16M -mmin +60 \
		-delete 2>/dev/null
	find /tmp/opencode/lmms-stress/gui -type f -name '*.wav' -size +16M -mmin +60 \
		-delete 2>/dev/null
	find /tmp/opencode/lmms-stress/runs -mindepth 1 -maxdepth 1 -type d -mtime +1 \
		-exec rm -rf {} + 2>/dev/null
	find /tmp/opencode/lmms-stress/soak -mindepth 1 -maxdepth 1 -type d -mtime +3 \
		-exec rm -rf {} + 2>/dev/null
	find /tmp/opencode/lmms-stress/gui -mindepth 1 -maxdepth 1 -type d -mtime +1 \
		-exec rm -rf {} + 2>/dev/null
	# Successful renders keep no WAV at all; old raw WAVs are just duplicates
	# of the case project and can go.
	find /tmp/opencode/lmms-stress/runs -type f -name '*.wav' -mmin +360 \
		-delete 2>/dev/null
	find "$LOG" -name 'deep-*.log' -mtime +3 -delete 2>/dev/null
	# Long campaign: retire fuzz/soak failure artifacts after a week, but keep
	# crash/sanitizer evidence twice as long. The regression corpus lives
	# outside tests/stress/failures and is never touched.
	find tests/stress/failures -mindepth 1 -maxdepth 2 -type d -mtime +14 \
		-exec rm -rf {} + 2>/dev/null
	find tests/stress/failures -mindepth 2 -maxdepth 2 -type d -mtime +7 \
		-exec rm -rf {} + 2>/dev/null

	touch "$ROOT/stability/heartbeat-deep"
	sleep 10800 # sweep every ~3 hours
done
