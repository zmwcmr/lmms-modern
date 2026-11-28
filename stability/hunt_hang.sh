#!/bin/bash
# Hunt the intermittent hang/corruption of the tiny-205137 project.
ROOT=/home/jonas/文档/Projects/LMMS_verify
CASE=$ROOT/tests/stress/failures/s-tiny-205107/tiny-205137/case.mmp
OUT=/tmp/opencode/hunt
mkdir -p "$OUT"
export QT_QPA_PLATFORM=offscreen
for i in $(seq 1 40); do
  MALLOC_PERTURB_=165 MALLOC_CHECK_=3 "$ROOT/build-release/lmms" render "$CASE" \
    -o "$OUT/out.wav" -f wav > "$OUT/run-$i.log" 2>&1 &
  pid=$!
  for _ in $(seq 1 90); do
    kill -0 "$pid" 2>/dev/null || break
    sleep 1
  done
  if kill -0 "$pid" 2>/dev/null; then
    echo "hang on iteration $i pid=$pid" >> "$OUT/result.txt"
    gdb -batch -ex "set pagination off" -ex "thread apply all bt 12" -p "$pid" \
      > "$OUT/hang-$i-gdb.txt" 2>&1
    kill -9 "$pid" 2>/dev/null
    break
  fi
  wait "$pid"
  rc=$?
  if [ $rc -ne 0 ]; then
    echo "iteration $i rc=$rc" >> "$OUT/result.txt"
    grep -E "malloc|corrupt|SIGABRT|SIGSEGV|backtrace" "$OUT/run-$i.log" >> "$OUT/result.txt"
    break
  fi
done
echo "done" >> "$OUT/result.txt"
