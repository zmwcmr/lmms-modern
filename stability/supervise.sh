#!/bin/bash
# Supervisor: keeps every test lane alive until the campaign deadline.
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
ST="$ROOT/stability"
LOG="$ST/logs"
mkdir -p "$LOG"
PIDDIR="$ST/pids"
mkdir -p "$PIDDIR"

LANES="units stress fuzz gui soak plugins concurrency asan x11 deep"

start_lane() {
  local lane=$1
  nohup bash "$ST/lane_$lane.sh" >> "$LOG/$lane.out" 2>&1 &
  echo $! > "$PIDDIR/$lane.pid"
  echo "[$(date '+%F %T')] started $lane pid $!" >> "$LOG/master.log"
}

stop_all() {
  touch "$ST/STOP"
  echo "[$(date '+%F %T')] deadline reached, stopping lanes" >> "$LOG/master.log"
  for lane in $LANES; do
    local pid
    pid=$(cat "$PIDDIR/$lane.pid" 2>/dev/null)
    [ -n "$pid" ] && pkill -TERM -P "$pid" 2>/dev/null
    [ -n "$pid" ] && kill -TERM "$pid" 2>/dev/null
  done
  sleep 5
  pkill -f "tests/stress/" 2>/dev/null
  pkill -f "build-release/lmms" 2>/dev/null
  pkill -f "build-asan/lmms" 2>/dev/null
  exit 0
}

for lane in $LANES; do
  [ -f "$PIDDIR/$lane.pid" ] && kill -0 "$(cat "$PIDDIR/$lane.pid")" 2>/dev/null && continue
  start_lane "$lane"
done

while true; do
  if [ -f "$ST/DEADLINE" ]; then
    dl=$(cat "$ST/DEADLINE")
    if [ "$(date +%s)" -ge "$dl" ]; then stop_all; fi
  fi
  if [ -f "$ST/STOP" ]; then
    for lane in $LANES; do
      pid=$(cat "$PIDDIR/$lane.pid" 2>/dev/null)
      [ -n "$pid" ] && pkill -TERM -P "$pid" 2>/dev/null
      [ -n "$pid" ] && kill -TERM "$pid" 2>/dev/null
    done
    sleep 5
    pkill -f "tests/stress/" 2>/dev/null
    pkill -f "build-release/lmms" 2>/dev/null
    pkill -f "build-asan/lmms" 2>/dev/null
    exit 0
  fi
  for lane in $LANES; do
    pid=$(cat "$PIDDIR/$lane.pid" 2>/dev/null)
    if [ -z "$pid" ] || ! kill -0 "$pid" 2>/dev/null; then
      echo "[$(date '+%F %T')] lane $lane died, restarting" >> "$LOG/master.log"
      start_lane "$lane"
    fi
  done
  sleep 60
done
