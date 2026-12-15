#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <X11/Xatom.h>
#include <X11/Xproto.h>
#include <X11/Xutil.h>

#include "paint.h"

XCtx X;

static XErrorHandler default_handler;
static int trapping, trapped;

/* Xlib's default handler ends the program on any error. Two kinds are
 * expected and survivable:
 * - SetInputFocus fails with BadMatch when its window is not viewable. Dialogs
 *   check that first, but the window manager may still unmap the window (or
 *   its frame) before the server sees the request.
 * - Requests on other clients' windows, such as answering a clipboard
 *   request, fail when the client has gone in the meantime; they run
 *   between ui_trap_errors and ui_untrap_errors. */
static int ui_x_error(Display *dpy, XErrorEvent *e)
{
	if (trapping) {
		trapped = 1;
		return 0;
	}
	if (e->request_code == X_SetInputFocus && e->error_code == BadMatch)
		return 0;
	return default_handler(dpy, e);
}

void ui_trap_errors(void)
{
	XSync(X.dpy, False);
	trapping = 1;
	trapped = 0;
}

/* Returns whether a request since ui_trap_errors failed. */
int ui_untrap_errors(void)
{
	XSync(X.dpy, False);
	trapping = 0;
	return trapped;
}

static unsigned long rmask, gmask, bmask;
static int rshift, gshift, bshift, rbits, gbits, bbits, standard_masks;

static void mask_info(unsigned long m, int *shift, int *bits)
{
	*shift = 0;
	*bits = 0;
	if (!m)
		return;
	while (!(m >> *shift & 1))
		(*shift)++;
	while (m >> (*shift + *bits) & 1)
		(*bits)++;
}

/* An 8-bit channel value at `bits` bits: fewer on 16-bit displays, more on
 * 30-bit ones. */
static unsigned long chan_bits(uint32_t v, int bits)
{
	if (bits <= 8)
		return v >> (8 - bits);
	return ((unsigned long)v * ((1ul << bits) - 1) + 127) / 255;
}

unsigned long pix(uint32_t rgb)
{
	if (standard_masks)
		return rgb;
	unsigned long r = chan_bits(rgb >> 16 & 0xFF, rbits);
	unsigned long g = chan_bits(rgb >> 8 & 0xFF, gbits);
	unsigned long b = chan_bits(rgb & 0xFF, bbits);
	return r << rshift | g << gshift | b << bshift;
}

void ui_init_ctx(void)
{
	X.screen = DefaultScreen(X.dpy);
	XVisualInfo tmpl, *vi;
	int n;
	tmpl.screen = X.screen;
	tmpl.class = TrueColor;
	vi = XGetVisualInfo(X.dpy, VisualScreenMask | VisualClassMask, &tmpl, &n);
	if (!vi) {
		fprintf(stderr, "mspaint: a TrueColor display is required\n");
		exit(1);
	}
	int best = 0;
	for (int i = 0; i < n; i++)
		if (vi[i].visualid == XVisualIDFromVisual(DefaultVisual(X.dpy, X.screen)))
			best = i;
	X.visual = vi[best].visual;
	X.depth = vi[best].depth;
	rmask = vi[best].red_mask;
	gmask = vi[best].green_mask;
	bmask = vi[best].blue_mask;
	XFree(vi);
	mask_info(rmask, &rshift, &rbits);
	mask_info(gmask, &gshift, &gbits);
	mask_info(bmask, &bshift, &bbits);
	standard_masks = rmask == 0xFF0000 && gmask == 0xFF00 && bmask == 0xFF;
	X.cmap = X.visual == DefaultVisual(X.dpy, X.screen)
	             ? DefaultColormap(X.dpy, X.screen)
	             : XCreateColormap(X.dpy, RootWindow(X.dpy, X.screen), X.visual, AllocNone);

	ui_font_init();
	X.font = &ui_font_regular;
	X.bold = &ui_font_bold;

	X.wm_protocols = XInternAtom(X.dpy, "WM_PROTOCOLS", False);
	X.wm_delete = XInternAtom(X.dpy, "WM_DELETE_WINDOW", False);
	X.clipboard = XInternAtom(X.dpy, "CLIPBOARD", False);
	X.targets = XInternAtom(X.dpy, "TARGETS", False);
	X.utf8 = XInternAtom(X.dpy, "UTF8_STRING", False);
	X.incr = XInternAtom(X.dpy, "INCR", False);
	X.mime_png = XInternAtom(X.dpy, "image/png", False);
	X.mime_bmp = XInternAtom(X.dpy, "image/bmp", False);
	X.xa_atom = XA_ATOM;
	X.prop = XInternAtom(X.dpy, "MSPAINT_SELECTION", False);
	default_handler = XSetErrorHandler(ui_x_error);
}

