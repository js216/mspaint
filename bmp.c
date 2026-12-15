#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "paint.h"

static uint32_t rd16(const uint8_t *p) { return p[0] | p[1] << 8; }
static uint32_t rd32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static void wr16(uint8_t *p, uint32_t v) { p[0] = v; p[1] = v >> 8; }
static void wr32(uint8_t *p, uint32_t v) { p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24; }

#define BMP_RLE_RATIO 1024

static int fail(char *err, size_t n, const char *msg)
{
	snprintf(err, n, "%s", msg);
	return -1;
}

/* Extracts the channel selected by `mask` and scales it to 0..255. */
static uint32_t chan(uint32_t v, uint32_t mask)
{
	if (!mask)
		return 0;
	int shift = 0, bits = 0;
	while (!(mask >> shift & 1))
		shift++;
	while (shift + bits < 32 && mask >> (shift + bits) & 1)
		bits++;
	/* Only the lowest run of set bits counts: a mask with gaps would
	 * otherwise give values above 255 that spill into the next channel. */
	uint32_t max = (bits >= 32) ? 0xFFFFFFFFu : (1u << bits) - 1, x = v >> shift & max;
	return (uint32_t)((uint64_t)x * 255 / max);
}

/* Expands RLE4/RLE8 data into one palette index per pixel, bottom-up rows. */
static int unrle(const uint8_t *p, size_t len, int bits, int w, int h, uint8_t *out)
{
	int x = 0, y = 0;
	size_t i = 0;
	while (i + 1 < len) {
		int a = p[i], b = p[i + 1];
		i += 2;
		if (a) {
			for (int k = 0; k < a; k++, x++) {
				int v = bits == 8 ? b : (k & 1 ? b & 15 : b >> 4);
				if (x < w && y < h)
					out[(size_t)y * w + x] = v;
			}
		} else if (b == 0) {
			x = 0;
			y++;
		} else if (b == 1) {
			return 0;
		} else if (b == 2) {
			if (i + 1 >= len)
				return -1;
			x += p[i];
			y += p[i + 1];
			i += 2;
		} else {
			size_t nbytes = bits == 8 ? (size_t)b : (size_t)(b + 1) / 2;
			if (i + nbytes > len)
				return -1;
			for (int k = 0; k < b; k++, x++) {
				int v = bits == 8 ? p[i + k] : (k & 1 ? p[i + k / 2] & 15 : p[i + k / 2] >> 4);
				if (x < w && y < h)
					out[(size_t)y * w + x] = v;
			}
			i += (nbytes + 1) & ~(size_t)1;
		}
	}
	return 0;
}

