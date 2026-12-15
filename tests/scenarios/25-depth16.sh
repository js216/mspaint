# On a 16-bit display the canvas was sent as 32-bit pixels, which the server
# read as two 16-bit pixels each: stripes instead of the picture. This runs
# Paint once more on a second, 16-bit server.
stop_app
convert -size 60x40 xc:red -fill blue -draw 'rectangle 10,10 49,29' "BMP3:$OUT/files/d16.bmp"
Xvfb -displayfd 4 -screen 0 800x600x16 -nolisten tcp 4>"$OUT/display16" 2>"$OUT/xvfb16.log" &
X16=$!
i=0
while [ ! -s "$OUT/display16" ] && [ $i -lt 50 ]; do sleep 0.1; i=$((i + 1)); done
(
	export DISPLAY=:$(cat "$OUT/display16")
	cd "$OUT/files" && "$BIN" d16.bmp 2>>"$OUT/$SCENARIO.log" &
	P=$!
	W=$(timeout 10 xdotool search --sync --onlyvisible --name ' - Paint$' | head -1)
	xdotool mousemove --sync 700 500; settle 0.5
	import -window "$W" "$OUT/depth16.png"
	kill $P; wait $P 2>/dev/null
)
kill $X16; wait $X16 2>/dev/null
check_png depth16
