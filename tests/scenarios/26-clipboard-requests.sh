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
