# Text with more than 512 lines: the layout kept only the first 512, so
# later lines were not drawn and the caret stayed on line 512.
key ctrl+e; waitwin Attributes
typetext 120; key Tab; typetext 10900; key Return; settle
tool text
click 1 70 40
xdotool key --delay 5 --repeat 530 Return
typetext "end"; settle 15
# Scroll to the bottom of the picture.
xdotool mousemove --sync 300 200 click --repeat 300 --delay 2 5; settle 1
shot text-lines
