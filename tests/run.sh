#!/bin/sh
# Runs every scenario in scenarios/ against mspaint on a private Xvfb server.
#   MSPAINT_BIN  binary to test (default: ../mspaint)
#   UPDATE=1     rewrite the reference screenshots instead of comparing
#   arguments    run only the named scenarios
set -u
here=$(cd "$(dirname "$0")" && pwd)
BIN=$(realpath "${MSPAINT_BIN:-$here/../mspaint}")
cd "$here"
OUT=$here/out
rm -rf "$OUT"
mkdir -p "$OUT/files" ref

for t in Xvfb xdotool import compare; do
	command -v $t >/dev/null || { echo "run.sh: $t is required" >&2; exit 2; }
done

Xvfb -displayfd 3 -screen 0 1024x768x24 -nolisten tcp 3>"$OUT/display" 2>"$OUT/xvfb.log" &
XVFB=$!
trap 'kill $XVFB 2>/dev/null' EXIT INT TERM
i=0
while [ ! -s "$OUT/display" ] && [ $i -lt 50 ]; do sleep 0.1; i=$((i + 1)); done
export DISPLAY=:$(cat "$OUT/display")
export MSPAINT_SEED=1 ASAN_OPTIONS=detect_leaks=0

. ./lib.sh
FAILED=0
APP=

# start_app [ARGS]: (re)starts mspaint and waits for its window
start_app() {
	stop_app
	(cd "$OUT/files" && exec "$BIN" "$@") 2>>"$OUT/$SCENARIO.log" &
	APP=$!
	WID=$(xdotool search --sync --onlyvisible --name ' - Paint$' | head -1)
	xdotool windowfocus --sync "$WID"
	settle 0.3
}

stop_app() {
	[ -n "$APP" ] || return 0
	kill "$APP" 2>/dev/null
	wait "$APP" 2>/dev/null
	APP=
}

if [ $# -gt 0 ]; then
	list=""
	for n in "$@"; do list="$list scenarios/$n.sh"; done
else
	list=$(ls scenarios/*.sh)
fi

for s in $list; do
	SCENARIO=$(basename "$s" .sh)
	echo "$SCENARIO"
	: >"$OUT/$SCENARIO.log"
	start_app
	. "./$s"
	if [ -n "$APP" ] && ! kill -0 "$APP" 2>/dev/null; then
		echo "  FAIL  mspaint exited during the scenario"
		FAILED=$((FAILED + 1))
		APP=
	fi
	stop_app
	if grep -q -E 'ERROR: AddressSanitizer|runtime error:' "$OUT/$SCENARIO.log"; then
		echo "  FAIL  sanitizer report in $OUT/$SCENARIO.log"
		FAILED=$((FAILED + 1))
	fi
done

if [ $FAILED -gt 0 ]; then
	echo "$FAILED check(s) failed"
	exit 1
fi
echo "all checks passed"
