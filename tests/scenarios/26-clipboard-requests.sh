# Answering a clipboard request writes to the asking client's window. If
# the client has quit by then, that fails with BadWindow, which ended Paint.
tool select; drag 1 70 30 150 90
key ctrl+c; settle 0.3
for t in TARGETS image/png image/bmp; do
	"$here/xgone" "$t"; settle 0.3
done
expect "still running after requests from gone windows" kill -0 "$APP" 2>/dev/null
timeout 3 xclip -selection clipboard -t image/png -o >"$OUT/clip2.png" 2>/dev/null
expect "the clipboard still works" sh -c "[ \"\$(identify -format '%wx%h' '$OUT/clip2.png')\" = 80x60 ]"
# A copy too big for one X request goes out in INCR chunks.
key Escape
key ctrl+e; waitwin Attributes
typetext 2600; key Tab; typetext 2400; key Return; settle
fg 16; tool rect; option 2; drag 1 80 40 140 80
key ctrl+a; key ctrl+c; settle 0.5
for f in png bmp; do
	timeout 30 xclip -selection clipboard -t image/$f -o >"$OUT/big-copy.$f" 2>/dev/null
	expect "the $f copy arrives whole" sh -c "[ \"\$(identify -format '%wx%h' '$OUT/big-copy.$f')\" = 2600x2400 ]"
	expect "the $f copy keeps its pixels" sh -c "[ \"\$(convert '$OUT/big-copy.$f' -format '%[pixel:p{30,30}]' info:)\" = 'srgb(255,0,0)' ]"
done
