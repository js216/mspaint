/* imgdump IN OUT.ppm: decodes a BMP or PNG with Paint's readers. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "paint.h"

int main(int argc, char **argv)
{
	if (argc != 3)
		return 2;
	FILE *f = fopen(argv[1], "rb");
	if (!f)
		return 1;
	static uint8_t buf[64 << 20];
	size_t n = fread(buf, 1, sizeof buf, f);
	fclose(f);
	Image im;
	char err[256];
	int r = n >= 2 && buf[0] == 'B' && buf[1] == 'M' ? bmp_decode(buf, n, &im, err, sizeof err)
	                                                  : png_decode(buf, n, &im, err, sizeof err);
	if (r) {
		fprintf(stderr, "%s: %s\n", argv[1], err);
		return 1;
	}
	f = fopen(argv[2], "wb");
	fprintf(f, "P6 %d %d 255\n", im.w, im.h);
	for (int i = 0; i < im.w * im.h; i++) {
		fputc(im.px[i] >> 16, f);
		fputc(im.px[i] >> 8, f);
		fputc(im.px[i], f);
	}
	fclose(f);
	return 0;
}
