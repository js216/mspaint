#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "paint.h"

Image img_new(int w, int h, uint32_t fill)
{
	Image im = { w, h, NULL };
	size_t n = (size_t)w * h;
	if (n > (size_t)-1 / sizeof *im.px || !(im.px = xmalloc((n ? n : 1) * sizeof *im.px)))
		return (Image){ 0, 0, NULL };
	for (size_t i = 0; i < n; i++)
		im.px[i] = fill;
	return im;
}

Image img_dup(const Image *src)
{
	Image im = img_new(src->w, src->h, 0);
	if (im.px)
		memcpy(im.px, src->px, (size_t)src->w * src->h * sizeof *im.px);
	return im;
}

void img_free(Image *im)
{
	free(im->px);
	im->px = NULL;
	im->w = im->h = 0;
}

/* Copies a w*h region at (x,y); parts outside the source become `fill`. */
Image img_crop(const Image *src, int x, int y, int w, int h, uint32_t fill)
{
	Image im = img_new(w, h, fill);
	for (int j = 0; im.px && j < h; j++) {
		int sy = y + j;
		if (sy < 0 || sy >= src->h)
			continue;
		for (int i = 0; i < w; i++) {
			int sx = x + i;
			if (sx >= 0 && sx < src->w)
				im.px[(size_t)j * w + i] = img_get(src, sx, sy);
		}
	}
	return im;
}

/* Draws src onto dst at (dx,dy). Pixels outside `mask` (if given) are skipped,
 * and so are pixels equal to `key` when `transparent` is set. */
void img_blit(Image *dst, const Image *src, const uint8_t *mask, int dx, int dy,
              int transparent, uint32_t key)
{
	for (int j = 0; j < src->h; j++) {
		int y = dy + j;
		if (y < 0 || y >= dst->h)
			continue;
		for (int i = 0; i < src->w; i++) {
			int x = dx + i;
			size_t k = (size_t)j * src->w + i;
			if (x < 0 || x >= dst->w || (mask && !mask[k]))
				continue;
			uint32_t c = src->px[k];
			if (transparent && c == key)
				continue;
			dst->px[(size_t)y * dst->w + x] = c;
		}
	}
}

void draw_fill_rect(Image *im, int x0, int y0, int x1, int y1, uint32_t c)
{
	if (x0 > x1) { int t = x0; x0 = x1; x1 = t; }
	if (y0 > y1) { int t = y0; y0 = y1; y1 = t; }
	if (x0 < 0) x0 = 0;
	if (y0 < 0) y0 = 0;
	if (x1 >= im->w) x1 = im->w - 1;
	if (y1 >= im->h) y1 = im->h - 1;
	for (int y = y0; y <= y1; y++)
		for (int x = x0; x <= x1; x++)
			im->px[(size_t)y * im->w + x] = c;
}

/* Calls fn at every point of the line. With `four` set, diagonal steps are
 * split in two so the visited points are 4-connected. */
typedef void (*PointFn)(Image *im, int x, int y, void *ctx);

static void walk_line(Image *im, int x0, int y0, int x1, int y1, int four,
                      PointFn fn, void *ctx)
{
	int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
	int dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
	int err = dx + dy;
	for (;;) {
		fn(im, x0, y0, ctx);
		if (x0 == x1 && y0 == y1)
			break;
		int e2 = 2 * err;
		if (e2 >= dy && e2 <= dx && four) {
			err += dy;
			x0 += sx;
			fn(im, x0, y0, ctx);
			err += dx;
			y0 += sy;
			continue;
		}
		if (e2 >= dy) { err += dy; x0 += sx; }
		if (e2 <= dx) { err += dx; y0 += sy; }
	}
}

static void stamp_round(Image *im, int x, int y, int d, uint32_t c)
{
	if (d <= 1) {
		img_put(im, x, y, c);
		return;
	}
	double r = d / 2.0;
	for (int j = 0; j < d; j++) {
		for (int i = 0; i < d; i++) {
			double fx = i + 0.5 - r, fy = j + 0.5 - r;
			if (fx * fx + fy * fy <= r * r + 0.01)
				img_put(im, x - d / 2 + i, y - d / 2 + j, c);
		}
	}
}

static const int brush_size[NBRUSH] = { 7, 4, 1, 8, 5, 2, 8, 5, 2, 8, 5, 2 };

