/* Headless checks of the raster, BMP and PNG code. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "paint.h"

static int failures;

#define CHECK(cond)                                                          \
	do {                                                                     \
		if (!(cond)) {                                                       \
			printf("  FAIL  %s:%d: %s\n", __FILE__, __LINE__, #cond);       \
			failures++;                                                      \
		}                                                                    \
	} while (0)

static int same(const Image *a, const Image *b)
{
	return a->w == b->w && a->h == b->h &&
	       !memcmp(a->px, b->px, (size_t)a->w * a->h * sizeof *a->px);
}

static Image noise(int w, int h, unsigned seed)
{
	Image im = img_new(w, h, 0);
	for (int i = 0; i < w * h; i++) {
		seed = seed * 1103515245u + 12345u;
		im.px[i] = (seed >> 8) & 0xFFFFFF;
	}
	return im;
}

static long count(const Image *im, uint32_t c)
{
	long n = 0;
	for (int i = 0; i < im->w * im->h; i++)
		n += im->px[i] == c;
	return n;
}

static void test_codecs(void)
{
	char err[256];
	for (int w = 1; w <= 9; w++) {
		Image a = noise(w, 7, (unsigned)w), b, c;
		size_t len;
		uint8_t *d = bmp_encode(&a, &len);
		CHECK(bmp_decode(d, len, &b, err, sizeof err) == 0 && same(&a, &b));
		free(d);
		d = png_encode(&a, &len);
		CHECK(png_decode(d, len, &c, err, sizeof err) == 0 && same(&a, &c));
		free(d);
		img_free(&a);
		img_free(&b);
		img_free(&c);
	}
	Image big = noise(300, 300, 9), out;
	size_t len;
	uint8_t *d = png_encode(&big, &len);
	CHECK(png_decode(d, len, &out, err, sizeof err) == 0 && same(&big, &out));
	d[len / 2] ^= 0x55;
	Image junk;
	int r = png_decode(d, len, &junk, err, sizeof err);
	if (r == 0)
		img_free(&junk);
	free(d);
	img_free(&big);
	img_free(&out);
	CHECK(bmp_decode((const uint8_t *)"BM", 2, &junk, err, sizeof err) != 0);
	CHECK(png_decode((const uint8_t *)"\x89PNG\r\n\x1a\n", 8, &junk, err, sizeof err) != 0);
}

static void test_transforms(void)
{
	Image a = noise(13, 5, 3);
	Image r1 = img_rotate(&a, 1), r2 = img_rotate(&r1, 1), r3 = img_rotate(&r2, 1),
	      r4 = img_rotate(&r3, 1);
	CHECK(r1.w == 5 && r1.h == 13);
	CHECK(same(&a, &r4));
	CHECK(img_get(&r1, 4, 0) == img_get(&a, 0, 0));
	Image f = img_flip_h(&a), ff = img_flip_h(&f), v = img_flip_v(&a), vv = img_flip_v(&v);
	CHECK(same(&a, &ff) && same(&a, &vv));
	CHECK(img_get(&f, 0, 0) == img_get(&a, 12, 0));
	Image s = img_stretch(&a, 13, 5), k = img_skew(&a, 0, 0, 0);
	CHECK(same(&a, &s) && same(&a, &k));
	Image k45 = img_skew(&a, 45, 0, 0);
	CHECK(k45.w == 13 + 5 && k45.h == 5);
	Image inv = img_dup(&a);
	img_invert(&inv);
	img_invert(&inv);
	CHECK(same(&a, &inv));
	Image *all[] = { &a, &r1, &r2, &r3, &r4, &f, &ff, &v, &vv, &s, &k, &k45, &inv };
	for (size_t i = 0; i < sizeof all / sizeof *all; i++)
		img_free(all[i]);
}

static void test_drawing(void)
{
	Image im = img_new(50, 40, 0xFFFFFF);
	draw_shape(&im, SHAPE_RECT, 5, 5, 24, 14, 1, FILL_OUTLINE, 0, 0xFF0000);
	CHECK(count(&im, 0) == 2 * 20 + 2 * 8);
	flood_fill(&im, 10, 10, 0x00FF00);
	CHECK(count(&im, 0x00FF00) == 18 * 8);
	flood_fill(&im, 40, 30, 0x0000FF);
	CHECK(count(&im, 0xFFFFFF) == 0);

	Image e = img_new(41, 41, 0xFFFFFF);
	draw_shape(&e, SHAPE_ELLIPSE, 0, 0, 40, 40, 1, FILL_SOLID, 0, 0);
	int sym = 1;
	for (int y = 0; y < 41; y++)
		for (int x = 0; x < 41; x++)
			if (img_get(&e, x, y) != img_get(&e, 40 - x, y) || img_get(&e, x, y) != img_get(&e, x, 40 - y))
				sym = 0;
	CHECK(sym);
	CHECK(img_get(&e, 20, 20) == 0 && img_get(&e, 0, 0) == 0xFFFFFF);
	draw_fill_rect(&e, 0, 0, 40, 40, 0xFFFFFF);
	draw_shape(&e, SHAPE_ELLIPSE, 0, 0, 40, 40, 2, FILL_BOTH, 0, 0xFF0000);
	CHECK(img_get(&e, 20, 20) == 0xFF0000 && img_get(&e, 20, 0) == 0 && img_get(&e, 20, 1) == 0);

	Image l = img_new(20, 20, 0xFFFFFF);
	draw_line(&l, 0, 0, 19, 19, 1, 0);
	CHECK(count(&l, 0) == 20);
	draw_line(&l, -100, 5, 100, 5, 3, 0);
	CHECK(img_get(&l, 0, 4) == 0 && img_get(&l, 19, 6) == 0);

	int sq[8] = { 2, 2, 11, 2, 11, 11, 2, 11 };
	uint8_t *m = polygon_mask(sq, 4, 0, 0, 14, 14);
	long n = 0;
	for (int i = 0; i < 14 * 14; i++)
		n += m[i];
	CHECK(n == 100);
	free(m);

	Image b = img_new(30, 30, 0xFFFFFF);
	for (int k = 0; k < NBRUSH; k++)
		draw_brush(&b, 15, 15, k, 0);
	CHECK(count(&b, 0) > 0 && img_get(&b, 0, 0) == 0xFFFFFF);
	draw_spray(&b, -50, -50, 12, 100, 0x123456);
	CHECK(count(&b, 0x123456) == 0);

	img_free(&im);
	img_free(&e);
	img_free(&l);
	img_free(&b);
}

int main(void)
{
	test_codecs();
	test_transforms();
	test_drawing();
	if (failures) {
		printf("unit: %d check(s) failed\n", failures);
		return 1;
	}
	printf("unit: all checks passed\n");
	return 0;
}