int ui_font_ascent(void) { return X.font->ascent; }
int ui_font_height(void) { return X.font->ascent + X.font->descent; }

/* X coordinates are 16-bit, so a rectangle far outside every drawable (the
 * edge of a big picture at a high zoom) would wrap around onto it. Clips
 * the rectangle to -2..32766, which keeps every visible pixel in place and
 * puts cut-off edges out of sight. Returns 0 if nothing is left. */
int ui_clip(int *x, int *y, int *w, int *h)
{
	long long x0 = *x, y0 = *y, x1 = x0 + *w, y1 = y0 + *h;
	if (x0 < -2) x0 = -2;
	if (y0 < -2) y0 = -2;
	if (x1 > 32766) x1 = 32766;
	if (y1 > 32766) y1 = 32766;
	if (x1 <= x0 || y1 <= y0)
		return 0;
	*x = (int)x0;
	*y = (int)y0;
	*w = (int)(x1 - x0);
	*h = (int)(y1 - y0);
	return 1;
}

void ui_fill(Drawable d, GC gc, int x, int y, int w, int h, uint32_t c)
{
	if (w <= 0 || h <= 0 || !ui_clip(&x, &y, &w, &h))
		return;
	XSetForeground(X.dpy, gc, pix(c));
	XFillRectangle(X.dpy, d, gc, x, y, w, h);
}

void ui_line(Drawable d, GC gc, int x0, int y0, int x1, int y1, uint32_t c)
{
	XSetForeground(X.dpy, gc, pix(c));
	XDrawLine(X.dpy, d, gc, x0, y0, x1, y1);
}

void ui_hline(Drawable d, GC gc, int x0, int x1, int y, uint32_t c)
{
	ui_fill(d, gc, x0, y, x1 - x0 + 1, 1, c);
}

void ui_vline(Drawable d, GC gc, int x, int y0, int y1, uint32_t c)
{
	ui_fill(d, gc, x, y0, 1, y1 - y0 + 1, c);
}

void ui_point(Drawable d, GC gc, int x, int y, uint32_t c)
{
	ui_fill(d, gc, x, y, 1, 1, c);
}

void ui_rect(Drawable d, GC gc, int x, int y, int w, int h, uint32_t c)
{
	if (w <= 0 || h <= 0)
		return;
	ui_hline(d, gc, x, x + w - 1, y, c);
	ui_hline(d, gc, x, x + w - 1, y + h - 1, c);
	ui_vline(d, gc, x, y, y + h - 1, c);
	ui_vline(d, gc, x + w - 1, y, y + h - 1, c);
}

static void edge(Drawable d, GC gc, int x, int y, int w, int h, uint32_t tl, uint32_t br)
{
	ui_hline(d, gc, x, x + w - 2, y, tl);
	ui_vline(d, gc, x, y, y + h - 2, tl);
	ui_hline(d, gc, x, x + w - 1, y + h - 1, br);
	ui_vline(d, gc, x + w - 1, y, y + h - 1, br);
}

/* Push-button edge: white and black outside, light and grey inside. */
void ui_raised(Drawable d, GC gc, int x, int y, int w, int h)
{
	edge(d, gc, x, y, w, h, C_HILITE, C_DARK);
	edge(d, gc, x + 1, y + 1, w - 2, h - 2, C_LIGHT, C_SHADOW);
}

