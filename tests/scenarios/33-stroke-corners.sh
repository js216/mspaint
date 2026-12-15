# A pencil stroke passes through every point the pointer went, even when
# Paint was too busy to keep up: piled-up motion was skipped to the latest
# point, cutting the stroke's corners. Stopping Paint while the pointer
# moves piles the motion up for certain.
fg 0; tool pencil
xdotool mousemove --sync 70 40 mousedown 1; settle 0.3
kill -STOP "$APP"
xdotool mousemove --sync 90 70 mousemove --sync 120 45 mousemove --sync 150 80
kill -CONT "$APP"; settle 0.3
xdotool mouseup 1; settle
shot stroke-corners
