# Free-form selection: delete leaves the background, invert works on it.
fg 4; tool rect; option 2; drag 1 80 40 300 200
bg 17; tool freesel
drag 1 120 60 200 70 260 150 180 180 110 140
key Delete
tool freesel; drag 1 200 100 280 110 290 190 210 190
key ctrl+i
key Escape
shot freeform
