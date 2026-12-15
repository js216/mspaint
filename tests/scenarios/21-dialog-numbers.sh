# A number too big for an int is out of range, not wrapped around:
# 4294967396 is 2^32 + 100, which atoi turned into 100 percent.
key ctrl+w; waitwin "Stretch and Skew"; sk=$DLG
typetext 4294967396; key Return
waitwin "Paint" && shot dialog-numbers-stretch "$DLG"
key Return; settle
xdotool windowfocus --sync "$sk"; key Escape; settle
shot dialog-numbers-unchanged
