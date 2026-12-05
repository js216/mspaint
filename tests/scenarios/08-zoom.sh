# Magnifier, Large Size with grid, scroll bars.
fg 16; tool rect; option 2; drag 1 70 30 90 50
fg 20; tool pencil; drag 1 75 35 85 45
tool magnifier; xdotool mousemove --sync 90 50; settle
import -window "$WID" "$OUT/magnifier-hover.png"; check_png magnifier-hover
click 1 90 50
key ctrl+g
shot zoom-grid
key ctrl+Prior
shot zoom-normal