/* Edit-field edge: grey and white outside, black and light inside. */
void ui_sunken(Drawable d, GC gc, int x, int y, int w, int h)
{
	edge(d, gc, x, y, w, h, C_SHADOW, C_HILITE);
	edge(d, gc, x + 1, y + 1, w - 2, h - 2, C_DARK, C_LIGHT);
}

void ui_thin_raised(Drawable d, GC gc, int x, int y, int w, int h)
{
	edge(d, gc, x, y, w, h, C_HILITE, C_SHADOW);
}

void ui_thin_sunken(Drawable d, GC gc, int x, int y, int w, int h)
{
	edge(d, gc, x, y, w, h, C_SHADOW, C_HILITE);
}

/* Push-button held down. */
void ui_pressed(Drawable d, GC gc, int x, int y, int w, int h)
{
	ui_rect(d, gc, x, y, w, h, C_DARK);
	ui_rect(d, gc, x + 1, y + 1, w - 2, h - 2, C_SHADOW);
}

void ui_dither(Drawable d, GC gc, int x, int y, int w, int h, uint32_t a, uint32_t b)
{
	ui_fill(d, gc, x, y, w, h, a);
	XSetForeground(X.dpy, gc, pix(b));
	XPoint pts[512];
	int n = 0;
	for (int j = 0; j < h; j++) {
		for (int i = (j + x + y) & 1; i < w; i += 2) {
			pts[n].x = x + i;
			pts[n].y = y + j;
			if (++n == 512) {
				XDrawPoints(X.dpy, d, gc, pts, n, CoordModeOrigin);
				n = 0;
			}
		}
	}
	if (n)
		XDrawPoints(X.dpy, d, gc, pts, n, CoordModeOrigin);
}

void ui_focus_rect(Drawable d, GC gc, int x, int y, int w, int h)
{
	XSetForeground(X.dpy, gc, pix(C_DARK));
	for (int i = 0; i < w; i += 2) {
		XDrawPoint(X.dpy, d, gc, x + i, y);
		XDrawPoint(X.dpy, d, gc, x + i, y + h - 1);
	}
	for (int j = 0; j < h; j += 2) {
		XDrawPoint(X.dpy, d, gc, x, y + j);
		XDrawPoint(X.dpy, d, gc, x + w - 1, y + j);
	}
}

int ui_text_nwidth(const UiFont *f, const char *s, size_t n)
{
	int w = 0;
	for (size_t i = 0; i < n && s[i]; i++)
		w += f->adv[ui_glyph((unsigned char)s[i])];
	return w;
}

int ui_text_width(const UiFont *f, const char *s)
{
	return ui_text_nwidth(f, s, strlen(s));
}

/* Width of a label whose '&' marks the mnemonic letter. */
int ui_label_width(const UiFont *f, const char *s)
{
	char buf[256];
	size_t n = 0;
	for (; *s && n + 1 < sizeof buf; s++)
		if (*s != '&')
			buf[n++] = *s;
	buf[n] = 0;
	return ui_text_width(f, buf);
}

/* y is the top of the text line. */
void ui_text(Drawable d, GC gc, const UiFont *f, int x, int y, const char *s, uint32_t c)
{
	XRectangle r[256];
	int n = 0;
	XSetForeground(X.dpy, gc, pix(c));
	for (; *s; s++) {
		int g = ui_glyph((unsigned char)*s);
		for (int k = f->first[g]; k < f->first[g + 1]; k++) {
			if (n == (int)(sizeof r / sizeof *r)) {
				XFillRectangles(X.dpy, d, gc, r, n);
				n = 0;
			}
			const UiRun *u = &f->runs[k];
			r[n++] = (XRectangle){ (short)(x + u->x), (short)(y + u->y), u->w, 1 };
		}
		x += f->adv[g];
	}
	if (n)
		XFillRectangles(X.dpy, d, gc, r, n);
}