void draw_brush(Image *im, int x, int y, int brush, uint32_t c)
{
	int s = brush_size[brush];
	switch (brush / 3) {
	case 0:
		stamp_round(im, x, y, s, c);
		break;
	case 1:
		draw_fill_rect(im, x - s / 2, y - s / 2, x - s / 2 + s - 1, y - s / 2 + s - 1, c);
		break;
	case 2:
		for (int i = 0; i < s; i++)
			img_put(im, x - s / 2 + i, y + (s - 1) / 2 - i, c);
		break;
	default:
		for (int i = 0; i < s; i++)
			img_put(im, x - s / 2 + i, y - s / 2 + i, c);
		break;
	}
}

struct stamp_ctx {
	int arg;
	uint32_t c, from;
};

static void brush_pt(Image *im, int x, int y, void *p)
{
	struct stamp_ctx *s = p;
	draw_brush(im, x, y, s->arg, s->c);
}

void draw_brush_line(Image *im, int x0, int y0, int x1, int y1, int brush, uint32_t c)
{
	struct stamp_ctx s = { brush, c, 0 };
	walk_line(im, x0, y0, x1, y1, brush >= 6, brush_pt, &s);
}

static void round_pt(Image *im, int x, int y, void *p)
{
	struct stamp_ctx *s = p;
	stamp_round(im, x, y, s->arg, s->c);
}

void draw_line(Image *im, int x0, int y0, int x1, int y1, int width, uint32_t c)
{
	struct stamp_ctx s = { width, c, 0 };
	walk_line(im, x0, y0, x1, y1, 0, round_pt, &s);
}

void draw_eraser(Image *im, int x, int y, int size, uint32_t c)
{
	draw_fill_rect(im, x - size / 2, y - size / 2, x - size / 2 + size - 1,
	               y - size / 2 + size - 1, c);
}

static void eraser_pt(Image *im, int x, int y, void *p)
{
	struct stamp_ctx *s = p;
	draw_eraser(im, x, y, s->arg, s->c);
}

void draw_eraser_line(Image *im, int x0, int y0, int x1, int y1, int size, uint32_t c)
{
	struct stamp_ctx s = { size, c, 0 };
	walk_line(im, x0, y0, x1, y1, 0, eraser_pt, &s);
}

static void color_eraser_pt(Image *im, int x, int y, void *p)
{
	struct stamp_ctx *s = p;
	int x0 = x - s->arg / 2, y0 = y - s->arg / 2;
	for (int j = y0; j < y0 + s->arg; j++) {
		if (j < 0 || j >= im->h)
			continue;
		for (int i = x0; i < x0 + s->arg; i++) {
			if (i < 0 || i >= im->w)
				continue;
			uint32_t *q = &im->px[(size_t)j * im->w + i];
			if (*q == s->from)
				*q = s->c;
		}
	}
}

void draw_color_eraser_line(Image *im, int x0, int y0, int x1, int y1, int size,
                            uint32_t from, uint32_t to)
{
	struct stamp_ctx s = { size, to, from };
	walk_line(im, x0, y0, x1, y1, 0, color_eraser_pt, &s);
}

/* ---- closed shapes ---- */

#define RRECT_RADIUS 8

/* Is the centre of pixel (px,py) inside the shape bounded by the inclusive
 * pixel rectangle l,t,r,b after shrinking it by `inset` on every side? */
static int shape_inside(int kind, int px, int py, int l, int t, int r, int b, int inset)
{
	double fx = px + 0.5, fy = py + 0.5;
	double left = l + inset, right = r + 1 - inset;
	double top = t + inset, bottom = b + 1 - inset;
	if (left >= right || top >= bottom)
		return 0;
	if (fx < left || fx > right || fy < top || fy > bottom)
		return 0;
	if (kind == SHAPE_RECT)
		return 1;
	if (kind == SHAPE_ELLIPSE) {
		double cx = (left + right) / 2, cy = (top + bottom) / 2;
		double rx = (right - left) / 2, ry = (bottom - top) / 2;
		double ex = (fx - cx) / rx, ey = (fy - cy) / ry;
		return ex * ex + ey * ey <= 1.0 + 1e-9;
	}
	double rad = RRECT_RADIUS - inset;
	if (rad > (right - left) / 2) rad = (right - left) / 2;
	if (rad > (bottom - top) / 2) rad = (bottom - top) / 2;
	if (rad <= 0)
		return 1;
	double cx = fx < left + rad ? left + rad : fx > right - rad ? right - rad : fx;
	double cy = fy < top + rad ? top + rad : fy > bottom - rad ? bottom - rad : fy;
	double dx = fx - cx, dy = fy - cy;
	return dx * dx + dy * dy <= rad * rad + 1e-9;
}

