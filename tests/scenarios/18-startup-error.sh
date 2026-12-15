# A picture that fails to load at startup shows its error before the main
# window maps; closing the error leaves Paint running with a blank picture.
stop_app
(cd "$OUT/files" && exec "$BIN" missing.bmp) 2>>"$OUT/$SCENARIO.log" &
APP=$!
waitwin "Paint" && shot startup-error "$DLG"
key Return
WID=$(timeout 5 xdotool search --sync --onlyvisible --name ' - Paint$' | head -1)
expect "still running after the error" kill -0 "$APP" 2>/dev/null
if [ -n "$WID" ]; then
	expect "title shows an untitled picture" sh -c "xdotool getwindowname $WID | grep -q '^untitled - Paint\$'"
	xdotool windowfocus --sync "$WID"
	shot startup-error-main
else
	expect "main window maps after the error" false
fi
