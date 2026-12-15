#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "paint.h"

/* ---- inflate (RFC 1951) ---- */

typedef struct {
	const uint8_t *in;
	size_t inlen, pos;
	uint32_t bits;
	int nbits;
	uint8_t *out;
	size_t outlen, outcap, limit;
	int err, full, nomem;
} Inflate;

static int getbits(Inflate *s, int n)
{
	while (s->nbits < n) {
		if (s->pos >= s->inlen) {
			s->err = 1;
			return 0;
		}
		s->bits |= (uint32_t)s->in[s->pos++] << s->nbits;
		s->nbits += 8;
	}
	int v = (int)(s->bits & ((1u << n) - 1));
	s->bits >>= n;
	s->nbits -= n;
	return v;
}

/* Appends a byte; at the output limit it stops the decoder by failing with
 * `full` set, as everything the caller needs has been produced. */
static int put(Inflate *s, uint8_t b)
{
	if (s->outlen == s->limit) {
		s->full = 1;
		return -1;
	}
	if (s->outlen == s->outcap) {
		size_t cap = s->outcap ? s->outcap * 2 : 1 << 16;
		if (cap > s->limit)
			cap = s->limit;
		uint8_t *n = xrealloc(s->out, cap);
		if (!n) {
			s->nomem = 1;
			return -1;
		}
		s->out = n;
		s->outcap = cap;
	}
	s->out[s->outlen++] = b;
	return 0;
}

/* Canonical Huffman code: how many codes of each length, and the symbols
 * ordered by code. */
typedef struct {
	short count[16];
	short symbol[288];
} Huff;

static int build(Huff *h, const uint8_t *lens, int n)
{
	short offs[16];
	memset(h->count, 0, sizeof h->count);
	for (int i = 0; i < n; i++)
		h->count[lens[i]]++;
	h->count[0] = 0;
	int left = 1;
	for (int l = 1; l < 16; l++) {
		left <<= 1;
		left -= h->count[l];
		if (left < 0)
			return -1;
	}
	offs[1] = 0;
	for (int l = 1; l < 15; l++)
		offs[l + 1] = offs[l] + h->count[l];
	for (int i = 0; i < n; i++)
		if (lens[i])
			h->symbol[offs[lens[i]]++] = (short)i;
	return 0;
}

static int decode(Inflate *s, const Huff *h)
{
	int code = 0, first = 0, index = 0;
	for (int l = 1; l < 16; l++) {
		code |= getbits(s, 1);
		if (s->err)
			return -1;
		int c = h->count[l];
		if (code - c < first)
			return h->symbol[index + (code - first)];
		index += c;
		first = (first + c) << 1;
		code <<= 1;
	}
	s->err = 1;
	return -1;
}

static const short len_base[29] = { 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31,
	                                35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258 };
static const short len_extra[29] = { 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2,
	                                 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0 };
static const short dist_base[30] = { 1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129,
	                                 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097,
	                                 6145, 8193, 12289, 16385, 24577 };
static const short dist_extra[30] = { 0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6,
	                                  7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13 };

static int codes(Inflate *s, const Huff *lit, const Huff *dist)
{
	for (;;) {
		int sym = decode(s, lit);
		if (sym < 0)
			return -1;
		if (sym < 256) {
			if (put(s, (uint8_t)sym))
				return -1;
		} else if (sym == 256) {
			return 0;
		} else {
			sym -= 257;
			if (sym >= 29)
				return -1;
			int len = len_base[sym] + getbits(s, len_extra[sym]);
			int ds = decode(s, dist);
			if (ds < 0 || ds >= 30)
				return -1;
			size_t d = (size_t)dist_base[ds] + getbits(s, dist_extra[ds]);
			if (s->err || d > s->outlen)
				return -1;
			while (len--)
				if (put(s, s->out[s->outlen - d]))
					return -1;
		}
	}
}

static int block_fixed(Inflate *s)
{
	static Huff lit, dist;
	static int ready;
	if (!ready) {
		uint8_t l[288];
		int i = 0;
		for (; i < 144; i++) l[i] = 8;
		for (; i < 256; i++) l[i] = 9;
		for (; i < 280; i++) l[i] = 7;
		for (; i < 288; i++) l[i] = 8;
		build(&lit, l, 288);
		for (i = 0; i < 30; i++) l[i] = 5;
		build(&dist, l, 30);
		ready = 1;
	}
	return codes(s, &lit, &dist);
}