void ui_label(Drawable d, GC gc, const UiFont *f, int x, int y, const char *s,
              uint32_t c, int underline)
{
	char buf[256];
	size_t n = 0;
	int ux = -1, uw = 0;
	for (; *s && n + 1 < sizeof buf; s++) {
		if (*s == '&' && s[1]) {
			s++;
			if (*s != '&') {
				ux = ui_text_nwidth(f, buf, n);
				uw = ui_text_nwidth(f, s, 1);
			}
		}
		buf[n++] = *s;
	}
	buf[n] = 0;
	ui_text(d, gc, f, x, y, buf, c);
	if (underline && ux >= 0)
		ui_hline(d, gc, x + ux, x + ux + uw - 1, y + f->ascent + 1, c);
}

void ui_label_disabled(Drawable d, GC gc, const UiFont *f, int x, int y, const char *s)
{
	ui_label(d, gc, f, x + 1, y + 1, s, C_HILITE, 1);
	ui_label(d, gc, f, x, y, s, C_SHADOW, 1);
}

static const struct {
	char ch;
	uint32_t c;
} icon_map[] = {
	{ 'k', 0x000000 }, { 'w', 0xFFFFFF }, { 'g', 0x808080 }, { 's', 0xC0C0C0 },
	{ 'l', 0xDFDFDF }, { 'r', 0xFF0000 }, { 'R', 0x800000 }, { 'y', 0xFFFF00 },
	{ 'Y', 0x808000 }, { 'b', 0x0000FF }, { 'B', 0x000080 }, { 'c', 0x00FFFF },
	{ 'C', 0x008080 }, { 'n', 0x00FF00 }, { 'G', 0x008000 }, { 'm', 0xFF00FF },
	{ 'o', 0xFF8040 }, { 't', 0xE0B070 }, { 'e', 0x804000 }, { 'p', 0xFFC0C0 },
};

static int icon_color(char ch, uint32_t *c)
{
	for (size_t i = 0; i < sizeof icon_map / sizeof *icon_map; i++) {
		if (icon_map[i].ch == ch) {
			*c = icon_map[i].c;
			return 1;
		}
	}
	return 0;
}

/* Draws the icon with one XDrawPoints request per colour. */
void ui_icon(Drawable d, GC gc, int x, int y, const char *const *rows)
{
	XPoint pts[16 * 32];
	for (size_t k = 0; k < sizeof icon_map / sizeof *icon_map; k++) {
		int n = 0;
		for (int j = 0; j < 16 && rows[j]; j++) {
			for (int i = 0; rows[j][i] && i < 32; i++) {
				if (rows[j][i] == icon_map[k].ch) {
					pts[n].x = (short)(x + i);
					pts[n].y = (short)(y + j);
					n++;
				}
			}
		}
		if (n) {
			XSetForeground(X.dpy, gc, pix(icon_map[k].c));
			XDrawPoints(X.dpy, d, gc, pts, n, CoordModeOrigin);
		}
	}
}

/* Embossed rendering of an icon, for disabled controls. */
void ui_icon_gray(Drawable d, GC gc, int x, int y, const char *const *rows)
{
	for (int pass = 0; pass < 2; pass++) {
		for (int j = 0; j < 16 && rows[j]; j++) {
			for (int i = 0; rows[j][i]; i++) {
				uint32_t c;
				if (!icon_color(rows[j][i], &c))
					continue;
				int lum = ((c >> 16 & 255) * 3 + (c >> 8 & 255) * 6 + (c & 255)) / 10;
				if (lum > 160)
					continue;
				if (pass == 0)
					ui_point(d, gc, x + i + 1, y + j + 1, C_HILITE);
				else
					ui_point(d, gc, x + i, y + j, C_SHADOW);
			}
		}
	}
}

void ui_check(Drawable d, GC gc, int x, int y, uint32_t c)
{
	for (int i = 0; i < 7; i++) {
		int dy = i < 3 ? i : 4 - (i - 2);
		ui_vline(d, gc, x + i, y + 2 + dy, y + 4 + dy, c);
	}
}

/* Solid triangle of size 4 (7 wide); dir 0=up 1=down 2=left 3=right.
 * (x,y) is the triangle's centre. */
