# Helpers for scenario scripts. Sourced by run.sh, which sets DISPLAY, WID
# (the main window), OUT (results) and FILES (Paint's working directory).
# The main window sits at the screen origin at its default size of 640x520,
# so window and screen coordinates are the same.

TOOLS="freesel select eraser fill pick magnifier pencil brush airbrush text line curve rect polygon ellipse rrect"
CUR_TOOL=pencil

settle() { sleep "${1:-0.15}"; }

# click BUTTON X Y
click() { xdotool mousemove --sync "$2" "$3" click "$1"; settle 0.05; }

dblclick() { xdotool mousemove --sync "$2" "$3" click --repeat 2 --delay 80 "$1"; settle 0.05; }

# drag BUTTON X0 Y0 X1 Y1 [X2 Y2 ...]
drag() {
	b=$1; shift
	xdotool mousemove --sync "$1" "$2" mousedown "$b"; shift 2
	while [ $# -ge 2 ]; do
		xdotool mousemove --sync "$1" "$2"; shift 2
	done
	xdotool mouseup "$b"; settle 0.05
}

key() { xdotool key --clearmodifiers "$@"; settle 0.05; }
typetext() { xdotool type --delay 15 "$1"; settle 0.05; }

tool() {
	i=0
	for t in $TOOLS; do
		if [ "$t" = "$1" ]; then
			click 1 $((15 + (i % 2) * 25)) $((35 + (i / 2) * 25))
			CUR_TOOL=$1
			return
		fi
		i=$((i + 1))
	done
	echo "unknown tool $1" >&2
	return 1
}

# option N: the Nth entry of the options box below the tool box
option() {
	n=$1
	case $CUR_TOOL in
	select|freesel|text) click 1 27 $((247 + n * 30)) ;;
	eraser) click 1 27 $((241 + n * 15)) ;;
	magnifier) click 1 27 $((240 + n * 15)) ;;
	brush) click 1 $((16 + (n % 3) * 12)) $((240 + (n / 3) * 15)) ;;
	airbrush) case $n in 0) click 1 17 244 ;; 1) click 1 35 244 ;; *) click 1 28 274 ;; esac ;;
	line|curve) click 1 27 $((238 + n * 12)) ;;
	*) click 1 27 $((242 + n * 20)) ;;
	esac
}

# fg N / bg N: pick palette entry N (0-27) as foreground or background
fg() { click 1 $((40 + ($1 % 14) * 16)) $((466 + ($1 / 14) * 16)); }
bg() { click 3 $((40 + ($1 % 14) * 16)) $((466 + ($1 / 14) * 16)); }

# waitwin TITLE: sets DLG to the window with that exact title once it is mapped
waitwin() {
	DLG=
	id=$(timeout 5 xdotool search --sync --onlyvisible --name "^$1\$" | head -1)
	if [ -z "$id" ]; then
		echo "  FAIL  window \"$1\" did not appear (screen in $OUT/timeout.png)" >&2
		import -window root "$OUT/timeout.png"
		FAILED=$((FAILED + 1))
		return 1
	fi
	xdotool windowfocus --sync "$id" 2>/dev/null
	settle
	DLG=$id
}

# shot NAME [WINDOW]: captures a window and compares it with ref/NAME.png
shot() {
	# import with no window waits for someone to click one: never call it so
	if [ -z "${2:-$WID}" ]; then
		echo "  FAIL  $1 (no window to capture)"
		FAILED=$((FAILED + 1))
		return 1
	fi
	xdotool mousemove --sync 1000 740
	settle 0.25
	import -window "${2:-$WID}" "$OUT/$1.png"
	check_png "$1"
}

# shot_wait NAME SECONDS: like shot, for a window still busy with input it
# was sent: captures until the picture matches ref/NAME.png, for at most
# SECONDS. A new reference is captured after the whole SECONDS, as there
# is nothing to tell a finished picture by.
shot_wait() {
	[ -n "$WID" ] || { shot "$1"; return; }
	xdotool mousemove --sync 1000 740
	end=$(($(date +%s) + $2))
	if [ "${UPDATE:-0}" = 1 ] || [ ! -f "ref/$1.png" ]; then
		sleep "$2"
	else
		while :; do
			settle 0.25
			import -window "$WID" "$OUT/$1.png"
			[ "$(compare -metric AE "ref/$1.png" "$OUT/$1.png" null: 2>&1)" = 0 ] && break
			[ "$(date +%s)" -lt "$end" ] || break
		done
	fi
	shot "$1"
}

check_png() {
	if [ "${UPDATE:-0}" = 1 ] || [ ! -f "ref/$1.png" ]; then
		cp "$OUT/$1.png" "ref/$1.png"
		echo "  ref   $1"
		return
	fi
	diff=$(compare -metric AE "ref/$1.png" "$OUT/$1.png" "$OUT/$1-diff.png" 2>&1)
	if [ "$diff" = 0 ]; then
		echo "  ok    $1"
		rm -f "$OUT/$1-diff.png"
	else
		echo "  FAIL  $1 ($diff pixels differ, see $OUT/$1-diff.png)"
		FAILED=$((FAILED + 1))
	fi
}

