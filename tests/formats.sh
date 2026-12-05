#!/bin/sh
# Decodes pictures in many BMP and PNG variants and compares the result with
# ImageMagick's reading of the same file.
set -u
here=$(cd "$(dirname "$0")" && pwd)
dump=$here/imgdump
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cd "$tmp"
convert -size 97x61 gradient:red-blue -fill yellow -draw 'circle 40,30 40,10' \
	-fill black -draw 'line 0,0 96,60' src.png
convert src.png -colors 2 -type palette BMP3:bmp1.bmp
convert src.png -colors 16 -type palette BMP3:bmp4.bmp
convert src.png -colors 200 -type palette BMP3:bmp8.bmp
convert src.png -colors 200 -type palette -compress RLE BMP3:bmp8rle.bmp
convert src.png -colors 12 -type palette -compress RLE BMP3:bmp4rle.bmp
convert src.png -type truecolor BMP3:bmp24.bmp
convert src.png -type truecoloralpha -alpha on BMP:bmp32.bmp
convert src.png -define bmp:subtype=RGB565 BMP:bmp565.bmp
convert src.png -define bmp:subtype=RGB555 BMP:bmp555.bmp
convert src.png -colorspace gray -depth 1 -type bilevel PNG:png-gray1.png
convert src.png -colorspace gray -depth 2 PNG8:png-gray2.png 2>/dev/null || true
convert src.png -colorspace gray -depth 4 -define png:bit-depth=4 -define png:color-type=0 PNG:png-gray4.png
convert src.png -colorspace gray -define png:color-type=0 PNG:png-gray8.png
convert src.png -colorspace gray -depth 16 -define png:color-type=0 PNG:png-gray16.png
convert src.png -colors 16 PNG8:png-pal.png
convert src.png -define png:color-type=2 PNG24:png-rgb8.png
convert src.png -depth 16 -define png:color-type=2 PNG48:png-rgb16.png
convert src.png -interlace PNG -define png:color-type=2 PNG24:png-adam7.png
convert src.png -define png:compression-level=0 PNG24:png-stored.png
convert src.png -define png:compression-strategy=1 PNG24:png-fixed.png
convert -size 40x30 xc:none -fill '#00800080' -draw 'circle 20,15 20,2' PNG32:png-rgba.png
convert -size 40x30 xc:none -fill '#40404080' -draw 'circle 20,15 20,2' \
	-define png:color-type=4 PNG:png-graya.png
failed=0
for f in bmp*.bmp png*.png; do
	[ -f "$f" ] || continue
	if ! "$dump" "$f" out.ppm; then
		echo "  FAIL  $f (not decoded)"
		failed=$((failed + 1))
		continue
	fi
	convert "$f" -background white -flatten -alpha off -type TrueColor PNG24:ref.png
	ae=$(compare -metric AE -fuzz 1% ref.png out.ppm null: 2>&1)
	if [ "$ae" = 0 ]; then
		echo "  ok    $f"
	else
		echo "  FAIL  $f ($ae pixels differ)"
		failed=$((failed + 1))
	fi
done
[ $failed = 0 ] && echo "formats: all checks passed" || { echo "formats: $failed failed"; exit 1; }