void ui_arrow(Drawable d, GC gc, int x, int y, int dir, uint32_t c)
{
	for (int i = 0; i < 4; i++) {
		switch (dir) {
		case 0: ui_hline(d, gc, x - i, x + i, y - 2 + i, c); break;
		case 1: ui_hline(d, gc, x - 3 + i, x + 3 - i, y - 1 + i, c); break;
		case 2: ui_vline(d, gc, x - 2 + i, y - i, y + i, c); break;
		default: ui_vline(d, gc, x - 1 + i, y - 3 + i, y + 3 - i, c); break;
		}
	}
}

/* Thumb geometry along the track; returns 0 when everything is visible. */
int ui_scroll_thumb(Rect r, int vertical, int pos, int page, int total, int *tpos, int *tlen)
{
	int len = vertical ? r.h : r.w;
	int track = len - 32;
	if (total <= page || track < 8)
		return 0;
	int t = (int)((long long)track * page / total);
	if (t < 8)
		t = 8;
	int range = total - page;
	*tlen = t;
	*tpos = 16 + (int)((long long)(track - t) * pos / range);
	return 1;
}

/* pressed: 1 = first arrow, 2 = second arrow. */
void ui_scrollbar(Drawable d, GC gc, Rect r, int vertical, int pos, int page, int total,
                  int pressed)
{
	ui_dither(d, gc, r.x, r.y, r.w, r.h, C_FACE, C_HILITE);
	int bx2 = vertical ? r.x : r.x + r.w - 16, by2 = vertical ? r.y + r.h - 16 : r.y;
	for (int k = 0; k < 2; k++) {
		int bx = k ? bx2 : r.x, by = k ? by2 : r.y, off = pressed == k + 1;
		ui_fill(d, gc, bx, by, 16, 16, C_FACE);
		if (off)
			ui_rect(d, gc, bx, by, 16, 16, C_SHADOW);
		else
			ui_raised(d, gc, bx, by, 16, 16);
		int dir = vertical ? (k ? 1 : 0) : (k ? 3 : 2);
		ui_arrow(d, gc, bx + 7 + off, by + 7 + off, dir, total > page ? C_DARK : C_SHADOW);
	}
	int tp, tl;
	if (ui_scroll_thumb(r, vertical, pos, page, total, &tp, &tl)) {
		int tx = vertical ? r.x : r.x + tp, ty = vertical ? r.y + tp : r.y;
		int tw = vertical ? 16 : tl, th = vertical ? tl : 16;
		ui_fill(d, gc, tx, ty, tw, th, C_FACE);
		ui_raised(d, gc, tx, ty, tw, th);
	}
}

/* Draws w*h 0xRRGGBB pixels at (dx,dy). */
void ui_put_rgb(Drawable d, GC gc, const uint32_t *px, int w, int h, int dx, int dy)
{
	if (w <= 0 || h <= 0)
		return;
	XImage *xi = XCreateImage(X.dpy, X.visual, X.depth, ZPixmap, 0, NULL, w, h, 32, 0);
	if (!xi)
		return;
	static const uint16_t one = 1;
	int host_order = *(const uint8_t *)&one ? LSBFirst : MSBFirst;
	if (standard_masks && xi->bits_per_pixel == 32 && xi->byte_order == host_order &&
	    xi->bytes_per_line == w * 4) {
		/* The server takes our pixels as they are. */
		xi->data = (char *)px;
		XPutImage(X.dpy, d, gc, xi, 0, 0, dx, dy, w, h);
	} else {
		/* Other depths (16-bit displays) and byte orders: let Xlib pack
		 * each pixel in the server's format, in bands as tall as memory
		 * allows. */
		int bh = h;
		char *buf;
		while (!(buf = xmalloc((size_t)xi->bytes_per_line * bh)) && bh > 1)
			bh = (bh + 1) / 2;
		if (buf) {
			xi->data = buf;
			for (int y0 = 0; y0 < h; y0 += bh) {
				int n = h - y0 < bh ? h - y0 : bh;
				for (int y = 0; y < n; y++)
					for (int x = 0; x < w; x++)
						XPutPixel(xi, x, y, pix(px[(size_t)(y0 + y) * w + x]));
				XPutImage(X.dpy, d, gc, xi, 0, 0, dx, dy + y0, w, n);
			}
			free(buf);
		}
	}
	xi->data = NULL;
	XDestroyImage(xi);
}
