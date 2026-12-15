# Undo of a selection move, then Redo, brings the moved pixels back, not
# only the hole they left: Undo used to drop the floating selection.
fg 16; bg 14; tool rect; option 1; drag 1 80 40 180 120
tool select
drag 1 70 30 190 130
drag 1 120 80 300 160
key ctrl+z
shot redo-move-undone
key ctrl+y
shot redo-move
