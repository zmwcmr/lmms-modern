#!/bin/bash
# Lane X: real X11 window tests on a nested Xephyr server (no root needed).
LANE=x11
source "$(dirname "$0")/lib.sh"
cd "$ROOT" || exit 1
export LMMS_STRESS_CACHE_SEED="$ROOT/stability/cache-seed"
export LMMS_PLUGIN_DIR="$ROOT/build-release/plugins"
export LMMS_STRESS_HOME=/tmp/opencode/lmms-x11-home
XDISPLAY=:99
HOSTDISPLAY="${DISPLAY:-:0}"

start_xephyr() {
	DISPLAY="$XDISPLAY" xdpyinfo >/dev/null 2>&1 && return 0
	if ! command -v Xephyr >/dev/null; then
		lane_log "Xephyr not installed; skipping X11 lane"
		return 1
	fi
	if [ -z "$HOSTDISPLAY" ] || ! DISPLAY="$HOSTDISPLAY" xdpyinfo >/dev/null 2>&1; then
		lane_log "host display $HOSTDISPLAY is not accessible; skipping this round"
		return 1
	fi
	DISPLAY="$HOSTDISPLAY" Xephyr "$XDISPLAY" -screen 1280x800 -ac -br -noreset \
		-no-host-grab -title lmms-xephyr > "$LOG/xephyr-server.log" 2>&1 &
	echo $! > "$ROOT/stability/pids/xephyr.pid"
	for _ in $(seq 1 40); do
		DISPLAY="$XDISPLAY" xdpyinfo >/dev/null 2>&1 && break
		sleep 0.25
	done
	if ! DISPLAY="$XDISPLAY" xdpyinfo >/dev/null 2>&1; then
		lane_log "xephyr failed on $XDISPLAY: $(tail -1 "$LOG/xephyr-server.log")"
		stop_xephyr
		return 1
	fi
	# Keep the host window out of the user's way.
	DISPLAY="$HOSTDISPLAY" xdotool search --name lmms-xephyr windowunmap 2>/dev/null
	lane_log "xephyr started on $XDISPLAY"
}

stop_xephyr() {
	if [ -f "$ROOT/stability/pids/xephyr.pid" ]; then
		kill -TERM "$(cat "$ROOT/stability/pids/xephyr.pid")" 2>/dev/null
		rm -f "$ROOT/stability/pids/xephyr.pid"
	fi
}

trap 'stop_xephyr' EXIT

while [ ! -f "$STOP" ]; do
	if ! start_xephyr; then sleep 300; continue; fi
	rid=$(date +%Y%m%d%H%M)

	out="$LOG/x11-gui-$rid.log"
	# load_play_save is skipped here: without a window manager the project-load
	# QProgressDialog is auto-cancelled on a bare Xephyr server, which the
	# offscreen GUI lane already covers with a valid environment.
	timeout 1200 "$PY" tests/stress/gui/gui_scenarios.py --build build-release \
		--external-display --display "$XDISPLAY" \
		--scenarios startup_quit,track_crud,editors,undo_redo,mixer_effects,resize,keyboard,random_actions,subwindows,plugin_browser,piano_roll_record,sfizz_editor \
		--run-id "x11-gui-$rid" > "$out" 2>&1
	rc=$?
	[ $rc -ne 0 ] && { note_fail "x11 gui $rid rc=$rc ($out)"; grep -E " (fail|crash|timeout|sanitizer) " "$out" | head -10 >> "$FAIL"; }
	lane_log "x11 gui rc=$rc"
	[ -f "$STOP" ] && break

	for pair in "surge-xt-vst3 vst3" "surge-xt lv2" "zyn-add-sub-fx vst2" "surge-xt-effects-vst3 vst3"; do
		set -- $pair
		out="$LOG/x11-editor-$1-$rid.log"
		timeout 300 "$PY" tests/stress/gui/plugin_editors.py --build build-release \
			--plugin "$1" --format "$2" --display "$XDISPLAY" --seconds 5 \
			--run-id "x11-ed-$1-$rid" > "$out" 2>&1
		rc=$?
		[ $rc -ne 0 ] && { note_fail "x11 editor $1 rc=$rc ($out)"; tail -5 "$out" >> "$FAIL"; }
		lane_log "x11 editor $1 rc=$rc"
		[ -f "$STOP" ] && break
	done

	out="$LOG/x11-import-$rid.log"
	timeout 1200 "$PY" tests/stress/imports/import_runner.py --build build-release \
		--cases 12 --timeout 20 --display "$XDISPLAY" --run-id "x11-imp-$rid" > "$out" 2>&1
	rc=$?
	[ $rc -ne 0 ] && { note_fail "x11 import $rid rc=$rc ($out)"; tail -8 "$out" >> "$FAIL"; }
	lane_log "x11 import rc=$rc"

	stop_xephyr
	touch "$ROOT/stability/heartbeat-x11"
	sleep 1500
done
stop_xephyr
