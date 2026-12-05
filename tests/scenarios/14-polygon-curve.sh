# Polygon closed by double-click, and a two-bend curve.
fg 16; bg 17; tool polygon; option 1
drag 1 100 60 220 60
click 1 240 160
click 1 160 200
dblclick 1 90 150
fg 0; tool curve; option 2
drag 1 270 200 430 200
drag 1 300 100 300 100
drag 1 400 280 400 280
shot polygon-curve