# expect DESCRIPTION COMMAND...: a non-image check
expect() {
	d=$1; shift
	if "$@"; then
		echo "  ok    $d"
	else
		echo "  FAIL  $d"
		FAILED=$((FAILED + 1))
	fi
}

# start_xvfb GEOMETRYxDEPTH LOG: starts a private Xvfb and sets XVFB_PID and
# XVFB_DISPLAY. Display numbers start at one of our own, away from the low
# ones people pick by hand, and one in use is skipped; the server counts as
# ours only once its lock file names it, so a display some other session
# took meanwhile is never used.
start_xvfb() {
	n=$((300 + $$ % 600))
	tries=0
	while [ $tries -lt 40 ]; do
		if [ ! -e "/tmp/.X$n-lock" ] && [ ! -e "/tmp/.X11-unix/X$n" ]; then
			Xvfb ":$n" -screen 0 "$1" -nolisten tcp 2>>"$2" &
			XVFB_PID=$!
			i=0
			while [ $i -lt 100 ] && kill -0 "$XVFB_PID" 2>/dev/null; do
				if xvfb_alive "$XVFB_PID" ":$n"; then
					XVFB_DISPLAY=:$n
					return 0
				fi
				sleep 0.1
				i=$((i + 1))
			done
			kill "$XVFB_PID" 2>/dev/null
			wait "$XVFB_PID" 2>/dev/null
		fi
		n=$((n + 1))
		tries=$((tries + 1))
	done
	return 1
}

# xvfb_why PID DISPLAY: says which part of xvfb_alive fails, if any
xvfb_why() {
	if ! kill -0 "$1" 2>/dev/null; then
		echo "the server process is gone"
	elif [ "$({ tr -d ' \n' <"/tmp/.X${2#:}-lock"; } 2>/dev/null)" != "$1" ]; then
		echo "its lock file no longer names it"
	else
		t0=$(date +%s%N)
		err=$(DISPLAY=$2 timeout 5 xdotool getdisplaygeometry 2>&1 >/dev/null); rc=$?
		ms=$((($(date +%s%N) - t0) / 1000000))
		if [ $rc = 0 ]; then
			echo "it did not answer ($XVFB_ANSWER), but answers again now (in $ms ms)"
		else
			echo "it does not answer (exit $rc after $ms ms: $err)"
		fi
	fi
}

# xvfb_alive PID DISPLAY: the server is running, holds the display and
# answers. XVFB_ANSWER keeps how the last question went, for xvfb_why.
xvfb_alive() {
	XVFB_ANSWER=
	kill -0 "$1" 2>/dev/null &&
		[ "$({ tr -d ' \n' <"/tmp/.X${2#:}-lock"; } 2>/dev/null)" = "$1" ] || return 1
	t0=$(date +%s%N)
	err=$(DISPLAY=$2 timeout 5 xdotool getdisplaygeometry 2>&1 >/dev/null) && return 0
	rc=$?
	XVFB_ANSWER="exit $rc after $((($(date +%s%N) - t0) / 1000000)) ms"
	[ $rc = 124 ] && XVFB_ANSWER="$XVFB_ANSWER, timed out"
	[ -n "$err" ] && XVFB_ANSWER="$XVFB_ANSWER: $err"
	return 1
}

# lock_take DIR POLL TRIES: waits until this process holds the lock DIR,
# checking every POLL seconds, at most TRIES times. A held lock is a
# directory with one file, named by its holder's process id. It is taken
# by renaming a directory prepared with our own file onto DIR, which the
# kernel does only if DIR is missing or empty: two processes can never
# both succeed. A holder that died leaves its file; removing that file by
# name frees the lock, and cannot touch the file of a newer holder.
lock_take() {
	mine="$1.new.$$"
	rm -rf "$mine"
	mkdir "$mine" && : >"$mine/$$" || return 1
	n=0
	until mv -T "$mine" "$1" 2>/dev/null; do
		holder=
		for f in "$1"/*; do
			p=${f##*/}
			case $p in '' | *[!0-9]*) continue ;; esac
			if kill -0 "$p" 2>/dev/null || [ -d "/proc/$p" ]; then
				holder=$p
			else
				rm -f "$f"
			fi
		done
		n=$((n + 1))
		if [ "$n" -gt "$3" ]; then
			echo "lock_take: $1 is still held by ${holder:-?}, giving up" >&2
			rm -rf "$mine"
			return 1
		fi
		[ "$n" -eq 1 ] && [ -n "$holder" ] &&
			echo "waiting for another test run (pid $holder) to finish" >&2
		sleep "$2"
	done
}

# lock_release DIR: gives up the lock taken by lock_take
lock_release() {
	rm -f "$1/$$"
	rmdir "$1" 2>/dev/null
	return 0
}
