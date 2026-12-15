# Stretch and Skew refuses a result beyond the largest picture size, rather
# than trying to allocate it: 89 degrees both ways would make 400x300 into
# about 17588 x 1007616 pixels.
key ctrl+w; waitwin "Stretch and Skew"; sk=$DLG
key Tab Tab; typetext 89; key Tab; typetext 89; key Return
waitwin "Paint" && shot size-limit-message "$DLG"
key Return; settle
expect "Stretch and Skew stays open" sh -c "xdotool search --onlyvisible --name '^Stretch and Skew\$' | grep -qx $sk"
xdotool windowfocus --sync "$sk"; key Escape; settle
expect "still running after the refusal" kill -0 "$APP" 2>/dev/null
shot size-limit-unchanged
