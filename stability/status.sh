#!/bin/bash
# Campaign status snapshot for quick triage.
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
ST="$ROOT/stability"
LOG="$ST/logs"
echo "== $(date '+%F %T') =="
if [ -f "$ST/DEADLINE" ]; then
  dl=$(cat "$ST/DEADLINE")
  echo "deadline in $(( (dl - $(date +%s)) / 60 )) min"
fi
echo "-- lanes --"
for lane in units stress fuzz gui soak plugins concurrency asan x11 deep; do
  pid=$(cat "$ST/pids/$lane.pid" 2>/dev/null)
  if [ -n "$pid" ] && kill -0 "$pid" 2>/dev/null; then st=RUNNING; else st=DEAD; fi
  hb=$(stat -c %y "$ST/heartbeat-$lane" 2>/dev/null | cut -d. -f1)
  echo "$lane: $st pid=${pid:-none} last_heartbeat=${hb:-never}"
done
echo "-- newer failures (last 40) --"
tail -40 "$ST/failures.txt" 2>/dev/null
echo "-- recent master log --"
tail -12 "$LOG/master.log" 2>/dev/null
echo "-- disk --"
df -h "$ROOT" | tail -1
echo "-- running test procs --"
pgrep -af "lmms|ctest|stress/run.py|fuzz_" | head -10