static int block_dynamic(Inflate *s)
{
	static const uint8_t order[19] = { 16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15 };
	int nlen = getbits(s, 5) + 257, ndist = getbits(s, 5) + 1, ncode = getbits(s, 4) + 4;
	if (s->err || nlen > 286 || ndist > 30)
		return -1;
	uint8_t lens[320] = { 0 };
	for (int i = 0; i < ncode; i++)
		lens[order[i]] = (uint8_t)getbits(s, 3);
	Huff lencode, lit, dist;
	if (build(&lencode, lens, 19))
		return -1;
	int i = 0;
	while (i < nlen + ndist) {
		int sym = decode(s, &lencode);
		if (sym < 0)
			return -1;
		if (sym < 16) {
			lens[i++] = (uint8_t)sym;
			continue;
		}
		int rep, val = 0;
		if (sym == 16) {
			if (i == 0)
				return -1;
			val = lens[i - 1];
			rep = 3 + getbits(s, 2);
		} else if (sym == 17) {
			rep = 3 + getbits(s, 3);
		} else {
			rep = 11 + getbits(s, 7);
		}
		if (i + rep > nlen + ndist)
			return -1;
		while (rep--)
			lens[i++] = (uint8_t)val;
	}
	if (s->err || build(&lit, lens, nlen) || build(&dist, lens + nlen, ndist))
		return -1;
	return codes(s, &lit, &dist);
}

/* Decompresses a zlib stream, up to `limit` bytes of output (data past it
 * is ignored, so a small stream cannot expand without bound); returns a
 * malloc'd buffer, or NULL with *nomem set if memory ran out. */
static uint8_t *zlib_inflate(const uint8_t *in, size_t len, size_t limit, size_t *outlen,
                             int *nomem)
{
	*nomem = 0;
	if (len < 2 || (in[0] & 15) != 8 || ((in[0] << 8) | in[1]) % 31 != 0 || (in[1] & 0x20))
		return NULL;
	Inflate s;
	memset(&s, 0, sizeof s);
	s.in = in + 2;
	s.inlen = len - 2;
	s.limit = limit;
	int last;
	do {
		last = getbits(&s, 1);
		int type = getbits(&s, 2);
		int r;
		if (s.err)
			break;
		if (type == 0) {
			s.bits = 0;
			s.nbits = 0;
			if (s.pos + 4 > s.inlen) {
				s.err = 1;
				break;
			}
			unsigned n = s.in[s.pos] | s.in[s.pos + 1] << 8;
			unsigned nn = s.in[s.pos + 2] | s.in[s.pos + 3] << 8;
			s.pos += 4;
			if ((n ^ 0xFFFF) != nn || s.pos + n > s.inlen) {
				s.err = 1;
				break;
			}
			for (unsigned k = 0; k < n && !s.err; k++)
				if (put(&s, s.in[s.pos + k]))
					s.err = 1;
			s.pos += n;
			r = 0;
		} else if (type == 1) {
			r = block_fixed(&s);
		} else if (type == 2) {
			r = block_dynamic(&s);
		} else {
			r = -1;
		}
		if (r)
			s.err = 1;
	} while (!last && !s.err);
	if (s.err && !s.full) {
		free(s.out);
		*nomem = s.nomem;
		return NULL;
	}
	*outlen = s.outlen;
	if (!s.out && !(s.out = xmalloc(1)))
		*nomem = 1;
	return s.out;
}

/* ---- PNG ---- */

#define NOMEM "There is not enough memory to open the PNG image."

static uint32_t be32(const uint8_t *p)
{
	return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3];
}

static int fail(char *err, size_t n, const char *msg)
{
	snprintf(err, n, "%s", msg);
	return -1;
}

static int paeth(int a, int b, int c)
{
	int p = a + b - c, pa = abs(p - a), pb = abs(p - b), pc = abs(p - c);
	return pa <= pb && pa <= pc ? a : pb <= pc ? b : c;
}