int bmp_decode(const uint8_t *d, size_t len, Image *out, char *err, size_t errlen)
{
	if (len < 26)
		return fail(err, errlen, "The file is too short to be a bitmap.");
	size_t base = 0;
	if (d[0] == 'B' && d[1] == 'M')
		base = 14;
	uint32_t hsz = rd32(d + base);
	if (base + hsz > len || hsz < 12)
		return fail(err, errlen, "The bitmap header is damaged.");
	int32_t w, h;
	int bpp, comp = 0;
	uint32_t ncolors = 0, masks[3] = { 0 };
	int palsz = 4;
	if (hsz == 12) {
		w = (int16_t)rd16(d + base + 4);
		h = (int16_t)rd16(d + base + 6);
		bpp = rd16(d + base + 10);
		palsz = 3;
	} else {
		if (hsz < 40)
			return fail(err, errlen, "Unsupported bitmap header.");
		w = (int32_t)rd32(d + base + 4);
		h = (int32_t)rd32(d + base + 8);
		bpp = rd16(d + base + 14);
		comp = rd32(d + base + 16);
		ncolors = rd32(d + base + 32);
	}
	int topdown = h < 0;
	if (h == INT32_MIN)
		return fail(err, errlen, "The bitmap has an unsupported size.");
	if (topdown)
		h = -h;
	if (w <= 0 || h <= 0 || w > IMG_MAX || h > IMG_MAX)
		return fail(err, errlen, "The bitmap has an unsupported size.");
	size_t palpos = base + hsz;
	if (comp == 3 || comp == 6) {
		if (hsz >= 52) {
			for (int i = 0; i < 3; i++)
				masks[i] = rd32(d + base + 40 + 4 * i);
		} else {
			if (palpos + 12 > len)
				return fail(err, errlen, "The bitmap header is damaged.");
			for (int i = 0; i < 3; i++)
				masks[i] = rd32(d + palpos + 4 * i);
			palpos += 12;
		}
	} else if (bpp == 16) {
		masks[0] = 0x7C00;
		masks[1] = 0x03E0;
		masks[2] = 0x001F;
	} else if (bpp == 32) {
		masks[0] = 0xFF0000;
		masks[1] = 0x00FF00;
		masks[2] = 0x0000FF;
	}
	uint32_t pal[256] = { 0 };
	if (bpp != 1 && bpp != 2 && bpp != 4 && bpp != 8 && bpp != 16 && bpp != 24 && bpp != 32)
		return fail(err, errlen, "The bitmap has an unsupported colour depth.");
	if (bpp <= 8) {
		/* A palette never has more than 2^bpp entries. */
		if (!ncolors || ncolors > 1u << bpp)
			ncolors = 1u << bpp;
		for (uint32_t i = 0; i < ncolors; i++) {
			size_t q = palpos + i * palsz;
			if (q + 3 > len)
				break;
			pal[i] = d[q + 2] << 16 | d[q + 1] << 8 | d[q];
		}
	}
	if (comp != 0 && comp != 1 && comp != 2 && comp != 3 && comp != 6)
		return fail(err, errlen, "The bitmap uses an unsupported compression.");
	size_t off = base ? rd32(d + 10) : palpos + (bpp <= 8 ? (size_t)ncolors * palsz : 0);
	if (off >= len)
		return fail(err, errlen, "The bitmap contains no pixel data.");
	/* What the header claims must be in the file before the picture is
	 * allocated, or a few bytes could ask for a gigabyte. */
	size_t stride = (((size_t)w * bpp + 31) / 32) * 4, rowbytes = ((size_t)w * bpp + 7) / 8;
	if (comp == 1 || comp == 2) {
		/* A run gives at most 255 pixels for 2 bytes. Line ends and jumps
		 * can leave more out, but no encoder writes a stream a thousand
		 * times smaller than its picture. */
		if ((uint64_t)w * h > (uint64_t)(len - off) * BMP_RLE_RATIO)
			return fail(err, errlen, "The compressed bitmap data is damaged.");
	} else if (len - off < stride * (h - 1) + rowbytes) {
		return fail(err, errlen, "The bitmap file is cut short.");
	}

	Image im = img_new(w, h, 0xFFFFFF);
	if (!im.px)
		return fail(err, errlen, "There is not enough memory to open the bitmap.");
	if (comp == 1 || comp == 2) {
		uint8_t *idx = xcalloc((size_t)w * h, 1);
		if (!idx) {
			img_free(&im);
			return fail(err, errlen, "There is not enough memory to open the bitmap.");
		}
		if (unrle(d + off, len - off, comp == 1 ? 8 : 4, w, h, idx) < 0) {
			free(idx);
			img_free(&im);
			return fail(err, errlen, "The compressed bitmap data is damaged.");
		}
		for (int y = 0; y < h; y++)
			for (int x = 0; x < w; x++)
				im.px[(size_t)(topdown ? y : h - 1 - y) * w + x] = pal[idx[(size_t)y * w + x]];
		free(idx);
	} else {
		for (int y = 0; y < h; y++) {
			const uint8_t *r = d + off + (size_t)y * stride;
			uint32_t *dst = im.px + (size_t)(topdown ? y : h - 1 - y) * w;
			for (int x = 0; x < w; x++) {
				uint32_t c;
				switch (bpp) {
				case 1: c = pal[r[x >> 3] >> (7 - (x & 7)) & 1]; break;
				case 2: c = pal[r[x >> 2] >> (6 - 2 * (x & 3)) & 3]; break;
				case 4: c = pal[r[x >> 1] >> (x & 1 ? 0 : 4) & 15]; break;
				case 8: c = pal[r[x]]; break;
				case 24: c = r[3 * x + 2] << 16 | r[3 * x + 1] << 8 | r[3 * x]; break;
				default: {
					uint32_t v = bpp == 16 ? rd16(r + 2 * x) : rd32(r + 4 * x);
					c = chan(v, masks[0]) << 16 | chan(v, masks[1]) << 8 | chan(v, masks[2]);
				}
				}
				dst[x] = c;
			}
		}
	}
	*out = im;
	return 0;
}

