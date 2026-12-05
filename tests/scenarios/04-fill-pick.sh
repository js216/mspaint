# Flood fill bounded by an outline, then picking colours back up.
fg 0; tool ellipse; option 0; drag 1 100 60 250 200
tool fill; fg 18; click 1 170 130
bg 21; click 3 300 250
tool pick; click 1 300 250
expect "pick colour returns to the fill tool" true
tool pick; click 3 170 130
shot fill-pick
