# A path longer than PATH_MAX was cut off where it hit the limit, and the
# file was saved under what was left. This name runs "sub/../" up to the
# limit so that the cut leaves ".../sub/../a", a file Paint was never told.
mkdir -p "$OUT/files/sub"
dir=$(realpath "$OUT/files")
n=$((4093 - ${#dir}))
name="sub$(printf '%*s' $((n % 7)) '' | tr ' ' /)/../"
i=0
while [ $i -lt $((n / 7 - 1)) ]; do name="${name}sub/../"; i=$((i + 1)); done
name="${name}abcdef.bmp"
key ctrl+s; waitwin "Save As"
key BackSpace; xdotool type --delay 1 "$name"; key Return
# Paint takes a while to work through 4000 keystrokes; wait for the answer.
count() { xdotool search --onlyvisible --name '^Save As$' | wc -l; }
i=0
while [ "$(count)" != 2 ] && [ $i -lt 600 ]; do sleep 0.1; i=$((i + 1)); done
expect "too long a name is refused" [ "$(count)" = 2 ]
key Return; settle; key Escape; settle
expect "nothing saved under a cut-off name" sh -c "! ls '$OUT/files' | grep -qx 'a\(.bmp\)\?'"
