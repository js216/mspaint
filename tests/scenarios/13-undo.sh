# Three levels of undo, then Repeat.
fg 0; tool rect; option 0
drag 1 80 40 120 80; drag 1 140 40 180 80; drag 1 200 40 240 80; drag 1 260 40 300 80
key ctrl+z ctrl+z ctrl+z ctrl+z
shot undo-three
key ctrl+y F4
shot undo-repeat