/* Undoes the per-row filters of one (sub)image in place. */
static int unfilter(uint8_t *d, int w, int h, int bpp_bits, int channels_bytes)
{
	size_t stride = ((size_t)w * bpp_bits + 7) / 8;
	int bpp = channels_bytes < 1 ? 1 : channels_bytes;
	uint8_t *prev = NULL;
	for (int y = 0; y < h; y++) {
		uint8_t *row = d + (size_t)y * (stride + 1);
		int f = row[0];
		uint8_t *r = row + 1;
		for (size_t x = 0; x < stride; x++) {
			int a = x >= (size_t)bpp ? r[x - bpp] : 0;
			int b = prev ? prev[x] : 0;
			int c = prev && x >= (size_t)bpp ? prev[x - bpp] : 0;
			switch (f) {
			case 0: break;
			case 1: r[x] = (uint8_t)(r[x] + a); break;
			case 2: r[x] = (uint8_t)(r[x] + b); break;
			case 3: r[x] = (uint8_t)(r[x] + (a + b) / 2); break;
			case 4: r[x] = (uint8_t)(r[x] + paeth(a, b, c)); break;
			default: return -1;
			}
		}
		prev = r;
	}
	return 0;
}

/* Reads sample `i` of a row packed at `depth` bits, scaled to 0..255. */
static int sample(const uint8_t *r, size_t i, int depth)
{
	switch (depth) {
	case 16: return r[2 * i];
	case 8: return r[i];
	default: {
		size_t bit = i * depth;
		int v = r[bit / 8] >> (8 - depth - (int)(bit % 8)) & ((1 << depth) - 1);
		return v * 255 / ((1 << depth) - 1);
	}
	}
}

static int raw_index(const uint8_t *r, size_t i, int depth)
{
	if (depth == 8)
		return r[i];
	size_t bit = i * depth;
	return r[bit / 8] >> (8 - depth - (int)(bit % 8)) & ((1 << depth) - 1);
}

