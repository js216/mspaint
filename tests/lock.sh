#!/bin/sh
# Checks lock_take and lock_release from lib.sh, which keep two test runs
# out of the fixed directory Paint runs in: many processes race for a
# lock left by a dead holder, and for one whose holder is killed while
# holding it; at no time may two hold it.
set -u
here=$(cd "$(dirname "$0")" && pwd)
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
L=$T/lock

# worker: takes the lock, marks itself inside, and checks nobody else is
cat >"$T/worker" <<EOW
. "$here/lib.sh"
lock_take "$L" 0.01 3000 2>/dev/null || { echo x >>"$T/gaveup"; exit 1; }
mkdir "$T/inside" 2>/dev/null || echo x >>"$T/overlap"
sleep \${1:-0.02}
rmdir "$T/inside" 2>/dev/null
lock_release "$L"
echo x >>"$T/done"
EOW

count() { [ -f "$1" ] && wc -l <"$1" | tr -d ' ' || echo 0; }
failed=0
check() {
	if [ "$(count "$T/overlap")" = 0 ] && [ "$(count "$T/gaveup")" = 0 ] &&
	   [ "$(count "$T/done")" = "$2" ]; then
		echo "  ok    $1"
	else
		echo "  FAIL  $1: $(count "$T/overlap") overlaps, $(count "$T/gaveup") gave up," \
		     "$(count "$T/done") of $2 done"
		failed=$((failed + 1))
	fi
	rm -f "$T/overlap" "$T/gaveup" "$T/done"
}

# A lock left by a process that is gone, raced for by 30 at once, 5 times.
for round in 1 2 3 4 5; do
	sh -c 'exit 0' & dead=$!; wait $dead
	mkdir "$L" && : >"$L/$dead"
	pids=
	for k in $(seq 30); do sh "$T/worker" & pids="$pids $!"; done
	wait $pids
done
check "a stale lock is taken over by one process at a time" 150

# The holder is killed while it holds the lock; the others go on.
sh "$T/worker" 30 & holder=$!
i=0
while [ ! -d "$T/inside" ] && [ $i -lt 500 ]; do sleep 0.01; i=$((i + 1)); done
pids=
for k in $(seq 20); do sh "$T/worker" & pids="$pids $!"; done
sleep 0.3
kill -9 $holder; wait $holder 2>/dev/null
rmdir "$T/inside"
wait $pids
check "a killed holder's lock passes to the others one at a time" 20

if [ $failed -gt 0 ]; then
	echo "lock: $failed check(s) failed"
	exit 1
fi
echo "lock: all checks passed"
