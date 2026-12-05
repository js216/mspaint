# Every menu, plus the Zoom submenu and keyboard navigation.
for m in file edit view image colors help; do
	case $m in file) x=17 ;; edit) x=47 ;; view) x=80 ;; image) x=116 ;; colors) x=157 ;; help) x=196 ;; esac
	click 1 $x 10
	xdotool mousemove --sync $((x + 10)) 32; settle 0.2
	import -window "$WID" "$OUT/menu-$m.png"; check_png "menu-$m"
	key Escape
done
key alt+v Down Down Down Down Right
shot menu-zoom-submenu
key Escape Escape