/* Partially transparent pixels are blended onto white. */
int png_decode(const uint8_t *d, size_t len, Image *out, char *err, size_t errlen)
{
	if (len < 8 || memcmp(d, "\x89PNG\r\n\x1a\n", 8) != 0)
		return fail(err, errlen, "The data is not a PNG image.");
	size_t pos = 8, zlen = 0, zcap = 0;
	uint8_t *z = NULL;
	uint32_t w = 0, h = 0;
	int depth = 0, ctype = -1, interlace = 0;
	uint32_t pal[256];
	uint8_t palpha[256];
	int trns_gray = -1, trns_r = -1, trns_g = -1, trns_b = -1;
	memset(pal, 0, sizeof pal);
	memset(palpha, 255, sizeof palpha);
	while (pos + 12 <= len) {
		uint32_t n = be32(d + pos);
		const uint8_t *type = d + pos + 4, *data = d + pos + 8;
		if (n > len - pos - 12)
			break;
		if (!memcmp(type, "IHDR", 4) && n >= 13) {
			w = be32(data);
			h = be32(data + 4);
			depth = data[8];
			ctype = data[9];
			interlace = data[12];
		} else if (!memcmp(type, "PLTE", 4)) {
			for (uint32_t i = 0; i < n / 3 && i < 256; i++)
				pal[i] = (uint32_t)data[3 * i] << 16 | data[3 * i + 1] << 8 | data[3 * i + 2];
		} else if (!memcmp(type, "tRNS", 4)) {
			if (ctype == 3)
				for (uint32_t i = 0; i < n && i < 256; i++)
					palpha[i] = data[i];
			else if (ctype == 0 && n >= 2)
				trns_gray = data[0] << 8 | data[1];
			else if (ctype == 2 && n >= 6) {
				trns_r = data[0] << 8 | data[1];
				trns_g = data[2] << 8 | data[3];
				trns_b = data[4] << 8 | data[5];
			}
		} else if (!memcmp(type, "IDAT", 4) && n) {
			if (zlen + n > zcap) {
				zcap = (zlen + n) * 2;
				uint8_t *nz = xrealloc(z, zcap);
				if (!nz) {
					free(z);
					return fail(err, errlen, NOMEM);
				}
				z = nz;
			}
			memcpy(z + zlen, data, n);
			zlen += n;
		} else if (!memcmp(type, "IEND", 4)) {
			break;
		}
		pos += 12 + n;
	}
	int channels = ctype == 0 ? 1 : ctype == 2 ? 3 : ctype == 3 ? 1 : ctype == 4 ? 2 : ctype == 6 ? 4 : 0;
	if (!channels || !w || !h || w > IMG_MAX || h > IMG_MAX ||
	    !(depth == 1 || depth == 2 || depth == 4 || depth == 8 || depth == 16) ||
	    (ctype == 3 && depth == 16) || (ctype != 0 && ctype != 3 && depth < 8)) {
		free(z);
		return fail(err, errlen, "The PNG image uses an unsupported format.");
	}
	static const int ax[7] = { 0, 4, 0, 2, 0, 1, 0 }, ay[7] = { 0, 0, 4, 0, 2, 0, 1 };
	static const int dx[7] = { 8, 8, 4, 4, 2, 2, 1 }, dy[7] = { 8, 8, 8, 4, 4, 2, 2 };
	int bits = channels * depth, bytes = bits / 8;
	int passes = interlace ? 7 : 1;
	size_t need = 0;
	for (int p = 0; p < passes; p++) {
		int x0 = interlace ? ax[p] : 0, y0 = interlace ? ay[p] : 0;
		int sx = interlace ? dx[p] : 1, sy = interlace ? dy[p] : 1;
		int pw = ((int)w - x0 + sx - 1) / sx, ph = ((int)h - y0 + sy - 1) / sy;
		if (pw > 0 && ph > 0)
			need += (((size_t)pw * bits + 7) / 8 + 1) * ph;
	}
	/* Deflate packs at most 1032 bytes into one, so data too short for the
	 * picture is refused before anything is decompressed or allocated. */
	if (need / 1032 > zlen) {
		free(z);
		return fail(err, errlen, "The PNG image data is damaged.");
	}
	size_t rawlen;
	int nomem = 0;
	uint8_t *raw = z ? zlib_inflate(z, zlen, need, &rawlen, &nomem) : NULL;
	free(z);
	if (!raw)
		return fail(err, errlen, nomem ? NOMEM : "The PNG image data is damaged.");
	/* Only data that fills every row earns the picture its memory. */
	if (rawlen < need) {
		free(raw);
		return fail(err, errlen, "The PNG image data is damaged.");
	}

	Image im = img_new((int)w, (int)h, 0xFFFFFF);
	if (!im.px) {
		free(raw);
		return fail(err, errlen, NOMEM);
	}
	size_t off = 0;
	for (int p = 0; p < passes; p++) {
		int x0 = interlace ? ax[p] : 0, y0 = interlace ? ay[p] : 0;
		int sx = interlace ? dx[p] : 1, sy = interlace ? dy[p] : 1;
		int pw = ((int)w - x0 + sx - 1) / sx, ph = ((int)h - y0 + sy - 1) / sy;
		if (pw <= 0 || ph <= 0)
			continue;
		size_t stride = ((size_t)pw * bits + 7) / 8;
		if (off + (stride + 1) * ph > rawlen || unfilter(raw + off, pw, ph, bits, bytes)) {
			free(raw);
			img_free(&im);
			return fail(err, errlen, "The PNG image data is damaged.");
		}
		for (int y = 0; y < ph; y++) {
			const uint8_t *r = raw + off + (size_t)y * (stride + 1) + 1;
			for (int x = 0; x < pw; x++) {
				int R, G, B, A = 255;
				size_t i = (size_t)x * channels;
				if (ctype == 3) {
					int k = raw_index(r, x, depth);
					R = pal[k] >> 16 & 255;
					G = pal[k] >> 8 & 255;
					B = pal[k] & 255;
					A = palpha[k];
				} else if (ctype == 0 || ctype == 4) {
					R = G = B = sample(r, i, depth);
					if (ctype == 4)
						A = sample(r, i + 1, depth);
					else if (trns_gray >= 0) {
						int v = depth == 16 ? r[2 * i] << 8 | r[2 * i + 1] : raw_index(r, i, depth);
						if (v == trns_gray)
							A = 0;
					}
				} else {
					R = sample(r, i, depth);
					G = sample(r, i + 1, depth);
					B = sample(r, i + 2, depth);
					if (ctype == 6)
						A = sample(r, i + 3, depth);
					else if (trns_r >= 0 && depth == 8 && R == trns_r && G == trns_g && B == trns_b)
						A = 0;
				}
				if (A < 255) {
					R = (R * A + 255 * (255 - A)) / 255;
					G = (G * A + 255 * (255 - A)) / 255;
					B = (B * A + 255 * (255 - A)) / 255;
				}
				im.px[(size_t)(y0 + y * sy) * w + (x0 + x * sx)] = (uint32_t)R << 16 | (uint32_t)G << 8 | (uint32_t)B;
			}
		}
		off += (stride + 1) * ph;
	}
	free(raw);
	*out = im;
	return 0;
}
