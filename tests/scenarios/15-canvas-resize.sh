# Dragging the corner handle and Image > Attributes.
drag 1 463 327 520 380
shot resize-handle
key ctrl+e; waitwin Attributes; d=$DLG
typetext 120; key Tab; typetext 90; key Return; settle
shot resize-attributes
