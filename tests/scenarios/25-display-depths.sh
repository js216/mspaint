# Paint once more on second servers of other depths. On a 16-bit display the
# canvas was sent as 32-bit pixels, which the server read as two 16-bit
# pixels each: stripes instead of the picture. On a 30-bit display, with
# 10 bits a channel, colours were shifted right by -2 bits, which is
# undefined.
stop_app
convert -size 60x40 xc:red -fill blue -draw 'rectangle 10,10 49,29' "BMP3:$OUT/files/depth.bmp"
for depth in 16 30; do
	Xvfb -displayfd 4 -screen 0 800x600x$depth -nolisten tcp 4>"$OUT/display$depth" \
		2>"$OUT/xvfb$depth.log" &
	XD=$!
	i=0
	while [ ! -s "$OUT/display$depth" ] && [ $i -lt 100 ]; do sleep 0.1; i=$((i + 1)); done
	(
		export DISPLAY=:$(cat "$OUT/display$depth")
		cd "$OUT/files" && "$BIN" depth.bmp 2>>"$OUT/$SCENARIO.log" &
		P=$!
		W=$(timeout 10 xdotool search --sync --onlyvisible --name ' - Paint$' | head -1)
		xdotool mousemove --sync 700 500; settle 0.5
		import -window "$W" "$OUT/depth$depth.png"
		kill $P; wait $P 2>/dev/null
	)
	kill $XD; wait $XD 2>/dev/null
	check_png depth$depth
done
