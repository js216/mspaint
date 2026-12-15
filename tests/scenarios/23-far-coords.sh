# X coordinates are 16 bits wide. A picture 16384 pixels wide at 400% ends
# 65536 pixels to the right, which wrapped around to the left edge: the
# canvas handles showed up there, and the selection's dashed outline of
# Select All lost its left and top sides.
key ctrl+e; waitwin Attributes
typetext 16384; key Tab; typetext 40; key Return; settle
key ctrl+Next; settle
shot far-coords-zoom
key ctrl+a; settle
shot far-coords-select