/* Reads a BMP or PNG file, told apart by its first bytes. */
int img_load(const char *path, Image *out, char *err, size_t errlen)
{
	FILE *f = fopen(path, "rb");
	if (!f) {
		snprintf(err, errlen, "Cannot open %s:\n%s", path, strerror(errno));
		return -1;
	}
	size_t cap = 1 << 16, n = 0;
	uint8_t *buf = xmalloc(cap);
	if (!buf) {
		snprintf(err, errlen, "There is not enough memory to open %s.", path);
		fclose(f);
		return -1;
	}
	/* Tell the format from the first bytes, so that something that is not a
	 * picture (a device, a pipe, a huge file) is not read whole first. */
	size_t got = fread(buf, 1, 8, f);
	n = got;
	int bmp = n >= 2 && buf[0] == 'B' && buf[1] == 'M';
	int png = n == 8 && memcmp(buf, "\x89PNG\r\n\x1a\n", 8) == 0;
	int r = -1;
	if (!bmp && !png) {
		if (ferror(f))
			snprintf(err, errlen, "Cannot read %s:\n%s", path, strerror(errno));
		else
			snprintf(err, errlen, "%s\nis not a valid bitmap file.", path);
		fclose(f);
		free(buf);
		return -1;
	}
	int nomem = 0;
	while (got > 0 && n < IMG_FILE_MAX) {
		if (n == cap) {
			uint8_t *g = xrealloc(buf, 2 * cap);
			if (!g) {
				nomem = 1;
				break;
			}
			buf = g;
			cap *= 2;
		}
		got = fread(buf + n, 1, cap - n, f);
		n += got;
	}
	if (nomem) {
		snprintf(err, errlen, "There is not enough memory to open %s.", path);
	} else if (ferror(f)) {
		snprintf(err, errlen, "Cannot read %s:\n%s", path, strerror(errno));
	} else if (n >= IMG_FILE_MAX) {
		snprintf(err, errlen, "%s\nis too large to open.", path);
	} else {
		r = bmp ? bmp_decode(buf, n, out, err, errlen) : png_decode(buf, n, out, err, errlen);
	}
	fclose(f);
	free(buf);
	return r;
}

/* 24-bit bottom-up BMP including the 14-byte file header. */
uint8_t *bmp_encode(const Image *im, size_t *len)
{
	size_t stride = ((size_t)im->w * 3 + 3) & ~(size_t)3;
	size_t size = 54 + stride * im->h;
	uint8_t *b = xcalloc(size, 1);
	if (!b)
		return NULL;
	b[0] = 'B';
	b[1] = 'M';
	wr32(b + 2, (uint32_t)size);
	wr32(b + 10, 54);
	wr32(b + 14, 40);
	wr32(b + 18, im->w);
	wr32(b + 22, im->h);
	wr16(b + 26, 1);
	wr16(b + 28, 24);
	wr32(b + 34, (uint32_t)(stride * im->h));
	wr32(b + 38, 3780);
	wr32(b + 42, 3780);
	for (int y = 0; y < im->h; y++) {
		uint8_t *r = b + 54 + (size_t)(im->h - 1 - y) * stride;
		const uint32_t *s = im->px + (size_t)y * im->w;
		for (int x = 0; x < im->w; x++) {
			r[3 * x] = s[x];
			r[3 * x + 1] = s[x] >> 8;
			r[3 * x + 2] = s[x] >> 16;
		}
	}
	*len = size;
	return b;
}

