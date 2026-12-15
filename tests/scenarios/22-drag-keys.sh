# Keys pressed while a mouse button is down do nothing but Esc: Ctrl+Z in
# the middle of a line or polygon used to pop the undo entry the drag
# restores from, and the next motion read before the undo array.
held() { xdotool key "$@"; settle 0.1; }
tool line
xdotool mousemove --sync 80 60 mousedown 1; xdotool mousemove --sync 140 100
held ctrl+z
xdotool mousemove --sync 200 80 mouseup 1; settle
tool polygon
click 1 80 150
xdotool mousemove --sync 160 150 mousedown 1; xdotool mousemove --sync 160 200
held ctrl+z
xdotool mousemove --sync 120 220 mouseup 1; settle
dblclick 1 80 210; settle
# A dialog opened mid-stroke would leave the stroke going after it closed.
tool pencil
xdotool mousemove --sync 250 60 mousedown 1; xdotool mousemove --sync 300 60
held ctrl+e; settle 0.3
xdotool mouseup 1; settle
expect "no dialog opened mid-stroke" sh -c "! xdotool search --onlyvisible --name '^Attributes\$' >/dev/null"
xdotool mousemove --sync 300 120; settle
# Esc still cancels the drag.
tool rect
xdotool mousemove --sync 250 150 mousedown 1; xdotool mousemove --sync 330 220
held Escape
xdotool mouseup 1; settle
shot drag-keys
