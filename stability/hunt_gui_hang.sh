#!/bin/bash
# Reproduce the intermittent GUI SIGINT shutdown hang from gui_smoke.
ROOT=/home/jonas/文档/Projects/LMMS_verify
SRC=/tmp/opencode/lmms-stress/gui/fix-gui/gui-0000-xfef1b6k
OUT=/tmp/opencode/guihang
mkdir -p "$OUT"
for i in $(seq 1 20); do
	rm -rf "$OUT/c"; mkdir -p "$OUT/c"/{home,config,data,cache}
	cp -r "$ROOT/stability/cache-seed/." "$OUT/c/cache/" 2>/dev/null
	QT_QPA_PLATFORM=offscreen HOME="$OUT/c/home" \
		XDG_CONFIG_HOME="$OUT/c/config" XDG_DATA_HOME="$OUT/c/data" \
		XDG_CACHE_HOME="$OUT/c/cache" \
		"$ROOT/build-release/lmms" --config "$SRC/lmms.conf" "$SRC/project.mmp" \
		> "$OUT/run-$i.log" 2>&1 &
	pid=$!
	sleep 5
	kill -INT "$pid" 2>/dev/null
	for _ in $(seq 1 15); do
		kill -0 "$pid" 2>/dev/null || break
		sleep 1
	done
	if kill -0 "$pid" 2>/dev/null; then
		echo "hang on iteration $i pid=$pid shutting=$(grep -c 'Shutting down' "$OUT/run-$i.log")" >> "$OUT/result.txt"
		gdb -batch -ex "set pagination off" -ex "thread apply all bt 12" -p "$pid" > "$OUT/hang-$i-gdb.txt" 2>&1
		kill -9 "$pid" 2>/dev/null
		break
	fi
	rm -rf "$OUT/c"
done
echo done >> "$OUT/result.txt"
