/* Headless checks of the raster, BMP and PNG code. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "paint.h"

static int failures;

/* Paint's own allocations of 64 MB or more fail, through the hook in
 * alloc.c that main sets up, so a decoder that grows a buffer without
 * bound shows up as a failed check. Anything else that big fails here
 * too, with a warning from the sanitizer. */
const char *__asan_default_options(void);
const char *__asan_default_options(void)
{
	return "allocator_may_return_null=1:max_allocation_size_mb=64";
}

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

static void put16(uint8_t *p, uint32_t v) { p[0] = v; p[1] = v >> 8; }
static void put32(uint8_t *p, uint32_t v) { put16(p, v); put16(p + 2, v >> 16); }

/* A BMP of w x h pixels with a 40-byte header, three bitfield masks after it
 * when comp is 3, then `data` bytes of 0xFF as pixel data. Returns its size. */
static size_t make_bmp(uint8_t *b, int w, int h, int bpp, int comp, uint32_t ncolors,
                       const uint32_t *masks, size_t data)
{
	size_t off = 54 + (comp == 3 ? 12 : 0);
	memset(b, 0, off);
	b[0] = 'B';
	b[1] = 'M';
	put32(b + 2, (uint32_t)(off + data));
	put32(b + 10, (uint32_t)off);
	put32(b + 14, 40);
	put32(b + 18, (uint32_t)w);
	put32(b + 22, (uint32_t)h);
	put16(b + 26, 1);
	put16(b + 28, (uint32_t)bpp);
	put32(b + 30, (uint32_t)comp);
	put32(b + 46, ncolors);
	if (comp == 3)
		for (int i = 0; i < 3; i++)
			put32(b + 54 + 4 * i, masks[i]);
	memset(b + off, 0xFF, data);
	return off + data;
}

static void test_bmp_headers(void)
{
	char err[256];
	uint8_t b[256];
	Image im;
	/* Depths other than 1, 2, 4, 8, 16, 24 and 32 bits are refused, not read
	 * past the end of each row. */
	for (int bpp = 0; bpp <= 33; bpp++) {
		if (bpp == 1 || bpp == 2 || bpp == 4 || bpp == 8 || bpp == 16 || bpp == 24 || bpp == 32)
			continue;
		size_t len = make_bmp(b, 7, 3, bpp, 0, 0, NULL, 12);
		CHECK(bmp_decode(b, len, &im, err, sizeof err) != 0);
	}
	/* Nothing wider or higher than IMG_MAX opens. */
	size_t big = make_bmp(b, IMG_MAX + 1, 1, 24, 0, 0, NULL, 16);
	CHECK(bmp_decode(b, big, &im, err, sizeof err) != 0);
	big = make_bmp(b, 1, IMG_MAX + 1, 24, 0, 0, NULL, 16);
	CHECK(bmp_decode(b, big, &im, err, sizeof err) != 0);
	/* The top-down marker is a negative height, and -INT32_MIN does not
	 * exist. */
	big = make_bmp(b, 1, INT32_MIN, 24, 0, 0, NULL, 16);
	CHECK(bmp_decode(b, big, &im, err, sizeof err) != 0);
	/* Bitfield masks with gaps keep every channel within 0..255. */
	static const uint32_t gappy[3] = { 0xF00F, 0x0FF0, 0x0000 };
	size_t len = make_bmp(b, 2, 2, 16, 3, 0, gappy, 8);
	im.px = NULL;
	CHECK(bmp_decode(b, len, &im, err, sizeof err) == 0);
	if (im.px) {
		CHECK(im.px[0] == 0xFFFF00);
		img_free(&im);
	}
	/* A headerless bitmap (as on the clipboard) with a colour count beyond
	 * 2^bpp still finds its pixels after the two palette entries; the
	 * count's 0x40000001 * 4 bytes would wrap to 4 in 32 bits. */
	len = make_bmp(b, 1, 1, 1, 0, 0x40000001u, NULL, 12);
	memset(b + 54, 0x00, 4);  /* entry 0: black */
	memset(b + 62, 0x00, 4);  /* the one row: index 0 */
	im.px = NULL;
	CHECK(bmp_decode(b + 14, len - 14, &im, err, sizeof err) == 0);
	if (im.px) {
		CHECK(im.px[0] == 0x000000);
		img_free(&im);
	}
}

struct bits {
	uint8_t *p;
	size_t n;
	int nb;
};

