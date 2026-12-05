# Closed shapes in each fill style, line widths, constrained lines.
fg 16; bg 20
y=40
for t in rect ellipse rrect; do
	tool $t
	x=80
	for m in 0 1 2; do
		option $m
		drag 1 $x $y $((x + 60)) $((y + 40))
		x=$((x + 80))
	done
	y=$((y + 55))
done
tool rect; option 1; drag 3 330 40 380 80
tool line
for w in 0 1 2 3 4; do option $w; drag 1 80 $((215 + w * 10)) 200 $((210 + w * 10)); done
fg 0
xdotool keydown shift; drag 1 250 220 330 235; drag 1 250 230 330 300; xdotool keyup shift
xdotool keydown shift; tool ellipse; drag 1 350 200 400 290; xdotool keyup shift
shot shapes
