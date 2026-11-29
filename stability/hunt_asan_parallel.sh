#!/bin/bash
# Parallel ASan hunt for the rare heap corruption seen with AFP/automation projects.
ROOT=/home/jonas/文档/Projects/LMMS_verify
OUT=/tmp/opencode/huntasan2
mkdir -p "$OUT"
export QT_QPA_PLATFORM=offscreen
export ASAN_OPTIONS="detect_leaks=0:abort_on_error=1:malloc_context_size=40"
export UBSAN_OPTIONS="print_stacktrace=1:halt_on_error=0"
CASES=(
  "$ROOT/tests/stress/corpus/regressions/afp-note-offset-crash.mmp"
  "$ROOT/tests/stress/failures/s-tiny-205107/tiny-205137/case.mmp"
  "$ROOT/tests/stress/corpus/regressions/note-offset.mmp"
)
worker() {
  local id=$1
  local i
  for i in $(seq 1 12); do
    local case=${CASES[$(( (id+i) % ${#CASES[@]} ))]}
    [ -f "$case" ] || continue
    local log="$OUT/w$id-$i.log"
    timeout 200 "$ROOT/build-asan/lmms" render "$case" -o "$OUT/w$id-$i.wav" -f wav > "$log" 2>&1
    local rc=$?
    if [ $rc -ne 0 ]; then
      echo "w$id iter $i rc=$rc case=$case" >> "$OUT/result.txt"
      grep -m1 -E "ERROR: AddressSanitizer|runtime error|pure virtual|corrupt" "$log" >> "$OUT/result.txt"
    fi
  done
}
for w in 1 2 3 4 5 6; do worker "$w" & done
wait
echo done >> "$OUT/result.txt"
