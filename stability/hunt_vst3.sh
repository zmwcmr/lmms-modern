#!/bin/bash
# Hunt the intermittent VST3-effect render hang (tiny-347442).
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
CASE=$ROOT/tests/stress/failures/plug-tiny-347441/tiny-347442/case.mmp
OUT=/tmp/opencode/huntv3
mkdir -p "$OUT"
export QT_QPA_PLATFORM=offscreen
for i in $(seq 1 30); do
  rm -rf "$OUT/h"; mkdir -p "$OUT/h"/{home,config,data,cache}
  cp -r "$ROOT/stability/cache-seed/." "$OUT/h/cache/"
  HOME="$OUT/h/home" XDG_CONFIG_HOME="$OUT/h/config" XDG_DATA_HOME="$OUT/h/data" \
    XDG_CACHE_HOME="$OUT/h/cache" "$ROOT/build-release/lmms" render "$CASE" \
    -o "$OUT/out.wav" -f wav > "$OUT/run-$i.log" 2>&1 &
  pid=$!
  for _ in $(seq 1 60); do
    kill -0 "$pid" 2>/dev/null || break
    sleep 1
  done
  if kill -0 "$pid" 2>/dev/null; then
    echo "hang on iteration $i pid=$pid" >> "$OUT/result.txt"
    gdb -batch -ex "set pagination off" -ex "thread apply all bt 14" -p "$pid" \
      > "$OUT/hang-$i-gdb.txt" 2>&1
    kill -9 "$pid" 2>/dev/null
    pkill -9 -f "lmms-vst3-host" 2>/dev/null
    break
  fi
  wait "$pid"
  rc=$?
  if [ $rc -ne 0 ]; then
    echo "iteration $i rc=$rc" >> "$OUT/result.txt"
    break
  fi
  rm -rf "$OUT/h"
done
echo "done" >> "$OUT/result.txt"
