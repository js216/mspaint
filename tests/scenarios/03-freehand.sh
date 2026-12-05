# Pencil, every brush shape, eraser sizes and the colour eraser.
fg 0
tool pencil; drag 1 70 40 90 70 120 45 150 80
tool brush
for b in 0 1 2 3 4 5 6 7 8 9 10 11; do
	option $b
	x=$((80 + (b % 6) * 50)); y=$((110 + (b / 6) * 50))
	drag 1 $x $y $((x + 30)) $((y + 20))
done
tool rect; option 2; drag 1 300 30 440 90
tool eraser
for s in 0 1 2 3; do option $s; drag 1 $((310 + s * 30)) 40 $((320 + s * 30)) 80; done
fg 16; tool rect; option 2; drag 1 80 230 200 300
fg 16; bg 17; tool eraser; option 3; drag 3 90 240 190 290
shot freehand
