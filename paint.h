#ifndef PAINT_H
#define PAINT_H

#include <stdint.h>
#include <stddef.h>
#include <X11/Xlib.h>

/* ---- memory (alloc.c): like malloc and friends, NULL when out ---- */

void *xmalloc(size_t n);
/* how messages about it begin */
#define NOMEM_MSG "There is not enough memory"
void *xcalloc(size_t n, size_t size);
void *xrealloc(void *p, size_t n);

/* ---- images: 0x00RRGGBB pixels, row-major ---- */

typedef struct {
	int w, h;
	uint32_t *px;
} Image;

/* The largest picture width or height Paint makes or opens, and the
 * largest file it reads: room for such a picture in any format. */
#define IMG_MAX 16384
#define IMG_FILE_MAX ((size_t)IMG_MAX * IMG_MAX * 8 + ((size_t)1 << 20))

/* Functions returning an Image return one with px NULL when there is no
 * memory for it. */
Image img_new(int w, int h, uint32_t fill);
Image img_dup(const Image *src);
void img_free(Image *im);
Image img_crop(const Image *src, int x, int y, int w, int h, uint32_t fill);
void img_blit(Image *dst, const Image *src, const uint8_t *mask, int dx, int dy,
              int transparent, uint32_t key);

static inline uint32_t img_get(const Image *im, int x, int y)
{
	return im->px[(size_t)y * im->w + x];
}

static inline void img_put(Image *im, int x, int y, uint32_t c)
{
	if (x >= 0 && y >= 0 && x < im->w && y < im->h)
		im->px[(size_t)y * im->w + x] = c;
}

/* ---- raster operations (draw.c) ---- */

enum { SHAPE_RECT, SHAPE_ELLIPSE, SHAPE_RRECT };
enum { FILL_OUTLINE, FILL_BOTH, FILL_SOLID };

/* brush shapes, in options-box order: 3 sizes each of round, square, '/', '\' */
#define NBRUSH 12

void draw_fill_rect(Image *im, int x0, int y0, int x1, int y1, uint32_t c);
void draw_brush(Image *im, int x, int y, int brush, uint32_t c);
void draw_brush_line(Image *im, int x0, int y0, int x1, int y1, int brush, uint32_t c);
void draw_line(Image *im, int x0, int y0, int x1, int y1, int width, uint32_t c);
void draw_eraser(Image *im, int x, int y, int size, uint32_t c);
void draw_eraser_line(Image *im, int x0, int y0, int x1, int y1, int size, uint32_t c);
void draw_color_eraser_line(Image *im, int x0, int y0, int x1, int y1, int size,
                            uint32_t from, uint32_t to);
/* draw_polygon and flood_fill return 0, having done nothing or part of
 * their work, when out of memory; polygon_mask returns NULL. */
void draw_shape(Image *im, int kind, int x0, int y0, int x1, int y1, int width,
                int mode, uint32_t line, uint32_t fill);
int draw_polygon(Image *im, const int *xy, int n, int width, int mode,
                 uint32_t line, uint32_t fill);
void draw_polyline(Image *im, const int *xy, int n, int width, uint32_t c);
void draw_bezier(Image *im, const int *xy4, int width, uint32_t c);
void draw_spray(Image *im, int x, int y, int radius, int count, uint32_t c);
int flood_fill(Image *im, int x, int y, uint32_t c);
uint8_t *polygon_mask(const int *xy, int n, int ox, int oy, int w, int h);

Image img_flip_h(const Image *src);
Image img_flip_v(const Image *src);
Image img_rotate(const Image *src, int quarter_turns);
Image img_stretch(const Image *src, int w, int h);
Image img_skew(const Image *src, double hdeg, double vdeg, uint32_t bg);
void img_stretch_skew_size(int w, int h, int sh, int sv, double hdeg, double vdeg, double *nw,
                           double *nh);
void img_invert(Image *im);

/* ---- BMP and PNG files (bmp.c, png.c) ---- */

int img_load(const char *path, Image *out, char *err, size_t errlen);
int img_save(const char *path, const Image *im, char *err, size_t errlen);
uint8_t *bmp_encode(const Image *im, size_t *len);
int bmp_decode(const uint8_t *data, size_t len, Image *out, char *err, size_t errlen);
uint8_t *png_encode(const Image *im, size_t *len);
int png_decode(const uint8_t *data, size_t len, Image *out, char *err, size_t errlen);

/* ---- X11 user interface support (ui.c) ---- */

typedef struct {
	int x, y, w, h;
} Rect;

static inline int rect_has(Rect r, int x, int y)
{
	return x >= r.x && y >= r.y && x < r.x + r.w && y < r.y + r.h;
}

