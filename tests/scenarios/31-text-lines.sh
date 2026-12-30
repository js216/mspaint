# Text with more than 512 lines: the layout kept only the first 512, so
# later lines were not drawn and the caret stayed on line 512.
key ctrl+e; waitwin Attributes
typetext 120; key Tab; typetext 10900; key Return; settle
tool text
click 1 70 40
# 513 lines at the default 22 pt would be taller than the largest
# picture; 12 pt from the size box keeps them in.
click 1 415 60; key Down Down Down Down Down Return; settle
xdotool key --delay 5 --repeat 530 Return
typetext "end"
# Scroll to the bottom of the picture.
xdotool mousemove --sync 300 200 click --repeat 300 --delay 2 5; settle 1
# Paint takes a while over the keystrokes, more under the sanitizers.
shot_wait text-lines 30
