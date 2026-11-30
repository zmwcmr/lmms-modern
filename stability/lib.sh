#!/bin/bash
# Shared helpers for the local LMMS stability campaign.
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
export ROOT
export PY=python3
export LOG="$ROOT/stability/logs"
export FAIL="$ROOT/stability/failures.txt"
export STOP="$ROOT/stability/STOP"
export RUN_ID_PREFIX="$(date +%Y%m%d%H%M)"
mkdir -p "$LOG"

log() { echo "[$(date '+%F %T')] $*" >> "$LOG/master.log"; }
lane_log() { echo "[$(date '+%F %T')] $*" >> "$LOG/$LANE.log"; }
note_fail() { echo "[$(date '+%F %T')] [$LANE] $*" >> "$FAIL"; log "FAILURE [$LANE] $*"; }

# The Xwayland auth cookie rotates when the session's compositor restarts.
# A stale XAUTHORITY in the supervisor environment makes every X11 test fail
# (and some tests abort) even though a usable display exists. Find a working
# cookie, and if none works drop DISPLAY so X11-only tests skip cleanly.
ensure_display() {
	[ -n "$DISPLAY" ] || return 0
	if command -v xdpyinfo >/dev/null 2>&1 && xdpyinfo >/dev/null 2>&1; then
		return 0
	fi
	local dir auth
	for dir in "${XDG_RUNTIME_DIR:-}" "/run/user/$(id -u)" "$HOME"; do
		[ -n "$dir" ] && [ -d "$dir" ] || continue
		for auth in "$dir"/.mutter-Xwaylandauth.* "$dir"/.Xauthority; do
			[ -f "$auth" ] || continue
			if DISPLAY="$DISPLAY" XAUTHORITY="$auth" xdpyinfo >/dev/null 2>&1; then
				export XAUTHORITY="$auth"
				log "display: $DISPLAY usable with XAUTHORITY=$auth"
				return 0
			fi
		done
	done
	log "display: $DISPLAY is not accessible; unsetting DISPLAY for this lane"
	unset DISPLAY
}
ensure_display