void draw_shape(Image *im, int kind, int x0, int y0, int x1, int y1, int width,
                int mode, uint32_t line, uint32_t fill)
{
	int l = x0 < x1 ? x0 : x1, r = x0 < x1 ? x1 : x0;
	int t = y0 < y1 ? y0 : y1, b = y0 < y1 ? y1 : y0;
	if (width < 1)
		width = 1;
	for (int y = t; y <= b; y++) {
		if (y < 0 || y >= im->h)
			continue;
		for (int x = l; x <= r; x++) {
			if (x < 0 || x >= im->w)
				continue;
			if (!shape_inside(kind, x, y, l, t, r, b, 0))
				continue;
			int edge = !shape_inside(kind, x, y, l, t, r, b, width) ||
			           !shape_inside(kind, x - 1, y, l, t, r, b, 0) ||
			           !shape_inside(kind, x + 1, y, l, t, r, b, 0) ||
			           !shape_inside(kind, x, y - 1, l, t, r, b, 0) ||
			           !shape_inside(kind, x, y + 1, l, t, r, b, 0);
			uint32_t *q = &im->px[(size_t)y * im->w + x];
			if (mode == FILL_SOLID)
				*q = line;
			else if (edge)
				*q = line;
			else if (mode == FILL_BOTH)
				*q = fill;
		}
	}
}

/* Even-odd scanline fill of a polygon given as n (x,y) pairs. Returns 0
 * if out of memory. */
static int fill_poly(Image *im, const int *xy, int n, uint32_t c, uint8_t *mask,
                     int ox, int oy, int mw, int mh)
{
	if (n < 3)
		return 1;
	int ymin = xy[1], ymax = xy[1];
	for (int i = 1; i < n; i++) {
		if (xy[2 * i + 1] < ymin) ymin = xy[2 * i + 1];
		if (xy[2 * i + 1] > ymax) ymax = xy[2 * i + 1];
	}
	double *xs = xmalloc((size_t)n * sizeof *xs);
	if (!xs)
		return 0;
	for (int y = ymin; y <= ymax; y++) {
		double fy = y + 0.5;
		int k = 0;
		for (int i = 0; i < n; i++) {
			double ax = xy[2 * i] + 0.5, ay = xy[2 * i + 1] + 0.5;
			int j = (i + 1) % n;
			double bx = xy[2 * j] + 0.5, by = xy[2 * j + 1] + 0.5;
			if ((ay <= fy && by > fy) || (by <= fy && ay > fy))
				xs[k++] = ax + (fy - ay) * (bx - ax) / (by - ay);
		}
		for (int a = 1; a < k; a++) {
			double v = xs[a];
			int b = a - 1;
			while (b >= 0 && xs[b] > v) {
				xs[b + 1] = xs[b];
				b--;
			}
			xs[b + 1] = v;
		}
		for (int a = 0; a + 1 < k; a += 2) {
			int x0 = (int)ceil(xs[a] - 0.5), x1 = (int)floor(xs[a + 1] - 0.5);
			for (int x = x0; x <= x1; x++) {
				if (mask) {
					int mx = x - ox, my = y - oy;
					if (mx >= 0 && my >= 0 && mx < mw && my < mh)
						mask[(size_t)my * mw + mx] = 1;
				} else {
					img_put(im, x, y, c);
				}
			}
		}
	}
	free(xs);
	return 1;
}

void draw_polyline(Image *im, const int *xy, int n, int width, uint32_t c)
{
	if (n == 1)
		draw_line(im, xy[0], xy[1], xy[0], xy[1], width, c);
	for (int i = 0; i + 1 < n; i++)
		draw_line(im, xy[2 * i], xy[2 * i + 1], xy[2 * i + 2], xy[2 * i + 3], width, c);
}

