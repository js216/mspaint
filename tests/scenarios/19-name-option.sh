# -name sets the WM_CLASS instance name; the picture is the first argument
# that is not an option.
convert -size 30x20 xc:blue "PNG24:$OUT/files/named.png"
start_app -name 'dwm@0:3' named.png
expect "instance name from -name" sh -c "xdotool search --classname '^dwm@0:3\$' | grep -qx $WID"
expect "class name stays Mspaint" sh -c "xdotool search --class '^Mspaint\$' | grep -qx $WID"
expect "title shows the file after -name" sh -c "xdotool getwindowname $WID | grep -q '^named.png - Paint\$'"
shot name-option
stop_app
start_app named.png
expect "default instance name is mspaint" sh -c "xdotool search --classname '^mspaint\$' | grep -qx $WID"
stop_app
expect "-name without a value is an error" sh -c "! '$BIN' -name 2>/dev/null"
