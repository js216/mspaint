# A message about a long path was as wide as the path, so its buttons could
# end up off the screen; long lines now wrap at 5/8 of the screen's width.
name=$(printf '%0240d' 0 | tr 0 x).bmp
convert -size 4x4 xc:white "BMP3:$OUT/files/$name"
key ctrl+s; waitwin "Save As"
key BackSpace; xdotool type --delay 1 "$name"; key Return
count() { xdotool search --onlyvisible --name '^Save As$' | wc -l; }
i=0
while [ "$(count)" != 2 ] && [ $i -lt 100 ]; do sleep 0.1; i=$((i + 1)); done
widest=0
for w in $(xdotool search --onlyvisible --name '^Save As$'); do
	ww=$(xdotool getwindowgeometry "$w" | sed -n 's/.*Geometry: \([0-9]*\)x.*/\1/p')
	[ "$ww" -gt "$widest" ] && widest=$ww && msg=$w
done
expect "the replace question fits on the screen" [ "$widest" -le 1024 ]
shot long-message "$msg"
key n; settle; key Escape; settle
rm -f "$OUT/files/$name"