int draw_polygon(Image *im, const int *xy, int n, int width, int mode,
                 uint32_t line, uint32_t fill)
{
	if (mode == FILL_SOLID) {
		if (!fill_poly(im, xy, n, line, NULL, 0, 0, 0, 0))
			return 0;
		width = 1;
	} else if (mode == FILL_BOTH) {
		if (!fill_poly(im, xy, n, fill, NULL, 0, 0, 0, 0))
			return 0;
	}
	draw_polyline(im, xy, n, width, line);
	if (n > 2)
		draw_line(im, xy[2 * n - 2], xy[2 * n - 1], xy[0], xy[1], width, line);
	return 1;
}

struct mask_ctx {
	uint8_t *m;
	int ox, oy, w, h;
};

static void mask_pt(Image *im, int x, int y, void *p)
{
	struct mask_ctx *c = p;
	(void)im;
	x -= c->ox;
	y -= c->oy;
	if (x >= 0 && y >= 0 && x < c->w && y < c->h)
		c->m[(size_t)y * c->w + x] = 1;
}

/* w*h mask, origin (ox,oy), of the closed polygon including its outline. */
uint8_t *polygon_mask(const int *xy, int n, int ox, int oy, int w, int h)
{
	uint8_t *m = xcalloc((size_t)w * h + 1, 1);
	if (!m || !fill_poly(NULL, xy, n, 0, m, ox, oy, w, h)) {
		free(m);
		return NULL;
	}
	struct mask_ctx c = { m, ox, oy, w, h };
	for (int i = 0; i < n; i++) {
		int j = (i + 1) % n;
		walk_line(NULL, xy[2 * i], xy[2 * i + 1], xy[2 * j], xy[2 * j + 1], 0, mask_pt, &c);
	}
	return m;
}

void draw_bezier(Image *im, const int *p, int width, uint32_t c)
{
	double len = 0;
	for (int i = 0; i < 3; i++)
		len += hypot(p[2 * i + 2] - p[2 * i], p[2 * i + 3] - p[2 * i + 1]);
	int steps = (int)(len / 2) + 4;
	int px = p[0], py = p[1];
	for (int s = 1; s <= steps; s++) {
		double t = (double)s / steps, u = 1 - t;
		double a = u * u * u, b = 3 * u * u * t, d = 3 * u * t * t, e = t * t * t;
		int x = (int)lround(a * p[0] + b * p[2] + d * p[4] + e * p[6]);
		int y = (int)lround(a * p[1] + b * p[3] + d * p[5] + e * p[7]);
		draw_line(im, px, py, x, y, width, c);
		px = x;
		py = y;
	}
}

void draw_spray(Image *im, int x, int y, int radius, int count, uint32_t c)
{
	for (int i = 0; i < count; i++) {
		int dx, dy;
		do {
			dx = rand() % (2 * radius + 1) - radius;
			dy = rand() % (2 * radius + 1) - radius;
		} while (dx * dx + dy * dy > radius * radius);
		img_put(im, x + dx, y + dy, c);
	}
}

int flood_fill(Image *im, int x, int y, uint32_t c)
{
	if (x < 0 || y < 0 || x >= im->w || y >= im->h)
		return 1;
	uint32_t old = img_get(im, x, y);
	if (old == c)
		return 1;
	size_t cap = 1024, n = 0;
	int *st = xmalloc(cap * 2 * sizeof *st);
	if (!st)
		return 0;
	st[n * 2] = x;
	st[n * 2 + 1] = y;
	n++;
	while (n) {
		n--;
		int sx = st[n * 2], sy = st[n * 2 + 1];
		uint32_t *row = im->px + (size_t)sy * im->w;
		if (row[sx] != old)
			continue;
		int l = sx, r = sx;
		while (l > 0 && row[l - 1] == old)
			l--;
		while (r < im->w - 1 && row[r + 1] == old)
			r++;
		for (int i = l; i <= r; i++)
			row[i] = c;
		for (int dir = -1; dir <= 1; dir += 2) {
			int ny = sy + dir;
			if (ny < 0 || ny >= im->h)
				continue;
			uint32_t *nrow = im->px + (size_t)ny * im->w;
			int in = 0;
			for (int i = l; i <= r; i++) {
				if (nrow[i] == old) {
					if (!in) {
						if (n == cap) {
							int *g = xrealloc(st, cap * 4 * sizeof *st);
							if (!g) {
								free(st);
								return 0;
							}
							st = g;
							cap *= 2;
						}
						st[n * 2] = i;
						st[n * 2 + 1] = ny;
						n++;
						in = 1;
					}
				} else {
					in = 0;
				}
			}
		}
	}
	free(st);
	return 1;
}

