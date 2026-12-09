# Copy to and paste from other X clients.
fg 16; tool rect; option 2; drag 1 80 40 140 80
tool select; drag 1 70 30 150 90
key ctrl+c; settle 0.3
t=$(timeout 3 xclip -selection clipboard -t TARGETS -o 2>/dev/null | tr '\n' ' ')
expect "offers image/png and image/bmp" sh -c "echo '$t' | grep -q 'image/png' && echo '$t' | grep -q 'image/bmp'"
timeout 3 xclip -selection clipboard -t image/png -o >"$OUT/clip.png" 2>/dev/null
expect "PNG copy is 80x60" sh -c "[ \"\$(identify -format '%wx%h' '$OUT/clip.png')\" = 80x60 ]"
key Escape
convert -size 60x40 xc:green -fill yellow -draw 'circle 30,20 30,5' "BMP3:$OUT/ext.bmp"
xclip -selection clipboard -t image/bmp -i "$OUT/ext.bmp"; settle 0.3
key ctrl+v; settle 0.5
shot paste-external
key Escape
convert -size 120x80 xc:'#336699' -fill white -draw 'rectangle 10,10 60,40' "$OUT/screen.png"
xclip -selection clipboard -t image/png -i "$OUT/screen.png"; settle 0.3
key ctrl+v; settle 0.5
shot paste-png
key Escape
convert -size 500x350 xc:'#993366' "$OUT/big.png"
xclip -selection clipboard -t image/png -i "$OUT/big.png"; settle 0.3
key ctrl+v; settle 0.5
expect "pasting a larger image asks nothing" sh -c "! xdotool search --onlyvisible --name '^Paint\$' >/dev/null"
key Escape; key ctrl+a; key ctrl+c; settle 0.3
timeout 3 xclip -selection clipboard -t image/png -o >"$OUT/enlarged.png" 2>/dev/null
expect "bitmap enlarged to 500x350" sh -c "[ \"\$(identify -format '%wx%h' '$OUT/enlarged.png')\" = 500x350 ]"