/* Writes a PNG file when the name ends in .png, a 24-bit BMP otherwise. */
int img_save(const char *path, const Image *im, char *err, size_t errlen)
{
	size_t len;
	const char *dot = strrchr(path, '.');
	int png = dot && !strchr(dot, '/') && !strcasecmp(dot, ".png");
	uint8_t *b = png ? png_encode(im, &len) : bmp_encode(im, &len);
	if (!b) {
		/* before opening, which would empty the file */
		snprintf(err, errlen, "There is not enough memory to save %s.", path);
		return -1;
	}
	FILE *f = fopen(path, "wb");
	int ok = f && fwrite(b, 1, len, f) == len;
	if (f && fclose(f) != 0)
		ok = 0;
	if (!ok)
		snprintf(err, errlen, "Cannot save %s:\n%s", path, strerror(errno));
	free(b);
	return ok ? 0 : -1;
}

/* ---- PNG with uncompressed (stored) deflate blocks ---- */

static uint32_t crc_table[256];

static uint32_t crc32_update(uint32_t crc, const uint8_t *p, size_t n)
{
	if (!crc_table[1]) {
		for (uint32_t i = 0; i < 256; i++) {
			uint32_t c = i;
			for (int k = 0; k < 8; k++)
				c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
			crc_table[i] = c;
		}
	}
	crc = ~crc;
	while (n--)
		crc = crc_table[(crc ^ *p++) & 0xFF] ^ (crc >> 8);
	return ~crc;
}

static void wr32be(uint8_t *p, uint32_t v) { p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v; }

static uint8_t *chunk(uint8_t *o, const char *type, const uint8_t *data, size_t n)
{
	wr32be(o, (uint32_t)n);
	memcpy(o + 4, type, 4);
	if (n)
		memcpy(o + 8, data, n);
	wr32be(o + 8 + n, crc32_update(0, o + 4, n + 4));
	return o + 12 + n;
}

uint8_t *png_encode(const Image *im, size_t *len)
{
	size_t rowlen = (size_t)im->w * 3 + 1;
	size_t raw = rowlen * im->h;
	uint8_t *r = xmalloc(raw);
	if (!r)
		return NULL;
	for (int y = 0; y < im->h; y++) {
		uint8_t *q = r + (size_t)y * rowlen;
		*q++ = 0;
		for (int x = 0; x < im->w; x++) {
			uint32_t c = im->px[(size_t)y * im->w + x];
			*q++ = c >> 16;
			*q++ = c >> 8;
			*q++ = c;
		}
	}
	size_t nblocks = raw / 65535 + 1;
	size_t zlen = 2 + raw + nblocks * 5 + 4;
	uint8_t *z = xmalloc(zlen);
	if (!z) {
		free(r);
		return NULL;
	}
	size_t zi = 0;
	z[zi++] = 0x78;
	z[zi++] = 0x01;
	uint32_t s1 = 1, s2 = 0;
	for (size_t i = 0; i < raw; i++) {
		s1 = (s1 + r[i]) % 65521;
		s2 = (s2 + s1) % 65521;
	}
	size_t pos = 0;
	do {
		size_t n = raw - pos > 65535 ? 65535 : raw - pos;
		z[zi++] = pos + n == raw;
		z[zi++] = n;
		z[zi++] = n >> 8;
		z[zi++] = ~n;
		z[zi++] = ~n >> 8;
		memcpy(z + zi, r + pos, n);
		zi += n;
		pos += n;
	} while (pos < raw);
	wr32be(z + zi, s2 << 16 | s1);
	zi += 4;
	free(r);

	uint8_t ihdr[13];
	wr32be(ihdr, im->w);
	wr32be(ihdr + 4, im->h);
	ihdr[8] = 8;
	ihdr[9] = 2;
	ihdr[10] = ihdr[11] = ihdr[12] = 0;
	uint8_t *out = xmalloc(8 + 25 + 12 + zi + 12);
	if (!out) {
		free(z);
		return NULL;
	}
	memcpy(out, "\x89PNG\r\n\x1a\n", 8);
	uint8_t *o = chunk(out + 8, "IHDR", ihdr, 13);
	o = chunk(o, "IDAT", z, zi);
	o = chunk(o, "IEND", NULL, 0);
	free(z);
	*len = (size_t)(o - out);
	return out;
}
