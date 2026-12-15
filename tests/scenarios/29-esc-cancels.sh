# Esc between the clicks of a polygon or curve cancels the drawing, as
# the help says and as Esc does during a drag; it used to finish it.
fg 0; tool line; option 0
drag 1 80 300 300 300
tool polygon; option 0
drag 1 100 60 220 60
click 1 240 160
key Escape
tool curve; option 2
drag 1 270 200 430 200
drag 1 300 100 300 100
key Escape
# Undo now takes back the line, the last thing drawn.
shot esc-cancels
key ctrl+z
shot esc-cancels-undo
