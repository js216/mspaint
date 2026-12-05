# Each dialog, captured on its own.
fg 0; tool rect; drag 1 80 40 120 80
dialog() {
	key "$1"; waitwin "$2"; d=$DLG; shot "$3" "$d"; key Escape
}
dialog ctrl+e "Attributes" dlg-attributes
dialog ctrl+r "Flip and Rotate" dlg-flip
dialog ctrl+w "Stretch and Skew" dlg-stretch
dialog ctrl+n "Paint" dlg-save-prompt
key alt+v Down Down Down Down Right Down Down Return
waitwin "Custom Zoom"; d=$DLG; shot dlg-zoom "$d"; key Escape
key alt+c Return; waitwin "Edit Colors"; d=$DLG; shot dlg-colors "$d"; key Escape
key alt+h Up Return; waitwin "About Paint"; d=$DLG; shot dlg-about "$d"; key Escape