/* Appends a Huffman code of `len` bits, most significant bit first. */
static void put_code(struct bits *b, unsigned code, int len)
{
	for (int i = len - 1; i >= 0; i--) {
		if (b->nb == 0)
			b->p[b->n++] = 0;
		b->p[b->n - 1] |= (uint8_t)((code >> i & 1) << b->nb);
		b->nb = (b->nb + 1) & 7;
	}
}

static uint8_t *chunk(uint8_t *o, const char *type, const uint8_t *data, size_t n)
{
	o[0] = n >> 24; o[1] = n >> 16; o[2] = n >> 8; o[3] = n;
	memcpy(o + 4, type, 4);
	if (n)
		memcpy(o + 8, data, n);
	memset(o + 8 + n, 0, 4);
	return o + 12 + n;
}

static void test_png_bomb(void)
{
	/* A 1x1 RGB picture needs 4 bytes of image data; this stream holds
	 * a zero and then 800,000 copies of 258 bytes, about 200 MB. */
	size_t copies = 800000;
	uint8_t *z = malloc(copies * 2 + 64);
	struct bits b = { z, 0, 0 };
	z[b.n++] = 0x78;
	z[b.n++] = 0x01;
	put_code(&b, 1, 1);               /* last block */
	put_code(&b, 1, 1);               /* fixed Huffman codes, type 1, */
	put_code(&b, 0, 1);               /* sent low bit first */
	put_code(&b, 0x30, 8);            /* literal 0 */
	for (size_t i = 0; i < copies; i++) {
		put_code(&b, 0xC5, 8);        /* length 258 */
		put_code(&b, 0, 5);           /* distance 1 */
	}
	put_code(&b, 0, 7);               /* end of block */
	memset(z + b.n, 0, 4);            /* Adler-32, not checked */
	size_t zlen = b.n + 4;
	uint8_t *png = malloc(zlen + 64);
	memcpy(png, "\x89PNG\r\n\x1a\n", 8);
	static const uint8_t ihdr[13] = { 0, 0, 0, 1, 0, 0, 0, 1, 8, 2, 0, 0, 0 };
	uint8_t *o = chunk(png + 8, "IHDR", ihdr, 13);
	o = chunk(o, "IDAT", z, zlen);
	o = chunk(o, "IEND", NULL, 0);
	char err[256];
	Image im = { 0, 0, NULL };
	CHECK(png_decode(png, (size_t)(o - png), &im, err, sizeof err) == 0);
	if (im.px) {
		CHECK(im.w == 1 && im.h == 1 && im.px[0] == 0);
		img_free(&im);
	}
	free(z);
	free(png);
}

/* An empty IDAT chunk, here before the one with the data, adds nothing. */
static void test_png_empty_idat(void)
{
	Image a = noise(3, 2, 5), out = { 0, 0, NULL };
	size_t len;
	uint8_t *d = png_encode(&a, &len);
	uint8_t *p = malloc(len + 12);
	memcpy(p, d, 8 + 25);                 /* signature and IHDR */
	uint8_t *o = chunk(p + 8 + 25, "IDAT", NULL, 0);
	memcpy(o, d + 8 + 25, len - 8 - 25);  /* IDAT and IEND */
	char err[256];
	CHECK(png_decode(p, len + 12, &out, err, sizeof err) == 0 && same(&a, &out));
	img_free(&out);
	img_free(&a);
	free(d);
	free(p);
}

/* Something endless, or not a picture at all, is recognised from its first
 * bytes rather than read whole. */
