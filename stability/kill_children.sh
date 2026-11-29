#!/bin/bash
# Stop leftover test drivers and renders without matching this script itself.
self=$$
patterns=(
  'soak/soak.py'
  'fuzz_xml.py'
  'fuzz_numbers.py'
  'fuzz_samples.py'
  'gui_smoke.py'
  'gui_scenarios.py'
  'run_concurrency.py'
  'probe_plugins.py'
  'stress/run.py'
  'lmms render /tmp/opencode'
  'lmms render tests/stress'
  'lmms render data/projects'
)
for p in "${patterns[@]}"; do
  ps -eo pid=,args= | awk -v pat="$p" -v self="$self" '
    index($0, pat) { pid=$1; if (pid != self) print pid }' |
  while read -r pid; do
    [ -n "$pid" ] && kill -TERM "$pid" 2>/dev/null
  done
done
sleep 3
for p in "${patterns[@]}"; do
  ps -eo pid=,args= | awk -v pat="$p" -v self="$self" '
    index($0, pat) { pid=$1; if (pid != self) print pid }' |
  while read -r pid; do
    [ -n "$pid" ] && kill -KILL "$pid" 2>/dev/null
  done
done
sleep 1
ps -eo pid=,args= | grep -E 'run\.py --build|fuzz_|gui_smoke|soak\.py|gui_scenarios|run_concurrency|probe_plugins|lmms render' | grep -v grep | wc -l
