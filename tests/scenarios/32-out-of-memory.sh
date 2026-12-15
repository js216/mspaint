# Out of memory, Paint refuses the operation with a message and keeps the
# picture; for Undo it gives up the oldest levels first. It used to abort.
# The test build fails allocations of at least MIN bytes while the file
# $OUT/nomem exists (see alloc.c); the picture is 400x300, 480000 bytes.
if ! grep -q MSPAINT_ALLOC_FAIL "$BIN"; then
	echo "  skip  $BIN has no allocation hook (make tests/mspaint-asan)"
	return 0
fi
nomem() { export MSPAINT_ALLOC_FAIL="$1:$2:$OUT/nomem"; start_app; }
arm() { : >"$OUT/nomem"; }
disarm() { rm -f "$OUT/nomem"; }
no_message() { ! xdotool search --onlyvisible --name '^Paint$' >/dev/null; }
# dismiss: closes every message box, then gives the main window the focus
dismiss() {
	i=0
	while [ $i -lt 20 ]; do
		id=$(xdotool search --onlyvisible --name '^Paint$' | head -1)
		[ -n "$id" ] || break
		xdotool windowfocus --sync "$id" key Return; settle 0.2
		i=$((i + 1))
	done
	xdotool windowfocus --sync "$WID"; settle
}

# One copy for Undo fails: the oldest level goes, the drawing goes ahead.
nomem 480000 1
fg 16; tool rect; option 2
drag 1 80 40 120 80; drag 1 140 40 180 80; drag 1 200 40 240 80
arm; drag 1 260 40 300 80; disarm
expect "no message when a level could be dropped" no_message
key ctrl+z ctrl+z ctrl+z
shot nomem-undo

# No copy for Undo at all: the drawing is refused with a message.
nomem 480000 0
fg 16; tool rect; option 2
arm; drag 1 80 40 180 120
waitwin "Paint" && shot nomem-message "$DLG"
dismiss; disarm
shot nomem-refused

# The copy for Undo fits, the stretched picture does not.
nomem 1000000 0
arm
key ctrl+w; waitwin "Stretch and Skew"
typetext 200; key Tab; typetext 200; key Return
waitwin "Paint" && dismiss
disarm
key ctrl+z
expect "still running after a refused stretch" kill -0 "$APP" 2>/dev/null
shot nomem-stretch

# The Open dialog cannot list the folder.
nomem 100 0
arm
key ctrl+o
waitwin "Open" && shot nomem-list "$DLG"
disarm
key Return; settle
waitwin "Open" && key Escape; settle
xdotool windowfocus --sync "$WID"

# Copies the size of the picture fit, anything bigger does not.
nomem 480001 0
fg 16; tool rect; option 2; drag 1 80 40 180 120
arm
key ctrl+a; key ctrl+w; waitwin "Stretch and Skew"
typetext 200; key Tab; typetext 200; key Return; dismiss
key ctrl+e; waitwin "Attributes" && { typetext 800; key Tab; typetext 600; key Return; }; dismiss
drag 1 463 327 600 440; dismiss
key ctrl+c; key ctrl+v; dismiss
disarm
expect "still running after bigger copies failed" kill -0 "$APP" 2>/dev/null
shot nomem-bigger

# Every allocation fails: whatever is tried, Paint keeps running.
nomem 0 0
arm
for t in pencil brush airbrush eraser fill line rect ellipse rrect; do
	tool $t; drag 1 100 100 150 140; dismiss
done
tool text; drag 1 80 150 200 200; dismiss; typetext "abc"; dismiss
tool polygon; click 1 100 100; dismiss; click 1 150 100; dismiss; dblclick 1 120 150; dismiss
tool curve; drag 1 100 200 200 200; dismiss
tool freesel; drag 1 100 100 150 100 150 150; dismiss
tool select; drag 1 100 100 200 200; dismiss
for k in ctrl+a ctrl+c ctrl+x ctrl+i ctrl+z ctrl+y Delete; do key $k; dismiss; done
key ctrl+Next; dismiss; key ctrl+Prior; dismiss
key ctrl+r; waitwin "Flip and Rotate" && key Return; dismiss
key ctrl+w; waitwin "Stretch and Skew" && key Return; dismiss
key ctrl+e; waitwin "Attributes" && { typetext 500; key Return; }; dismiss
key ctrl+n; dismiss
convert -size 50x30 xc:blue "BMP3:$OUT/nomem.bmp"
key ctrl+o; waitwin "Open" && key Return; waitwin "Open" && { typetext "$OUT/nomem.bmp"; key Return; }; dismiss
disarm
rm -f "$OUT/nomem.bmp"
expect "still running with no memory at all" kill -0 "$APP" 2>/dev/null
shot nomem-sweep
unset MSPAINT_ALLOC_FAIL