static void test_load_endless(void)
{
	char err[256];
	Image im = { 0, 0, NULL };
	CHECK(img_load("/dev/zero", &im, err, sizeof err) != 0);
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

/* Out of memory (allocations of 64 MB or more fail here, see main), the
 * image functions return px NULL and the
 * others report failure; they used to abort. */
static void test_out_of_memory(void)
{
	Image big = img_new(8192, 4096, 0);
	CHECK(!big.px);
	Image src = img_new(8192, 1024, 0);
	CHECK(src.px != NULL);
	if (src.px) {
		Image s = img_stretch(&src, 8192, 4096);
		CHECK(!s.px);
		Image r = img_skew(&src, 0, 80, 0);
		CHECK(!r.px);
		Image c = img_crop(&src, 0, 0, 8192, 4096, 0);
		CHECK(!c.px);
	}
	img_free(&src);
	int tri[6] = { 0, 0, 9000, 0, 0, 9000 };
	CHECK(polygon_mask(tri, 3, 0, 0, 9000, 9000) == NULL);
	char err[256];
	static uint8_t b[54 + 32768];
	Image im;
	/* 32 KB of RLE may stand for 8192 x 4096 pixels: 128 MB */
	size_t len = make_bmp(b, 8192, 4096, 8, 1, 0, NULL, 32768);
	CHECK(bmp_decode(b, len, &im, err, sizeof err) != 0 &&
	      !strncmp(err, NOMEM_MSG, strlen(NOMEM_MSG)));
}

/* Tiny files that claim the largest picture are refused before it is
 * allocated: an attempt would fail here (see main) with a message about
 * memory. They used to allocate up to a gigabyte. */
static void test_tiny_claims(void)
{
	char err[256];
	uint8_t b[128];
	Image im;
	size_t len = make_bmp(b, IMG_MAX, IMG_MAX, 24, 0, 0, NULL, 4);
	CHECK(bmp_decode(b, len, &im, err, sizeof err) != 0 &&
	      strncmp(err, NOMEM_MSG, strlen(NOMEM_MSG)) != 0);
	/* 2 x 2 at 24 bits: rows of 6 bytes padded to 8, and the last row's
	 * padding may be left out, but not a byte of its pixels */
	len = make_bmp(b, 2, 2, 24, 0, 0, NULL, 14);
	im.px = NULL;
	CHECK(bmp_decode(b, len, &im, err, sizeof err) == 0);
	img_free(&im);
	CHECK(bmp_decode(b, len - 1, &im, err, sizeof err) != 0);
	len = make_bmp(b, IMG_MAX, IMG_MAX, 8, 1, 0, NULL, 4);
	b[54] = 0;  /* end of bitmap */
	b[55] = 1;
	CHECK(bmp_decode(b, len, &im, err, sizeof err) != 0 &&
	      strncmp(err, NOMEM_MSG, strlen(NOMEM_MSG)) != 0);
	/* a PNG of IMG_MAX x IMG_MAX whose data is one stored block of 4 bytes */
	uint8_t p[128], *o = p;
	memcpy(o, "\x89PNG\r\n\x1a\n", 8);
	uint8_t ihdr[13] = { 0, 0, IMG_MAX >> 8, 0, 0, 0, IMG_MAX >> 8, 0, 8, 2, 0, 0, 0 };
	o = chunk(o + 8, "IHDR", ihdr, 13);
	static const uint8_t z[] = { 0x78, 0x01, 1, 4, 0, 0xFB, 0xFF, 0, 0, 0, 0, 0, 0x04, 0, 0x01 };
	o = chunk(o, "IDAT", z, sizeof z);
	o = chunk(o, "IEND", NULL, 0);
	CHECK(png_decode(p, (size_t)(o - p), &im, err, sizeof err) != 0 &&
	      strncmp(err, NOMEM_MSG, strlen(NOMEM_MSG)) != 0);
	/* 8192 x 8192 needs 192 MB of rows, which 1 MB of zeros (a run of
	 * 8 zero rows here) cannot pass for: refused before 256 MB of
	 * picture is allocated */
	static uint8_t big[(1 << 20) + 256], zz[1 << 20];
	o = big;
	memcpy(o, "\x89PNG\r\n\x1a\n", 8);
	ihdr[2] = ihdr[6] = 8192 >> 8;
	o = chunk(o + 8, "IHDR", ihdr, 13);
	zz[0] = 0x78;
	zz[1] = 0x01;
	zz[2] = 1;  /* one final stored block of 65535 zeros, then junk */
	zz[3] = zz[4] = 0xFF;
	o = chunk(o, "IDAT", zz, sizeof zz);
	o = chunk(o, "IEND", NULL, 0);
	CHECK(png_decode(big, (size_t)(o - big), &im, err, sizeof err) != 0 &&
	      strncmp(err, NOMEM_MSG, strlen(NOMEM_MSG)) != 0);
}

int main(void)
{
	/* "/" always exists, so the hook is always on */
	setenv("MSPAINT_ALLOC_FAIL", "67108864:0:/", 1);
	test_codecs();
	test_bmp_headers();
	test_png_bomb();
	test_png_empty_idat();
	test_load_endless();
	test_transforms();
	test_drawing();
	test_out_of_memory();
	test_tiny_claims();
	if (failures) {
		printf("unit: %d check(s) failed\n", failures);
		return 1;
	}
	printf("unit: all checks passed\n");
	return 0;
}
