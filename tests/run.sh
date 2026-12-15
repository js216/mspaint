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
mkdir -p "$OUT" ref

for t in Xvfb xdotool import compare; do
	command -v $t >/dev/null || { echo "run.sh: $t is required" >&2; exit 2; }
done

. ./lib.sh

# Paint runs in $FILES, the same path whatever the checkout, as dialogs and
# messages show it. One run at a time has it: the lock is a directory
# holding the owner's process id, taken over when that process is gone.
FILES=/tmp/mspaint-tests/files
LOCK=/tmp/mspaint-tests.lock
i=0
until mkdir "$LOCK" 2>/dev/null; do
	pid=$(cat "$LOCK/pid" 2>/dev/null)
	if [ -n "$pid" ] && ! kill -0 "$pid" 2>/dev/null; then
		rm -rf "$LOCK"
		continue
	fi
	[ $i -eq 0 ] && echo "run.sh: waiting for another test run (pid ${pid:-?}) to finish" >&2
	i=$((i + 1))
	if [ $i -gt 1800 ]; then
		echo "run.sh: $LOCK is still held, giving up" >&2
		exit 2
	fi
	sleep 1
done
echo $$ >"$LOCK/pid"
rm -rf /tmp/mspaint-tests
mkdir -p "$FILES"

XVFB=
cleanup() {
	stop_app
	[ -n "$XVFB" ] && kill "$XVFB" 2>/dev/null
	rm -rf /tmp/mspaint-tests "$LOCK"
}
trap cleanup EXIT
trap 'exit 1' INT TERM

if ! start_xvfb 1024x768x24 "$OUT/xvfb.log"; then
	echo "run.sh: cannot start Xvfb" >&2
	exit 2
fi
XVFB=$XVFB_PID
export DISPLAY=$XVFB_DISPLAY
export MSPAINT_SEED=1 ASAN_OPTIONS=detect_leaks=0

FAILED=0
APP=

# start_app [ARGS]: (re)starts mspaint and waits for its window
start_app() {
	stop_app
	(cd "$FILES" && exec "$BIN" "$@") 2>>"$OUT/$SCENARIO.log" &
	APP=$!
	WID=$(timeout 20 xdotool search --sync --onlyvisible --name ' - Paint$' | head -1)
	if [ -z "$WID" ]; then
		echo "  FAIL  the main window did not appear"
		FAILED=$((FAILED + 1))
		return 1
	fi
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
	# Another session cannot take our display, but it could kill the
	# server; then it is started anew rather than failing everything after.
	if ! xvfb_alive "$XVFB" "$DISPLAY"; then
		echo "  note  Xvfb on $DISPLAY was gone; starting another (see $OUT/xvfb.log)"
		kill "$XVFB" 2>/dev/null
		if ! start_xvfb 1024x768x24 "$OUT/xvfb.log"; then
			echo "run.sh: cannot start Xvfb" >&2
			exit 2
		fi
		XVFB=$XVFB_PID
		export DISPLAY=$XVFB_DISPLAY
	fi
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
	if ! xvfb_alive "$XVFB" "$DISPLAY"; then
		echo "  FAIL  Xvfb on $DISPLAY died during the scenario (see $OUT/xvfb.log)"
		FAILED=$((FAILED + 1))
	fi
done

if [ $FAILED -gt 0 ]; then
	echo "$FAILED check(s) failed"
	exit 1
fi
echo "all checks passed"
