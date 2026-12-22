# Zoom In and Zoom Out from the keys, the menu and Ctrl+wheel.
fg 16; tool rect; option 2; drag 1 70 30 90 50
fg 20; tool pencil; drag 1 75 35 85 45
key ctrl+equal
shot zoomstep-key-in
key ctrl+minus
shot zoomstep-key-out
# Ctrl+wheel keeps the pixel under the cursor in place.
xdotool mousemove --sync 85 45 keydown ctrl click 4 click 4 keyup ctrl; settle
shot zoomstep-wheel-in
xdotool mousemove --sync 85 45 keydown ctrl click 5 keyup ctrl; settle
shot zoomstep-wheel-out
# Ctrl++ (Shift+=) and the keypad keys work too; the menu stops at 800%.
key ctrl+Prior
key ctrl+plus ctrl+KP_Add ctrl+plus ctrl+plus ctrl+plus ctrl+plus ctrl+plus ctrl+plus
key alt+v; key z
shot zoomstep-menu-max
key Escape Escape
key ctrl+KP_Subtract
shot zoomstep-keypad-out