enum {
	C_FACE = 0xC0C0C0,
	C_LIGHT = 0xDFDFDF,
	C_HILITE = 0xFFFFFF,
	C_SHADOW = 0x808080,
	C_DARK = 0x000000,
	C_SELBG = 0x000080,
	C_SELFG = 0xFFFFFF,
	C_WORKSPACE = 0x808080,
	C_TITLE = 0x000080,
};

/* The built-in interface font (font.c). */
typedef struct {
	unsigned char x, y, w;
} UiRun;

typedef struct {
	int ascent, descent;
	unsigned char adv[96];
	unsigned short first[97];
	UiRun *runs;
} UiFont;

extern UiFont ui_font_regular, ui_font_bold;
void ui_font_init(void);
int ui_glyph(unsigned char c);

typedef struct {
	Display *dpy;
	int screen;
	Visual *visual;
	int depth;
	Colormap cmap;
	const UiFont *font;
	const UiFont *bold;
	Atom wm_protocols, wm_delete, clipboard, targets, utf8, incr;
	Atom mime_png, mime_bmp, xa_atom, prop;
} XCtx;

extern XCtx X;

unsigned long pix(uint32_t rgb);
void ui_init_ctx(void);
void ui_trap_errors(void);
int ui_untrap_errors(void);
int ui_clip(int *x, int *y, int *w, int *h);
void ui_fill(Drawable d, GC gc, int x, int y, int w, int h, uint32_t c);
void ui_line(Drawable d, GC gc, int x0, int y0, int x1, int y1, uint32_t c);
void ui_hline(Drawable d, GC gc, int x0, int x1, int y, uint32_t c);
void ui_vline(Drawable d, GC gc, int x, int y0, int y1, uint32_t c);
void ui_point(Drawable d, GC gc, int x, int y, uint32_t c);
void ui_rect(Drawable d, GC gc, int x, int y, int w, int h, uint32_t c);
void ui_raised(Drawable d, GC gc, int x, int y, int w, int h);
void ui_sunken(Drawable d, GC gc, int x, int y, int w, int h);
void ui_thin_raised(Drawable d, GC gc, int x, int y, int w, int h);
void ui_thin_sunken(Drawable d, GC gc, int x, int y, int w, int h);
void ui_pressed(Drawable d, GC gc, int x, int y, int w, int h);
void ui_dither(Drawable d, GC gc, int x, int y, int w, int h, uint32_t a, uint32_t b);
void ui_focus_rect(Drawable d, GC gc, int x, int y, int w, int h);
int ui_text_nwidth(const UiFont *f, const char *s, size_t n);
int ui_text_width(const UiFont *f, const char *s);
int ui_label_width(const UiFont *f, const char *s);
void ui_text(Drawable d, GC gc, const UiFont *f, int x, int y, const char *s, uint32_t c);
void ui_label(Drawable d, GC gc, const UiFont *f, int x, int y, const char *s,
              uint32_t c, int underline);
void ui_label_disabled(Drawable d, GC gc, const UiFont *f, int x, int y, const char *s);
void ui_icon(Drawable d, GC gc, int x, int y, const char *const *rows);
void ui_icon_gray(Drawable d, GC gc, int x, int y, const char *const *rows);
void ui_check(Drawable d, GC gc, int x, int y, uint32_t c);
void ui_arrow(Drawable d, GC gc, int x, int y, int dir, uint32_t c);
void ui_scrollbar(Drawable d, GC gc, Rect r, int vertical, int pos, int page, int total,
                  int pressed);
int ui_scroll_thumb(Rect r, int vertical, int pos, int page, int total, int *tpos, int *tlen);
void ui_put_rgb(Drawable d, GC gc, const uint32_t *px, int w, int h, int dx, int dy);
int ui_font_ascent(void);
int ui_font_height(void);

/* tool icons (icons.c) */
extern const char *const tool_icons[16][16];
extern const char *const icon_folder[16];
extern const char *const icon_bmpfile[16];

/* ---- dialogs (dialog.c) ---- */

enum { MB_OK, MB_YESNO, MB_YESNOCANCEL };
enum { ID_CANCEL = -1, ID_OK = 1, ID_YES = 2, ID_NO = 3 };

void dlg_init(Window owner);
int dlg_message(const char *title, const char *text, int kind);
int dlg_file(const char *title, int saving, char *path, size_t pathlen);
int dlg_attributes(int *w, int *h);
int dlg_flip_rotate(int *op);
int dlg_stretch_skew(int w, int h, int *sh, int *sv, int *kh, int *kv);
int dlg_zoom(int *zoom);
int dlg_edit_color(uint32_t *c, uint32_t *custom);
void dlg_about(void);

/* Handles repaint and clipboard events for the main window; dialogs pass
 * it every event that is not their own while they are open. */
void app_background_event(XEvent *ev);

#endif
