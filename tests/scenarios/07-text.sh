# Text tool with the floating Fonts palette.
tool text
drag 1 80 120 300 160
typetext "Hello, 98!"
key Return
typetext "Second line"
shot text-editing
key Escape
tool text
click 1 450 60; click 1 476 60
fg 16; drag 1 80 200 380 260
typetext "Bold italic"
shot text-bold-italic
