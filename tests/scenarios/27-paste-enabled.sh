# After another client took the clipboard and quit, there is nothing to
# paste, even though Paint still keeps its own last copy: Paste is
# disabled, rather than enabled and then saying the clipboard is empty.
tool select; drag 1 70 30 150 90
key ctrl+c; settle 0.3
echo text | xclip -quiet -selection clipboard -i >/dev/null 2>&1 &
XC=$!
settle 0.5
kill $XC; wait $XC 2>/dev/null; settle 0.3
key Escape
key ctrl+v; settle 0.5
expect "Ctrl+V does nothing" sh -c "! xdotool search --onlyvisible --name '^Paint\$' >/dev/null"
key Escape
click 1 47 10; xdotool mousemove --sync 57 32; settle 0.2
shot paste-disabled
key Escape
