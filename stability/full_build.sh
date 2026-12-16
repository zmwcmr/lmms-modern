#!/bin/bash
# Full reconfiguration + build of the three trees used by the stability run.
# Usage: stability/full_build.sh [release|asan|tsan|all]
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT"
mkdir -p logs
# Leave 6 cores free for the user's other work by default; override with JOBS=... if needed.
jobs="${JOBS:-$(( $(nproc) - 6 ))}"
if (( jobs < 1 )); then
	jobs=1
fi
target="${1:-all}"

configure() { # dir, build type, extra cmake args...
	local dir=$1 type=$2
	shift 2
	rm -rf "$dir"
	# Qt 6 is the default toolkit now; do not force the legacy Qt 5 build.
	# The trees are deleted before every rebuild, so the compiler cache is what
	# makes a reconfiguration cheap; it warns and keeps the build working when
	# ccache is not installed.
	cmake -S . -B "$dir" -G Ninja \
		-DCMAKE_BUILD_TYPE="$type" \
		-DCMAKE_CXX_FLAGS="-Wno-deprecated-declarations" \
		-DUSE_COMPILE_CACHE=ON \
		-DBUILD_TESTING=ON "$@" > "logs/configure-${dir#build-}.log" 2>&1
}

build_tree() { # dir
	local dir=$1
	ninja -C "$dir" -j"$jobs" GuiStress StressConcurrency SingleProcessSoak \
		> "logs/build-${dir#build-}.log" 2>&1
	ninja -C "$dir" -j"$jobs" >> "logs/build-${dir#build-}.log" 2>&1
	echo "built $dir"
}

case "$target" in
	release)
		configure build-release RelWithDebInfo
		build_tree build-release
		;;
	asan)
		configure build-asan RelWithDebInfo \
			-DWANT_ASAN=ON -DWANT_UBSAN=ON \
			-DCMAKE_CXX_FLAGS="-Wno-deprecated-declarations -fsanitize-recover=all"
		build_tree build-asan
		;;
	tsan)
		configure build-tsan Debug -DWANT_TSAN=ON
		build_tree build-tsan
		;;
	all)
		"$0" release
		"$0" asan
		"$0" tsan
		;;
	*)
		echo "unknown target: $target" >&2
		exit 2
		;;
esac
