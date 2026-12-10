# Save through the dialog, check the file, reopen it from the command line.
mkdir -p "$OUT/files/sub"
fg 16; tool rect; option 2; drag 1 80 40 180 120
key ctrl+s
waitwin "Save As"; d=$DLG; shot dlg-save "$d"
key BackSpace; typetext "drawing"; key Return; settle 0.4
f=$OUT/files/drawing.bmp
expect "saved drawing.bmp" test -f "$f"
expect "400x300 bitmap" sh -c "[ \"\$(identify -format '%wx%h' '$f')\" = 400x300 ]"
expect "24 bits per pixel in the header" sh -c "[ \$(od -An -tu2 -j28 -N2 '$f') -eq 24 ]"
expect "red pixel at (30,30)" sh -c "[ \"\$(convert '$f' -format '%[pixel:p{30,30}]' info:)\" = 'srgb(255,0,0)' ]"
expect "title shows the file name" sh -c "xdotool getwindowname $WID | grep -q '^drawing.bmp - Paint\$'"
convert -size 50x30 xc:blue "BMP3:$OUT/files/sub/blue.bmp"
key ctrl+o; waitwin "Open"; d=$DLG; shot dlg-open "$d"
typetext "sub/blue.bmp"; key Return; settle 0.4
expect "title shows the opened file" sh -c "xdotool getwindowname $WID | grep -q '^blue.bmp - Paint\$'"
shot open-blue
# PNG files open from the command line's dialog, and save back as PNG.
convert -size 40x20 xc:lime "PNG24:$OUT/files/green.png"
key ctrl+o; waitwin "Open"; d=$DLG
typetext "$OUT/files/green.png"; key Return; settle 0.4
expect "title shows the opened PNG" sh -c "xdotool getwindowname $WID | grep -q '^green.png - Paint\$'"
shot open-green
key ctrl+s; settle 0.4
f=$OUT/files/green.png
expect "saved green.png is still a PNG" sh -c "[ \"\$(identify -format '%m %wx%h' '$f')\" = 'PNG 40x20' ]"
expect "saved PNG keeps its pixels" sh -c "[ \"\$(convert '$f' -format '%[pixel:p{5,5}]' info:)\" = 'srgb(0,255,0)' ]"
