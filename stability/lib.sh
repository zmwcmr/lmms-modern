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
