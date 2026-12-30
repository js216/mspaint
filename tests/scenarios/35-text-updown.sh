# Up and Down move the caret between the lines of a text box, to the
# place nearest where it was; they stop at the first and last lines.
tool text
drag 1 80 120 300 200
typetext "abcdef"
key Return
typetext "xy"
# From after "xy", Up lands near "ab", Down comes back to the second line.
key Up; typetext "1"
key Down; typetext "2"
key Down; typetext "3"
key Up Up Up; typetext "4"
shot text-updown
key Escape
# In a narrow box the text wraps, the space at each break staying at the
# end of its line; Up and Down move between the wrapped lines.
tool text
drag 1 320 100 455 290
typetext "abcdefg hijklmn opqrstu"
key Up Up; typetext "<"
shot text-updown-wrap
key Escape
# Lines past the picture's bottom edge are cut off, and so is the caret:
# it was drawn on the grey workspace below the picture.
tool text
drag 1 80 280 200 320
typetext "a"
key Return Return Return
shot text-caret-bottom
key Escape
