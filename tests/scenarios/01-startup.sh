# Fresh window with the default 400x300 picture.
shot startup
tool select; xdotool mousemove --sync 30 60; settle 0.3
import -window "$WID" "$OUT/tooltip.png"; check_png tooltip
