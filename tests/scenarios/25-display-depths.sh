# Paint once more on second servers of other depths. On a 16-bit display the
# canvas was sent as 32-bit pixels, which the server read as two 16-bit
# pixels each: stripes instead of the picture. On a 30-bit display, with
# 10 bits a channel, colours were shifted right by -2 bits, which is
# undefined.
stop_app
convert -size 60x40 xc:red -fill blue -draw 'rectangle 10,10 49,29' "BMP3:$FILES/depth.bmp"
for depth in 16 30; do
	if ! start_xvfb 800x600x$depth "$OUT/xvfb$depth.log"; then
		expect "Xvfb at depth $depth starts" false
		continue
	fi
	XD=$XVFB_PID
	(
		export DISPLAY=$XVFB_DISPLAY
		cd "$FILES" && "$BIN" depth.bmp 2>>"$OUT/$SCENARIO.log" &
		P=$!
		W=$(timeout 10 xdotool search --sync --onlyvisible --name ' - Paint$' | head -1)
		xdotool mousemove --sync 700 500; settle 0.5
		# import with no window would wait for a click
		[ -n "$W" ] && import -window "$W" "$OUT/depth$depth.png"
		kill $P; wait $P 2>/dev/null
	)
	kill $XD; wait $XD 2>/dev/null
	check_png depth$depth
done
