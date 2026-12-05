# Rectangular selections: move, copy, flip, stretch, transparent drag.
fg 16; bg 14; tool rect; option 1; drag 1 80 40 180 120
fg 20; tool ellipse; option 2; drag 1 110 60 150 100
tool select
drag 1 70 30 190 130
drag 1 120 80 300 120
xdotool keydown ctrl; drag 1 300 120 300 230; xdotool keyup ctrl
key ctrl+r; waitwin "Flip and Rotate"; d=$DLG; key alt+v Return; settle
xdotool mousemove --sync 1 1
handle_x=$((62 + 240 + 120 + 1)); handle_y=$((26 + 154 + 100 + 1))
drag 1 $handle_x $handle_y $((handle_x + 30)) $((handle_y + 15))
key Escape
fg 0; tool pencil; drag 1 380 40 420 80 440 40
tool select; option 1; drag 1 370 30 450 90; drag 1 400 60 140 80
key Escape
shot selection
