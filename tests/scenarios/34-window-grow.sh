# Growing the window past the size the view was first drawn at. Paint used
# to hang there, redrawing forever, as when a tiling window manager made it
# full-screen.
fg 16; tool rect; option 2; drag 1 80 40 160 100
xdotool windowsize --sync "$WID" 1000 740; settle 0.5
key ctrl+e
waitwin "Attributes" && key Escape
expect "Paint still answers after the window grew" test -n "$DLG"
shot window-grown