/* ---- whole-image transforms ---- */

Image img_flip_h(const Image *src)
{
	Image im = img_new(src->w, src->h, 0);
	for (int y = 0; im.px && y < src->h; y++)
		for (int x = 0; x < src->w; x++)
			im.px[(size_t)y * im.w + x] = img_get(src, src->w - 1 - x, y);
	return im;
}

Image img_flip_v(const Image *src)
{
	Image im = img_new(src->w, src->h, 0);
	for (int y = 0; im.px && y < src->h; y++)
		memcpy(im.px + (size_t)y * im.w, src->px + (size_t)(src->h - 1 - y) * src->w,
		       src->w * sizeof *im.px);
	return im;
}

/* Rotates clockwise by quarter_turns * 90 degrees. */
Image img_rotate(const Image *src, int quarter_turns)
{
	int q = ((quarter_turns % 4) + 4) % 4;
	int w = q % 2 ? src->h : src->w, h = q % 2 ? src->w : src->h;
	Image im = img_new(w, h, 0);
	for (int y = 0; im.px && y < h; y++) {
		for (int x = 0; x < w; x++) {
			int sx, sy;
			switch (q) {
			case 1: sx = y; sy = src->h - 1 - x; break;
			case 2: sx = src->w - 1 - x; sy = src->h - 1 - y; break;
			case 3: sx = src->w - 1 - y; sy = x; break;
			default: sx = x; sy = y; break;
			}
			im.px[(size_t)y * w + x] = img_get(src, sx, sy);
		}
	}
	return im;
}

Image img_stretch(const Image *src, int w, int h)
{
	if (w < 1) w = 1;
	if (h < 1) h = 1;
	Image im = img_new(w, h, 0);
	for (int y = 0; im.px && y < h; y++) {
		int sy = (int)((long long)y * src->h / h);
		for (int x = 0; x < w; x++) {
			int sx = (int)((long long)x * src->w / w);
			im.px[(size_t)y * w + x] = img_get(src, sx, sy);
		}
	}
	return im;
}

/* The size of a w x h picture stretched by sh and sv percent with
 * img_stretch and then skewed with img_skew; in double, as it can be far
 * beyond what an int holds. */
void img_stretch_skew_size(int w, int h, int sh, int sv, double hdeg, double vdeg, double *nw,
                           double *nh)
{
	double sw = floor((double)w * sh / 100), sht = floor((double)h * sv / 100);
	if (sw < 1) sw = 1;
	if (sht < 1) sht = 1;
	double th = tan(hdeg * M_PI / 180.0), tv = tan(vdeg * M_PI / 180.0);
	*nw = sw + ceil(fabs(th) * sht);
	*nh = sht + ceil(fabs(tv) * *nw);
}

/* Horizontal skew shifts rows sideways (bottom row moves furthest), vertical
 * skew shifts columns downwards; the uncovered area is filled with `bg`. */
Image img_skew(const Image *src, double hdeg, double vdeg, uint32_t bg)
{
	double th = tan(hdeg * M_PI / 180.0), tv = tan(vdeg * M_PI / 180.0);
	int addw = (int)ceil(fabs(th) * src->h);
	Image a = img_new(src->w + addw, src->h, bg);
	if (!a.px)
		return a;
	for (int y = 0; y < src->h; y++) {
		double off = th * y;
		int shift = (int)lround(th >= 0 ? off : addw + off);
		for (int x = 0; x < src->w; x++)
			img_put(&a, x + shift, y, img_get(src, x, y));
	}
	int addh = (int)ceil(fabs(tv) * a.w);
	Image b = img_new(a.w, a.h + addh, bg);
	for (int x = 0; b.px && x < a.w; x++) {
		double off = tv * x;
		int shift = (int)lround(tv >= 0 ? off : addh + off);
		for (int y = 0; y < a.h; y++)
			img_put(&b, x, y + shift, img_get(&a, x, y));
	}
	img_free(&a);
	return b;
}

void img_invert(Image *im)
{
	size_t n = (size_t)im->w * im->h;
	for (size_t i = 0; i < n; i++)
		im->px[i] ^= 0xFFFFFF;
}
