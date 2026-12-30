#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#include <X11/Xatom.h>
#include <X11/Xutil.h>
#include <X11/cursorfont.h>
#include <X11/keysym.h>

#include "paint.h"

#define UNDO_LEVELS 3
#define MENU_H 20
#define MENU_X 0 /* left edge of the first menu bar item */
#define FONTBAR_W 352
#define FONTBAR_H 50
#define TOOLBOX_W 56
#define COLORBOX_H 48
#define STATUS_H 20
#define MARGIN 4
#define DEFAULT_W 400
#define DEFAULT_H 300
#define AIRBRUSH_MS 25
#define DBLCLICK_MS 400

enum {
	T_FREESEL, T_SELECT, T_ERASER, T_FILL, T_PICK, T_MAGNIFY, T_PENCIL, T_BRUSH,
	T_AIRBRUSH, T_TEXT, T_LINE, T_CURVE, T_RECT, T_POLYGON, T_ELLIPSE, T_RRECT, NTOOLS
};

static const char *const tool_names[NTOOLS] = {
	"Free-Form Select", "Select", "Eraser/Color Eraser", "Fill With Color", "Pick Color",
	"Magnifier", "Pencil", "Brush", "Airbrush", "Text", "Line", "Curve", "Rectangle",
	"Polygon", "Ellipse", "Rounded Rectangle",
};

/* Each tool's key, with Shift for the second tool on the same key. The
 * tooltips show them too. */
static const struct {
	KeySym ks;
	int shift;
	const char *label;
} tool_keys[NTOOLS] = {
	[T_FREESEL] = { XK_s, 1, "Shift+S" }, [T_SELECT] = { XK_s, 0, "S" },
	[T_ERASER] = { XK_e, 0, "E" },        [T_FILL] = { XK_f, 0, "F" },
	[T_PICK] = { XK_i, 0, "I" },          [T_MAGNIFY] = { XK_z, 0, "Z" },
	[T_PENCIL] = { XK_p, 0, "P" },        [T_BRUSH] = { XK_b, 0, "B" },
	[T_AIRBRUSH] = { XK_a, 0, "A" },      [T_TEXT] = { XK_t, 0, "T" },
	[T_LINE] = { XK_l, 0, "L" },          [T_CURVE] = { XK_l, 1, "Shift+L" },
	[T_RECT] = { XK_r, 0, "R" },          [T_POLYGON] = { XK_n, 0, "N" },
	[T_ELLIPSE] = { XK_o, 0, "O" },       [T_RRECT] = { XK_r, 1, "Shift+R" },
};

static const char *const tool_help[NTOOLS] = {
	"Selects a free-form part of the picture to move, copy, or edit.",
	"Selects a rectangular part of the picture to move, copy, or edit.",
	"Erases part of the picture; the right button replaces the drawing color only.",
	"Fills an enclosed area with the current color.",
	"Picks up a color from the picture for drawing.",
	"Changes the magnification.",
	"Draws a free-form line one pixel wide.",
	"Draws using a brush with the selected shape and size.",
	"Sprays paint with the selected airbrush size.",
	"Inserts text into the picture.",
	"Draws a straight line with the selected line width.",
	"Draws a curved line with the selected line width.",
	"Draws a rectangle with the selected fill style.",
	"Draws a polygon with the selected fill style.",
	"Draws an ellipse with the selected fill style.",
	"Draws a rounded rectangle with the selected fill style.",
};

static const uint32_t default_palette[28] = {
	0x000000, 0x808080, 0x800000, 0x808000, 0x008000, 0x008080, 0x000080,
	0x800080, 0x808040, 0x004040, 0x0080FF, 0x004080, 0x8000FF, 0x804000,
	0xFFFFFF, 0xC0C0C0, 0xFF0000, 0xFFFF00, 0x00FF00, 0x00FFFF, 0x0000FF,
	0xFF00FF, 0xFFFF80, 0x00FF80, 0x80FFFF, 0x8080FF, 0xFF0080, 0xFF8040,
};

static const int eraser_sizes[4] = { 4, 6, 8, 10 };
static const int airbrush_radius[3] = { 4, 8, 12 };
static const int mag_levels[4] = { 1, 2, 6, 8 };

/* ---- commands and menus ---- */

enum {
	CMD_NONE, CMD_NEW, CMD_OPEN, CMD_SAVE, CMD_SAVEAS, CMD_EXIT,
	CMD_UNDO, CMD_REDO, CMD_CUT, CMD_COPY, CMD_PASTE, CMD_CLEARSEL, CMD_SELALL,
	CMD_COPYTO, CMD_PASTEFROM,
	CMD_VTOOLS, CMD_VCOLORS, CMD_VSTATUS, CMD_VTEXT, CMD_ZNORMAL, CMD_ZLARGE, CMD_ZIN, CMD_ZOUT, CMD_ZCUSTOM,
	CMD_GRID, CMD_VIEWBMP,
	CMD_FLIP, CMD_STRETCH, CMD_INVERT, CMD_ATTR, CMD_CLEARIMG, CMD_OPAQUE,
	CMD_EDITCOLORS, CMD_HELP, CMD_ABOUT,
	CMD_FONT0 = 100, CMD_SIZE0 = 200,
};

typedef struct Menu Menu;
typedef struct {
	const char *label, *accel;
	int cmd;
	const Menu *sub;
	const char *help;
} MenuItem;

struct Menu {
	const MenuItem *items;
	int n;
};

#define NITEMS(a) ((int)(sizeof(a) / sizeof *(a)))

static const MenuItem file_items[] = {
	{ "&New", "Ctrl+N", CMD_NEW, NULL, "Creates a new picture." },
	{ "&Open...", "Ctrl+O", CMD_OPEN, NULL, "Opens an existing picture." },
	{ "&Save", "Ctrl+S", CMD_SAVE, NULL, "Saves the active picture." },
	{ "Save &As...", "", CMD_SAVEAS, NULL, "Saves the active picture with a new name." },
	{ NULL, NULL, 0, NULL, NULL },
	{ "E&xit", "Alt+F4", CMD_EXIT, NULL, "Quits Paint." },
};

static const MenuItem edit_items[] = {
	{ "&Undo", "Ctrl+Z", CMD_UNDO, NULL, "Undoes the last action." },
	{ "&Repeat", "F4", CMD_REDO, NULL, "Redoes the previously undone action." },
	{ NULL, NULL, 0, NULL, NULL },
	{ "Cu&t", "Ctrl+X", CMD_CUT, NULL, "Cuts the selection and puts it on the Clipboard." },
	{ "&Copy", "Ctrl+C", CMD_COPY, NULL, "Copies the selection and puts it on the Clipboard." },
	{ "&Paste", "Ctrl+V", CMD_PASTE, NULL, "Inserts the contents of the Clipboard." },
	{ "C&lear Selection", "Del", CMD_CLEARSEL, NULL, "Deletes the selection." },
	{ "Select &All", "Ctrl+A", CMD_SELALL, NULL, "Selects everything." },
	{ NULL, NULL, 0, NULL, NULL },
	{ "C&opy To...", "", CMD_COPYTO, NULL, "Copies the selection to a file." },
	{ "Paste &From...", "", CMD_PASTEFROM, NULL, "Pastes a file into the selection." },
};

static const MenuItem zoom_items[] = {
	{ "&Normal Size", "Ctrl+PgUp", CMD_ZNORMAL, NULL, "Zooms the picture to 100%." },
	{ "&Large Size", "Ctrl+PgDn", CMD_ZLARGE, NULL, "Zooms the picture to 400%." },
	{ "Zoom &In", "Ctrl+=", CMD_ZIN, NULL, "Zooms the picture to the next larger size." },
	{ "Zoom &Out", "Ctrl+-", CMD_ZOUT, NULL, "Zooms the picture to the next smaller size." },
	{ "C&ustom...", "", CMD_ZCUSTOM, NULL, "Zooms the picture." },
	{ NULL, NULL, 0, NULL, NULL },
	{ "Show &Grid", "Ctrl+G", CMD_GRID, NULL, "Shows or hides the grid." },
};
static const Menu zoom_menu = { zoom_items, NITEMS(zoom_items) };

static const MenuItem view_items[] = {
	{ "&Tool Box", "Ctrl+T", CMD_VTOOLS, NULL, "Shows or hides the tool box." },
	{ "&Color Box", "Ctrl+L", CMD_VCOLORS, NULL, "Shows or hides the color box." },
	{ "&Status Bar", "", CMD_VSTATUS, NULL, "Shows or hides the status bar." },
	{ "T&ext Toolbar", "", CMD_VTEXT, NULL, "Shows or hides the text toolbar." },
	{ NULL, NULL, 0, NULL, NULL },
	{ "&Zoom", "", CMD_NONE, &zoom_menu, "Zooms the picture." },
	{ "&View Bitmap", "Ctrl+F", CMD_VIEWBMP, NULL, "Displays the entire picture." },
};

static const MenuItem image_items[] = {
	{ "&Flip/Rotate...", "Ctrl+R", CMD_FLIP, NULL, "Flips or rotates the picture or a selection." },
	{ "&Stretch/Skew...", "Ctrl+W", CMD_STRETCH, NULL, "Stretches or skews the picture or a selection." },
	{ "&Invert Colors", "Ctrl+I", CMD_INVERT, NULL, "Inverts the colors of the picture or a selection." },
	{ "&Attributes...", "Ctrl+E", CMD_ATTR, NULL, "Changes the size of the picture." },
	{ "&Clear Image", "Ctrl+Shft+N", CMD_CLEARIMG, NULL, "Clears the picture or selection." },
	{ "&Draw Opaque", "", CMD_OPAQUE, NULL, "Makes the current selection either opaque or transparent." },
};

static const MenuItem colors_items[] = {
	{ "&Edit Colors...", "", CMD_EDITCOLORS, NULL, "Creates a new color." },
};

static const MenuItem help_items[] = {
	{ "&Help Topics", "", CMD_HELP, NULL, "Lists tips and keyboard shortcuts." },
	{ NULL, NULL, 0, NULL, NULL },
	{ "&About Paint", "", CMD_ABOUT, NULL, "Displays program information." },
};

static const struct {
	const char *label;
	Menu menu;
} menubar[] = {
	{ "&File", { file_items, NITEMS(file_items) } },
	{ "&Edit", { edit_items, NITEMS(edit_items) } },
	{ "&View", { view_items, NITEMS(view_items) } },
	{ "&Image", { image_items, NITEMS(image_items) } },
	{ "&Colors", { colors_items, NITEMS(colors_items) } },
	{ "&Help", { help_items, NITEMS(help_items) } },
};
#define NMENUS NITEMS(menubar)

/* ---- text tool fonts ---- */

static const struct {
	const char *name, *xname;
} font_families[] = {
	{ "Helvetica", "helvetica" },
	{ "Times", "times" },
	{ "Courier", "courier" },
	{ "New Century Schoolbook", "new century schoolbook" },
	{ "Lucida", "lucida" },
	{ "Lucida Bright", "lucidabright" },
	{ "Lucida Typewriter", "lucidatypewriter" },
	{ "Utopia", "utopia" },
	{ "Charter", "charter" },
	{ "Avant Garde", "avantgarde" },
	{ "Bookman", "bookman" },
	{ "Palatino", "palatino" },
	{ "Nimbus Sans", "nimbus sans" },
	{ "Nimbus Roman", "nimbus roman" },
	{ "DejaVu Sans", "dejavu sans" },
	{ "DejaVu Serif", "dejavu serif" },
	{ "Liberation Sans", "liberation sans" },
	{ "Liberation Serif", "liberation serif" },
};
#define NFAMILIES NITEMS(font_families)

static const char *const font_sizes[] = {
	"8", "9", "10", "11", "12", "14", "16", "18", "20", "22", "24", "26", "28", "36", "48", "72",
};
#define NSIZES NITEMS(font_sizes)

/* ---- application state ---- */

typedef struct {
	int active;
	int x, y, w, h; /* on-canvas rectangle, image pixels */
	Image buf;      /* pixels; stretched to w*h when drawn */
	uint8_t *mask;  /* buf.w*buf.h, NULL means the whole rectangle */
	int lifted;     /* pixels float above the picture */
} Selection;

typedef struct {
	size_t start, len;
} TextLine;

enum {
	DRAG_NONE, DRAG_TOOL, DRAG_SELMOVE, DRAG_SELSIZE, DRAG_CANVAS, DRAG_HSB, DRAG_VSB,
	DRAG_MARQUEE, DRAG_TEXTBOX, DRAG_FONTBAR,
};

static struct {
	Window win;
	GC gc;
	Pixmap back;
	int ww, wh;
	Cursor cursors[NTOOLS], cur_arrow, cur_move, cur_size[8], cur_text;
	Cursor cur_now;
	Time last_time;
	int quit;

	Image img;
	char path[PATH_MAX];
	int dirty;
	Image undo[UNDO_LEVELS], redo[UNDO_LEVELS];
	int nundo, nredo;

	uint32_t fg, bg, pal[28], custom[16];
	int pal_sel;
	int tool, prev_tool;
	int brush, eraser, airbrush, linew, fillmode, transparent;
	int zoom, scrollx, scrolly;
	int show_tools, show_colors, show_status, show_text, show_grid, viewbmp;

	Rect menubar_r, textbar, toolbox, optbox, colorbox, status, work, view, hsb, vsb;
	int has_hsb, has_vsb;
	uint32_t *vbuf;
	size_t vbuf_cap;

	/* pointer */
	int mx, my, hover, hix, hiy;
	int drag, drag_btn, ax, ay, px, py, handle, grab_x, grab_y;
	Rect sel_start;
	int canvas_w, canvas_h;
	Time last_press;
	int last_press_x, last_press_y;
	int poly_active, npoly, cappoly;
	int poly_ok; /* every point of a free-form outline was stored */
	int *poly;
	uint32_t poly_line, poly_fill;
	int curve_stage;
	int curve[8];
	uint32_t curve_color;
	int sb_grab;
	int tool_down; /* toolbox button held */

	Selection sel;

	struct {
		int active;
		int x, y, w, h;
		char *s;
		size_t len, cap, caret;
		Image base;
		TextLine *lines; /* layout, from text_layout */
		int caplines;
		int cut; /* text_layout ran out of memory and left lines out */
	} text;
	int family, fsize, fbold, fitalic, funder;
	int fontbar_x, fontbar_y; /* floating Fonts palette, relative to the workspace */
	int families[NFAMILIES], nfam;
	XFontStruct *tfont;

	/* menus */
	struct {
		const Menu *m;
		int x, y, w, h, hot;
	} pop[2];
	int npop, menu_top, menu_hot, menu_kbd;
	MenuItem drop_items[NFAMILIES > NSIZES ? NFAMILIES : NSIZES];
	Menu drop_menu;

	/* clipboard */
	Image clip;
	int clip_owned;

	const char *status_text;
	int tip_tool; /* tool button under the pointer, plus one */
	int partial;  /* only the workspace and status bar need repainting */
} A;

static void redraw(void);
static void commit_all(void);
static void tool_cancel(void);

/* ---- helpers ---- */

static int floordiv(int a, int b)
{
	return a >= 0 ? a / b : -((-a + b - 1) / b);
}

static long now_ms(void)
{
	struct timeval tv;
	gettimeofday(&tv, NULL);
	return tv.tv_sec * 1000L + tv.tv_usec / 1000;
}

static const char *basename_of(const char *p)
{
	const char *s = strrchr(p, '/');
	return s ? s + 1 : p;
}

static void set_title(void)
{
	char t[PATH_MAX + 32];
	snprintf(t, sizeof t, "%s - Paint", A.path[0] ? basename_of(A.path) : "untitled");
	XStoreName(X.dpy, A.win, t);
	XChangeProperty(X.dpy, A.win, XInternAtom(X.dpy, "_NET_WM_NAME", False), X.utf8, 8,
	                PropModeReplace, (unsigned char *)t, (int)strlen(t));
}

static void message(const char *text)
{
	dlg_message("Paint", text, MB_OK);
}

/* ---- layout ---- */

static void layout(void)
{
	int y = MENU_H, bottom = A.wh;
	A.menubar_r = (Rect){ 0, 0, A.ww, MENU_H };
	A.status = (Rect){ 0, bottom, 0, 0 };
	if (A.show_status) {
		A.status = (Rect){ 0, bottom - STATUS_H, A.ww, STATUS_H };
		bottom -= STATUS_H;
	}
	A.colorbox = (Rect){ 0, bottom, 0, 0 };
	if (A.show_colors) {
		A.colorbox = (Rect){ 0, bottom - COLORBOX_H, A.ww, COLORBOX_H };
		bottom -= COLORBOX_H;
	}
	int left = 0;
	A.toolbox = A.optbox = (Rect){ 0, y, 0, 0 };
	if (A.show_tools) {
		A.toolbox = (Rect){ 0, y, TOOLBOX_W, bottom - y };
		A.optbox = (Rect){ 7, y + 3 + 8 * 25 + 6, 41, 66 };
		left = TOOLBOX_W;
	}
	A.work = (Rect){ left, y, A.ww - left, bottom - y };
	A.textbar = (Rect){ 0, 0, 0, 0 };
	/* The Fonts bar shows only while a text box is open. */
	if (A.show_text && A.tool == T_TEXT && A.text.active) {
		int fx = A.work.x + A.fontbar_x, fy = A.work.y + A.fontbar_y;
		if (fx + FONTBAR_W > A.ww) fx = A.ww - FONTBAR_W;
		if (fy + FONTBAR_H > A.wh) fy = A.wh - FONTBAR_H;
		if (fx < 0) fx = 0;
		if (fy < MENU_H) fy = MENU_H;
		A.textbar = (Rect){ fx, fy, FONTBAR_W, FONTBAR_H };
	}
	Rect in = { A.work.x + 2, A.work.y + 2, A.work.w - 4, A.work.h - 4 };
	int cw = A.img.w * A.zoom + 2 * MARGIN + 4, ch = A.img.h * A.zoom + 2 * MARGIN + 4;
	A.has_hsb = A.has_vsb = 0;
	for (int k = 0; k < 2; k++) {
		int vw = in.w - (A.has_vsb ? 16 : 0), vh = in.h - (A.has_hsb ? 16 : 0);
		A.has_hsb = cw > vw;
		A.has_vsb = ch > vh;
	}
	A.view = (Rect){ in.x, in.y, in.w - (A.has_vsb ? 16 : 0), in.h - (A.has_hsb ? 16 : 0) };
	if (A.view.w < 1) A.view.w = 1;
	if (A.view.h < 1) A.view.h = 1;
	A.hsb = (Rect){ A.view.x, A.view.y + A.view.h, A.view.w, 16 };
	A.vsb = (Rect){ A.view.x + A.view.w, A.view.y, 16, A.view.h };
	int maxx = cw - A.view.w, maxy = ch - A.view.h;
	if (A.scrollx > maxx) A.scrollx = maxx;
	if (A.scrolly > maxy) A.scrolly = maxy;
	if (A.scrollx < 0) A.scrollx = 0;
	if (A.scrolly < 0) A.scrolly = 0;
}

static void origin(int *ox, int *oy)
{
	*ox = A.view.x + MARGIN - A.scrollx;
	*oy = A.view.y + MARGIN - A.scrolly;
}

static void to_image(int sx, int sy, int *ix, int *iy)
{
	int ox, oy;
	origin(&ox, &oy);
	*ix = floordiv(sx - ox, A.zoom);
	*iy = floordiv(sy - oy, A.zoom);
}

static void set_zoom(int z, int ax, int ay)
{
	if (z < 1)
		z = 1;
	A.zoom = z;
	layout();
	A.scrollx = ax * z;
	A.scrolly = ay * z;
	layout();
}

static const int zoom_levels[] = { 1, 2, 3, 4, 5, 6, 7, 8 };
#define NZOOM NITEMS(zoom_levels)

/* The next zoom level above (dir > 0) or below the current one. */
static int zoom_next(int dir)
{
	if (dir > 0) {
		for (int i = 0; i < NZOOM; i++)
			if (zoom_levels[i] > A.zoom)
				return zoom_levels[i];
		return zoom_levels[NZOOM - 1];
	}
	for (int i = NZOOM - 1; i >= 0; i--)
		if (zoom_levels[i] < A.zoom)
			return zoom_levels[i];
	return zoom_levels[0];
}

/* Zooms to z keeping the picture point under window position (sx, sy) in place. */
static void zoom_at(int z, int sx, int sy)
{
	int ox, oy;
	origin(&ox, &oy);
	double ix = (double)(sx - ox) / A.zoom, iy = (double)(sy - oy) / A.zoom;
	A.zoom = z;
	layout();
	A.scrollx = (int)lround(A.view.x + MARGIN + ix * z - sx);
	A.scrolly = (int)lround(A.view.y + MARGIN + iy * z - sy);
	layout();
}

/* Steps the zoom about the cursor when it is over the picture, else the view's centre. */
static void zoom_step(int dir, int sx, int sy)
{
	if (!rect_has(A.view, sx, sy)) {
		sx = A.view.x + A.view.w / 2;
		sy = A.view.y + A.view.h / 2;
	}
	zoom_at(zoom_next(dir), sx, sy);
}

/* ---- undo ---- */

static void no_memory(void)
{
	dlg_message("Paint", "There is not enough memory to complete this operation.", MB_OK);
}

static void drop_oldest_undo(void)
{
	img_free(&A.undo[0]);
	memmove(A.undo, A.undo + 1, (A.nundo - 1) * sizeof *A.undo);
	A.nundo--;
}

static void clear_redo(void)
{
	for (int i = 0; i < A.nredo; i++)
		img_free(&A.redo[i]);
	A.nredo = 0;
}

/* Saves the picture for Undo before an operation changes it. Short of
 * memory it gives up Redo and then the oldest Undo levels; if even that
 * is not enough it tells the user and returns 0, and the operation must
 * not go ahead. */
static int push_undo(void)
{
	if (A.nundo == UNDO_LEVELS)
		drop_oldest_undo();
	Image c;
	while (!(c = img_dup(&A.img)).px) {
		if (A.nredo) {
			clear_redo();
		} else if (A.nundo) {
			drop_oldest_undo();
		} else {
			no_memory();
			return 0;
		}
	}
	A.undo[A.nundo++] = c;
	clear_redo();
	A.dirty = 1;
	return 1;
}

/* Restores the picture to the state saved by the latest push_undo. */
static void restore_base(void)
{
	const Image *b = &A.undo[A.nundo - 1];
	if (b->w != A.img.w || b->h != A.img.h) {
		Image n = img_dup(b);
		if (!n.px)
			return; /* keeps the picture as it is */
		img_free(&A.img);
		A.img = n;
	} else {
		memcpy(A.img.px, b->px, (size_t)b->w * b->h * sizeof *b->px);
	}
}

/* Abandons the operation begun by the latest push_undo. */
static void drop_undo(void)
{
	img_free(&A.img);
	A.img = A.undo[--A.nundo];
}

static void clear_history(void)
{
	for (int i = 0; i < A.nundo; i++)
		img_free(&A.undo[i]);
	for (int i = 0; i < A.nredo; i++)
		img_free(&A.redo[i]);
	A.nundo = A.nredo = 0;
}

/* ---- selection ---- */

static void sel_free(void)
{
	img_free(&A.sel.buf);
	free(A.sel.mask);
	A.sel.mask = NULL;
	A.sel.active = 0;
	A.sel.lifted = 0;
}

/* These two return NULL (px NULL) when out of memory, or given it. */
static uint8_t *mask_from_image(const Image *m)
{
	uint8_t *r = m->px ? xmalloc((size_t)m->w * m->h + 1) : NULL;
	if (!r)
		return NULL;
	for (size_t i = 0; i < (size_t)m->w * m->h; i++)
		r[i] = m->px[i] != 0;
	return r;
}

static Image image_from_mask(const uint8_t *mask, int w, int h)
{
	Image m = img_new(w, h, 0);
	for (size_t i = 0; m.px && i < (size_t)w * h; i++)
		m.px[i] = mask[i] ? 1 : 0;
	return m;
}

/* Resamples the selection buffer to its on-canvas size. Out of memory,
 * the selection goes back to the size of its pixels, and it returns 0. */
static int sel_normalize(void)
{
	Selection *s = &A.sel;
	if (s->buf.w == s->w && s->buf.h == s->h)
		return 1;
	Image n = img_stretch(&s->buf, s->w, s->h);
	uint8_t *nmask = NULL;
	if (n.px && s->mask) {
		Image m = image_from_mask(s->mask, s->buf.w, s->buf.h);
		Image mn = m.px ? img_stretch(&m, s->w, s->h) : m;
		nmask = mask_from_image(&mn);
		img_free(&m);
		img_free(&mn);
	}
	if (!n.px || (s->mask && !nmask)) {
		img_free(&n);
		s->w = s->buf.w;
		s->h = s->buf.h;
		no_memory();
		return 0;
	}
	if (s->mask) {
		free(s->mask);
		s->mask = nmask;
	}
	img_free(&s->buf);
	s->buf = n;
	return 1;
}

/* Detaches the selected pixels from the picture, leaving background
 * behind. Returns 0 if there is no memory to do so. */
static int sel_lift(int leave_hole)
{
	Selection *s = &A.sel;
	if (!s->active || s->lifted)
		return 1;
	if (!push_undo())
		return 0;
	if (leave_hole) {
		for (int j = 0; j < s->buf.h; j++)
			for (int i = 0; i < s->buf.w; i++)
				if (!s->mask || s->mask[(size_t)j * s->buf.w + i])
					img_put(&A.img, s->x + i, s->y + j, A.bg);
	}
	s->lifted = 1;
	return 1;
}

static void sel_stamp(void)
{
	Selection *s = &A.sel;
	sel_normalize();
	img_blit(&A.img, &s->buf, s->mask, s->x, s->y, A.transparent, A.bg);
	A.dirty = 1;
}

static void sel_commit(void)
{
	if (!A.sel.active)
		return;
	if (A.sel.lifted)
		sel_stamp();
	sel_free();
}

/* Takes over mask. Out of memory, it makes no selection. */
static void sel_create(int x, int y, int w, int h, uint8_t *mask)
{
	sel_free();
	Image buf = img_crop(&A.img, x, y, w, h, A.bg);
	if (!buf.px) {
		free(mask);
		no_memory();
		return;
	}
	A.sel.active = 1;
	A.sel.x = x;
	A.sel.y = y;
	A.sel.w = w;
	A.sel.h = h;
	A.sel.buf = buf;
	A.sel.mask = mask;
}

static void sel_from_image(Image im, int x, int y)
{
	sel_free();
	A.sel.active = 1;
	A.sel.lifted = 1;
	A.sel.x = x;
	A.sel.y = y;
	A.sel.w = im.w;
	A.sel.h = im.h;
	A.sel.buf = im;
}

/* Copy of the selection with unselected pixels set to the background;
 * px NULL, the user told, if out of memory. */
static Image sel_image(void)
{
	sel_normalize();
	Image im = img_dup(&A.sel.buf);
	if (!im.px)
		no_memory();
	if (im.px && A.sel.mask)
		for (size_t i = 0; i < (size_t)im.w * im.h; i++)
			if (!A.sel.mask[i])
				im.px[i] = A.bg;
	return im;
}

static void sel_handle_pos(int i, int *hx, int *hy)
{
	int ox, oy;
	origin(&ox, &oy);
	int x0 = ox + A.sel.x * A.zoom - 1, y0 = oy + A.sel.y * A.zoom - 1;
	int x1 = ox + (A.sel.x + A.sel.w) * A.zoom, y1 = oy + (A.sel.y + A.sel.h) * A.zoom;
	int xs[3] = { x0 - 1, (x0 + x1) / 2, x1 + 1 }, ys[3] = { y0 - 1, (y0 + y1) / 2, y1 + 1 };
	static const int hxi[8] = { 0, 1, 2, 2, 2, 1, 0, 0 }, hyi[8] = { 0, 0, 0, 1, 2, 2, 2, 1 };
	*hx = xs[hxi[i]];
	*hy = ys[hyi[i]];
}

static int sel_handle_at(int sx, int sy)
{
	if (!A.sel.active)
		return -1;
	for (int i = 0; i < 8; i++) {
		int hx, hy;
		sel_handle_pos(i, &hx, &hy);
		if (abs(sx - hx) <= 2 && abs(sy - hy) <= 2)
			return i;
	}
	return -1;
}

static int sel_contains(int ix, int iy)
{
	return A.sel.active && ix >= A.sel.x && iy >= A.sel.y && ix < A.sel.x + A.sel.w &&
	       iy < A.sel.y + A.sel.h;
}

/* ---- text tool ---- */

static void load_text_font(void)
{
	if (A.tfont)
		XFreeFont(X.dpy, A.tfont);
	A.tfont = NULL;
	int pt = atoi(font_sizes[A.fsize]);
	int px = (pt * 96 + 36) / 72;
	const char *fam = font_families[A.families[A.family]].xname;
	const char *weights[2] = { A.fbold ? "bold" : "medium", A.fbold ? "demibold" : "regular" };
	const char *slants[2] = { A.fitalic ? "i" : "r", A.fitalic ? "o" : "r" };
	char pat[256];
	for (int w = 0; w < 2 && !A.tfont; w++) {
		for (int s = 0; s < 2 && !A.tfont; s++) {
			snprintf(pat, sizeof pat, "-*-%s-%s-%s-normal--%d-*-*-*-*-*-iso8859-1", fam,
			         weights[w], slants[s], px);
			A.tfont = XLoadQueryFont(X.dpy, pat);
		}
	}
	if (!A.tfont) {
		snprintf(pat, sizeof pat, "-*-%s-*-*-*--%d-*-*-*-*-*-iso8859-1", fam, px);
		A.tfont = XLoadQueryFont(X.dpy, pat);
	}
	if (!A.tfont)
		A.tfont = XLoadQueryFont(X.dpy, "fixed");
	if (!A.tfont) {
		fprintf(stderr, "mspaint: no usable font for the text tool\n");
		exit(1);
	}
}

static void find_families(void)
{
	A.nfam = 0;
	for (int i = 0; i < NFAMILIES; i++) {
		char pat[128];
		int n = 0;
		snprintf(pat, sizeof pat, "-*-%s-*-*-normal--*-*-*-*-*-*-iso8859-1", font_families[i].xname);
		char **l = XListFonts(X.dpy, pat, 1, &n);
		if (l)
			XFreeFontNames(l);
		if (n > 0)
			A.families[A.nfam++] = i;
	}
	if (!A.nfam)
		A.families[A.nfam++] = 0;
	A.family = 0;
	A.fsize = 9; /* 22 pt */
}

static int text_line_h(void)
{
	return A.tfont->ascent + A.tfont->descent;
}

/* Breaks the text into lines in A.text.lines and returns their number.
 * If the array cannot grow, the lines past its end are left out. */
static int text_layout(void)
{
	int n = 0;
	A.text.cut = 0;
	size_t i = 0, len = A.text.len;
	const char *s = A.text.s;
	for (;;) {
		size_t start = i, brk = 0;
		int have_brk = 0;
		while (i < len && s[i] != '\n') {
			if (i > start && XTextWidth(A.tfont, s + start, (int)(i - start + 1)) > A.text.w - 2)
				break;
			if (s[i] == ' ') {
				brk = i + 1;
				have_brk = 1;
			}
			i++;
		}
		/* Spaces where the line is full stay at its end, out of sight,
		 * rather than starting the next line. */
		if (i < len && s[i] == ' ') {
			while (i < len && s[i] == ' ')
				i++;
		} else if (i < len && s[i] != '\n' && have_brk) {
			i = brk;
		}
		if (n == A.text.caplines) {
			int cap = A.text.caplines ? 2 * A.text.caplines : 64;
			TextLine *g = xrealloc(A.text.lines, cap * sizeof *g);
			if (g) {
				A.text.lines = g;
				A.text.caplines = cap;
			}
		}
		if (n < A.text.caplines) {
			A.text.lines[n].start = start;
			A.text.lines[n].len = i - start;
			n++;
		} else {
			A.text.cut = 1;
		}
		if (i < len && s[i] == '\n') {
			i++;
			continue;
		}
		if (i >= len)
			break;
	}
	return n;
}

static void text_render(void)
{
	memcpy(A.img.px, A.text.base.px, (size_t)A.img.w * A.img.h * sizeof *A.img.px);
	int n = text_layout(), lh = text_line_h();
	const TextLine *L = A.text.lines;
	long long need = (long long)n * lh + 2;
	if (need > A.img.h - A.text.y)
		need = A.img.h - A.text.y;
	if (A.text.h < need)
		A.text.h = (int)need;
	int w = A.text.w, h = A.text.h;
	if (!A.transparent)
		draw_fill_rect(&A.img, A.text.x, A.text.y, A.text.x + w - 1, A.text.y + h - 1, A.bg);
	if (w <= 0 || h <= 0)
		return;
	Pixmap pm = XCreatePixmap(X.dpy, A.win, w, h, 1);
	GC g1 = XCreateGC(X.dpy, pm, 0, NULL);
	XSetForeground(X.dpy, g1, 0);
	XFillRectangle(X.dpy, pm, g1, 0, 0, w, h);
	XSetForeground(X.dpy, g1, 1);
	XSetFont(X.dpy, g1, A.tfont->fid);
	/* Lines below the box are clipped; stop there, before their
	 * coordinates outgrow X's 16 bits. */
	for (int k = 0; k < n && k * lh < h; k++) {
		int y = 1 + k * lh + A.tfont->ascent;
		XDrawString(X.dpy, pm, g1, 1, y, A.text.s + L[k].start, (int)L[k].len);
		if (A.funder) {
			int tw = XTextWidth(A.tfont, A.text.s + L[k].start, (int)L[k].len);
			int th = A.tfont->ascent / 12 + 1;
			XFillRectangle(X.dpy, pm, g1, 1, y + 1 + A.tfont->descent / 4, tw, th);
		}
	}
	XImage *xi = XGetImage(X.dpy, pm, 0, 0, w, h, 1, XYPixmap);
	if (xi) {
		for (int y = 0; y < h; y++)
			for (int x = 0; x < w; x++)
				if (XGetPixel(xi, x, y))
					img_put(&A.img, A.text.x + x, A.text.y + y, A.fg);
		XDestroyImage(xi);
	}
	XFreeGC(X.dpy, g1);
	XFreePixmap(X.dpy, pm);
}

static void text_begin(int x, int y, int w, int h)
{
	if (!A.text.s) {
		A.text.s = xmalloc(256);
		if (!A.text.s) {
			no_memory();
			return;
		}
		A.text.cap = 256;
	}
	if (!push_undo())
		return;
	A.text.base = img_dup(&A.img);
	if (!A.text.base.px) {
		drop_undo();
		no_memory();
		return;
	}
	A.text.active = 1;
	A.text.x = x;
	A.text.y = y;
	A.text.w = w;
	A.text.h = h;
	A.text.len = A.text.caret = 0;
	A.text.s[0] = 0;
	layout();
	text_render();
}

static void text_end(void)
{
	if (!A.text.active)
		return;
	A.text.active = 0;
	if (A.text.len == 0)
		drop_undo();
	img_free(&A.text.base);
	layout();
}

static void text_insert(const char *s, size_t n)
{
	if (A.text.len + n + 1 > A.text.cap) {
		size_t cap = A.text.cap;
		while (A.text.len + n + 1 > cap)
			cap *= 2;
		char *g = xrealloc(A.text.s, cap);
		if (!g) {
			no_memory();
			return;
		}
		A.text.s = g;
		A.text.cap = cap;
	}
	memmove(A.text.s + A.text.caret + n, A.text.s + A.text.caret, A.text.len - A.text.caret + 1);
	memcpy(A.text.s + A.text.caret, s, n);
	A.text.len += n;
	A.text.caret += n;
	text_layout();
	if (A.text.cut) {
		/* no memory to lay the text out: the keystroke is refused */
		A.text.caret -= n;
		A.text.len -= n;
		memmove(A.text.s + A.text.caret, A.text.s + A.text.caret + n, A.text.len - A.text.caret + 1);
		no_memory();
	}
	text_render();
}

static void text_caret_pos(int *cx, int *cy)
{
	int n = text_layout(), k = 0;
	const TextLine *L = A.text.lines;
	if (!n) {
		*cx = A.text.x + 1;
		*cy = A.text.y + 1;
		return;
	}
	for (int i = 0; i < n; i++)
		if (L[i].start <= A.text.caret)
			k = i;
	*cx = A.text.x + 1 + XTextWidth(A.tfont, A.text.s + L[k].start, (int)(A.text.caret - L[k].start));
	*cy = A.text.y + 1 + k * text_line_h();
}

/* Moves the caret to the line above (dir < 0) or below, to the place
 * nearest its present x. A line that wraps ends before its last
 * character, as a caret after it shows at the start of the next line. */
static void text_caret_line(int dir)
{
	int n = text_layout(), k = 0;
	const TextLine *L = A.text.lines;
	for (int i = 0; i < n; i++)
		if (L[i].start <= A.text.caret)
			k = i;
	int t = k + dir;
	if (t < 0 || t >= n)
		return;
	int x = XTextWidth(A.tfont, A.text.s + L[k].start, (int)(A.text.caret - L[k].start));
	size_t end = L[t].start + L[t].len;
	if (t + 1 < n && L[t + 1].start == end && end > L[t].start)
		end--;
	size_t best = L[t].start;
	int bestd = x;
	for (size_t p = L[t].start + 1; p <= end; p++) {
		int d = abs(XTextWidth(A.tfont, A.text.s + L[t].start, (int)(p - L[t].start)) - x);
		if (d < bestd) {
			bestd = d;
			best = p;
		}
	}
	A.text.caret = best;
}

static void text_key(KeySym ks, const char *txt, int n)
{
	switch (ks) {
	case XK_BackSpace:
		if (A.text.caret > 0) {
			memmove(A.text.s + A.text.caret - 1, A.text.s + A.text.caret, A.text.len - A.text.caret + 1);
			A.text.caret--;
			A.text.len--;
			text_render();
		}
		return;
	case XK_Delete:
		if (A.text.caret < A.text.len) {
			memmove(A.text.s + A.text.caret, A.text.s + A.text.caret + 1, A.text.len - A.text.caret);
			A.text.len--;
			text_render();
		}
		return;
	case XK_Left:
		if (A.text.caret > 0)
			A.text.caret--;
		return;
	case XK_Right:
		if (A.text.caret < A.text.len)
			A.text.caret++;
		return;
	case XK_Up:
	case XK_Down:
		text_caret_line(ks == XK_Up ? -1 : 1);
		return;
	case XK_Home:
		while (A.text.caret > 0 && A.text.s[A.text.caret - 1] != '\n')
			A.text.caret--;
		return;
	case XK_End:
		while (A.text.caret < A.text.len && A.text.s[A.text.caret] != '\n')
			A.text.caret++;
		return;
	case XK_Return:
	case XK_KP_Enter:
		text_insert("\n", 1);
		return;
	case XK_Escape:
		text_end();
		return;
	}
	if (n == 1 && (unsigned char)txt[0] >= 32 && txt[0] != 127)
		text_insert(txt, 1);
}

/* ---- polygon and curve ---- */

/* Returns 0 if out of memory. */
static int poly_add(int x, int y)
{
	if (A.npoly == A.cappoly) {
		int cap = A.cappoly ? A.cappoly * 2 : 64;
		int *g = xrealloc(A.poly, (size_t)cap * 2 * sizeof *A.poly);
		if (!g)
			return 0;
		A.poly = g;
		A.cappoly = cap;
	}
	A.poly[2 * A.npoly] = x;
	A.poly[2 * A.npoly + 1] = y;
	A.npoly++;
	return 1;
}

static void poly_preview(void)
{
	restore_base();
	draw_polyline(&A.img, A.poly, A.npoly, A.linew, A.poly_line);
}

/* Returns 0 if there was no memory to fill the polygon; it is then
 * dropped, the user told. */
static int poly_finish(void)
{
	if (!A.poly_active)
		return 1;
	A.poly_active = 0;
	restore_base();
	int ok = A.npoly < 2 ||
	         draw_polygon(&A.img, A.poly, A.npoly, A.linew, A.fillmode, A.poly_line, A.poly_fill);
	A.npoly = 0;
	if (!ok) {
		drop_undo();
		no_memory();
	}
	return ok;
}

static void curve_preview(void)
{
	restore_base();
	draw_bezier(&A.img, A.curve, A.linew, A.curve_color);
}

/* Finishes whatever multi-step drawing is in progress. */
static void commit_all(void)
{
	if (A.drag == DRAG_TOOL || A.drag == DRAG_MARQUEE || A.drag == DRAG_TEXTBOX)
		A.drag = DRAG_NONE;
	sel_commit();
	text_end();
	poly_finish();
	A.curve_stage = 0;
}

static void set_tool(int t)
{
	if (t == A.tool)
		return;
	commit_all();
	if (t == T_PICK)
		A.prev_tool = A.tool;
	A.tool = t;
	layout();
}

/* ---- drawing the window ---- */

static void draw_menubar(void)
{
	Rect r = A.menubar_r;
	ui_fill(A.back, A.gc, r.x, r.y, r.w, r.h, C_FACE);
	int x = MENU_X;
	for (int i = 0; i < NMENUS; i++) {
		int w = ui_label_width(X.font, menubar[i].label) + 12;
		int open = A.npop && A.menu_top == i;
		if (open)
			ui_thin_sunken(A.back, A.gc, x, 1, w, MENU_H - 2);
		else if (!A.npop && A.menu_hot == i)
			ui_thin_raised(A.back, A.gc, x, 1, w, MENU_H - 2);
		ui_label(A.back, A.gc, X.font, x + 6 + open, (MENU_H - ui_font_height()) / 2 + open,
		         menubar[i].label, C_DARK, 1);
		x += w;
	}
}

static int menubar_at(int x, int y, int *ix)
{
	if (y < 0 || y >= MENU_H)
		return -1;
	int px = MENU_X;
	for (int i = 0; i < NMENUS; i++) {
		int w = ui_label_width(X.font, menubar[i].label) + 12;
		if (x >= px && x < px + w) {
			if (ix)
				*ix = px;
			return i;
		}
		px += w;
	}
	return -1;
}

static void draw_combo(Rect r, const char *text)
{
	ui_fill(A.back, A.gc, r.x, r.y, r.w, r.h, 0xFFFFFF);
	ui_sunken(A.back, A.gc, r.x, r.y, r.w, r.h);
	ui_text(A.back, A.gc, X.font, r.x + 4, r.y + (r.h - ui_font_height()) / 2, text, C_DARK);
	int bx = r.x + r.w - 18, by = r.y + 2;
	ui_fill(A.back, A.gc, bx, by, 16, r.h - 4, C_FACE);
	ui_raised(A.back, A.gc, bx, by, 16, r.h - 4);
	ui_arrow(A.back, A.gc, bx + 7, by + (r.h - 4) / 2, 1, C_DARK);
}

/* 0 family, 1 size, 2-4 bold/italic/underline, 5 title bar, 6 close box */
static Rect textbar_item(int i)
{
	Rect r = A.textbar;
	int y = r.y + 22;
	switch (i) {
	case 0: return (Rect){ r.x + 6, y, 190, 21 };
	case 1: return (Rect){ r.x + 202, y, 50, 21 };
	case 5: return (Rect){ r.x + 3, r.y + 3, r.w - 6, 16 };
	case 6: return (Rect){ r.x + r.w - 21, r.y + 5, 16, 12 };
	default: return (Rect){ r.x + 262 + (i - 2) * 26, y - 1, 24, 23 };
	}
}

static void draw_textbar(void)
{
	Rect r = A.textbar;
	if (!r.h)
		return;
	ui_fill(A.back, A.gc, r.x, r.y, r.w, r.h, C_FACE);
	ui_raised(A.back, A.gc, r.x, r.y, r.w, r.h);
	Rect t = textbar_item(5), c = textbar_item(6);
	ui_fill(A.back, A.gc, t.x, t.y, t.w, t.h, C_TITLE);
	ui_text(A.back, A.gc, X.bold, t.x + 4, t.y + (t.h - ui_font_height()) / 2, "Fonts", C_SELFG);
	ui_fill(A.back, A.gc, c.x, c.y, c.w, c.h, C_FACE);
	ui_raised(A.back, A.gc, c.x, c.y, c.w, c.h);
	for (int k = 0; k < 6; k++) {
		ui_hline(A.back, A.gc, c.x + 4 + k, c.x + 5 + k, c.y + 3 + k, C_DARK);
		ui_hline(A.back, A.gc, c.x + 9 - k, c.x + 10 - k, c.y + 3 + k, C_DARK);
	}
	draw_combo(textbar_item(0), font_families[A.families[A.family]].name);
	draw_combo(textbar_item(1), font_sizes[A.fsize]);
	static const char *const lab[3] = { "B", "I", "U" };
	int on[3] = { A.fbold, A.fitalic, A.funder };
	for (int i = 0; i < 3; i++) {
		Rect b = textbar_item(2 + i);
		if (on[i]) {
			ui_dither(A.back, A.gc, b.x, b.y, b.w, b.h, C_FACE, C_HILITE);
			ui_thin_sunken(A.back, A.gc, b.x, b.y, b.w, b.h);
		} else {
			ui_fill(A.back, A.gc, b.x, b.y, b.w, b.h, C_FACE);
			ui_thin_raised(A.back, A.gc, b.x, b.y, b.w, b.h);
		}
		int tx = b.x + (b.w - ui_text_width(X.bold, lab[i])) / 2 + on[i];
		int ty = b.y + (b.h - ui_font_height()) / 2 + on[i];
		ui_text(A.back, A.gc, X.bold, tx, ty, lab[i], C_DARK);
		if (i == 2)
			ui_hline(A.back, A.gc, tx, tx + ui_text_width(X.bold, "U") - 1, ty + X.bold->ascent + 1, C_DARK);
		if (i == 1) {
			/* slant the I by redrawing it shifted at the top */
			ui_fill(A.back, A.gc, tx - 1, ty, ui_text_width(X.bold, "I") + 3, ui_font_height(),
			        on[i] ? C_LIGHT : C_FACE);
			for (int k = 0; k < X.bold->ascent; k++) {
				int sx = tx + (X.bold->ascent - k) / 4;
				ui_hline(A.back, A.gc, sx, sx + 1, ty + k + 1, C_DARK);
			}
		}
	}
}

static Rect tool_button(int t)
{
	return (Rect){ A.toolbox.x + 3 + (t % 2) * 25, A.toolbox.y + 3 + (t / 2) * 25, 25, 25 };
}

/* Option slots of the options box for the current tool; returns their count. */
static int option_rects(Rect *r)
{
	Rect o = A.optbox;
	int x = o.x + 2, y = o.y + 2, w = o.w - 4, h = o.h - 4;
	switch (A.tool) {
	case T_FREESEL:
	case T_SELECT:
	case T_TEXT:
		r[0] = (Rect){ x + 2, y + 2, w - 4, h / 2 - 3 };
		r[1] = (Rect){ x + 2, y + h / 2 + 1, w - 4, h / 2 - 3 };
		return 2;
	case T_ERASER:
		for (int i = 0; i < 4; i++)
			r[i] = (Rect){ x + 8, y + 3 + i * 15, w - 16, 14 };
		return 4;
	case T_MAGNIFY:
		for (int i = 0; i < 4; i++)
			r[i] = (Rect){ x + 2, y + 2 + i * 15, w - 4, 14 };
		return 4;
	case T_BRUSH:
		for (int i = 0; i < NBRUSH; i++)
			r[i] = (Rect){ x + 1 + (i % 3) * 12, y + 2 + (i / 3) * 15, 12, 14 };
		return NBRUSH;
	case T_AIRBRUSH:
		r[0] = (Rect){ x + 1, y + 2, 15, 22 };
		r[1] = (Rect){ x + 16, y + 2, 20, 22 };
		r[2] = (Rect){ x + 4, y + 28, 30, 30 };
		return 3;
	case T_LINE:
	case T_CURVE:
		for (int i = 0; i < 5; i++)
			r[i] = (Rect){ x + 2, y + 2 + i * 12, w - 4, 11 };
		return 5;
	case T_RECT:
	case T_POLYGON:
	case T_ELLIPSE:
	case T_RRECT:
		for (int i = 0; i < 3; i++)
			r[i] = (Rect){ x + 2, y + 2 + i * 20, w - 4, 19 };
		return 3;
	}
	return 0;
}

static int option_selected(void)
{
	switch (A.tool) {
	case T_FREESEL:
	case T_SELECT:
	case T_TEXT: return A.transparent;
	case T_ERASER: return A.eraser;
	case T_MAGNIFY:
		for (int i = 0; i < 4; i++)
			if (mag_levels[i] == A.zoom)
				return i;
		return -1;
	case T_BRUSH: return A.brush;
	case T_AIRBRUSH: return A.airbrush;
	case T_LINE:
	case T_CURVE: return A.linew - 1;
	case T_RECT:
	case T_POLYGON:
	case T_ELLIPSE:
	case T_RRECT: return A.fillmode;
	}
	return -1;
}

static const char *const opaque_art[16] = {
	"..rrrr..............",
	".rrrrrr.............",
	"rrrrrrrr............",
	"rrrrkkkkkkkkkkkkkk..",
	"rrrrkwwwwwwwwwwwwk..",
	".rrrkwwwbbbbbbwwwk..",
	"..rrkwwwbbbbbbwwwk..",
	"....kwwwbbbbbbwwwk..",
	"....kwwwbbbbbbwwwk..",
	"....kwwwbbbbbbwwwk..",
	"....kwwwwwwwwwwwwk..",
	"....kkkkkkkkkkkkkk..",
};

static const char *const transparent_art[16] = {
	"..rrrr..............",
	".rrrrrr.............",
	"rrrrrrrr............",
	"rrrrkkkkkkkkkkkkkk..",
	"rrrrrrrr.........k..",
	".rrrrrr.bbbbbb...k..",
	"..rrrr..bbbbbb...k..",
	"....k...bbbbbb...k..",
	"....k...bbbbbb...k..",
	"....k...bbbbbb...k..",
	"....k............k..",
	"....kkkkkkkkkkkkkk..",
};

static void put_small(Rect r, int which, uint32_t ink, uint32_t paper)
{
	Image im = img_new(r.w, r.h, paper);
	if (!im.px)
		return;
	draw_brush(&im, r.w / 2, r.h / 2, which, ink);
	ui_put_rgb(A.back, A.gc, im.px, im.w, im.h, r.x, r.y);
	img_free(&im);
}

static void draw_optbox(void)
{
	Rect o = A.optbox;
	ui_fill(A.back, A.gc, o.x, o.y, o.w, o.h, C_FACE);
	ui_thin_sunken(A.back, A.gc, o.x, o.y, o.w, o.h);
	Rect r[NBRUSH];
	int n = option_rects(r), sel = option_selected();
	for (int i = 0; i < n; i++) {
		int on = i == sel;
		uint32_t ink = on ? C_HILITE : C_DARK, paper = on ? C_SELBG : C_FACE;
		if (on && A.tool != T_FREESEL && A.tool != T_SELECT && A.tool != T_TEXT &&
		    A.tool != T_RECT && A.tool != T_ELLIPSE && A.tool != T_POLYGON && A.tool != T_RRECT)
			ui_fill(A.back, A.gc, r[i].x, r[i].y, r[i].w, r[i].h, paper);
		switch (A.tool) {
		case T_FREESEL:
		case T_SELECT:
		case T_TEXT:
			if (on)
				ui_fill(A.back, A.gc, r[i].x, r[i].y, r[i].w, r[i].h, C_SELBG);
			ui_icon(A.back, A.gc, r[i].x + (r[i].w - 18) / 2, r[i].y + (r[i].h - 12) / 2,
			        i ? transparent_art : opaque_art);
			break;
		case T_ERASER: {
			int s = eraser_sizes[i];
			ui_fill(A.back, A.gc, r[i].x + (r[i].w - s) / 2, r[i].y + (r[i].h - s) / 2, s, s, ink);
			break;
		}
		case T_MAGNIFY: {
			char t[8];
			snprintf(t, sizeof t, "%dx", mag_levels[i]);
			ui_text(A.back, A.gc, X.font, r[i].x + (r[i].w - ui_text_width(X.font, t)) / 2,
			        r[i].y + (r[i].h - ui_font_height()) / 2, t, ink);
			break;
		}
		case T_BRUSH:
			put_small(r[i], i, ink, paper);
			break;
		case T_AIRBRUSH: {
			unsigned seed = 7 + i;
			int rad = airbrush_radius[i], cx = r[i].x + r[i].w / 2, cy = r[i].y + r[i].h / 2;
			for (int k = 0; k < rad * 4; k++) {
				seed = seed * 1103515245u + 12345u;
				int dx = (int)(seed >> 16) % (2 * rad + 1) - rad;
				seed = seed * 1103515245u + 12345u;
				int dy = (int)(seed >> 16) % (2 * rad + 1) - rad;
				if (dx * dx + dy * dy <= rad * rad)
					ui_point(A.back, A.gc, cx + dx, cy + dy, ink);
			}
			break;
		}
		case T_LINE:
		case T_CURVE:
			ui_fill(A.back, A.gc, r[i].x + 4, r[i].y + (r[i].h - (i + 1)) / 2, r[i].w - 8, i + 1, ink);
			break;
		default: {
			if (on)
				ui_fill(A.back, A.gc, r[i].x, r[i].y, r[i].w, r[i].h, C_SELBG);
			int bx = r[i].x + 4, by = r[i].y + 4, bw = r[i].w - 8, bh = r[i].h - 8;
			if (i == 0) {
				ui_rect(A.back, A.gc, bx, by, bw, bh, ink);
			} else if (i == 1) {
				ui_fill(A.back, A.gc, bx, by, bw, bh, C_SHADOW);
				ui_rect(A.back, A.gc, bx, by, bw, bh, ink);
			} else {
				ui_fill(A.back, A.gc, bx, by, bw, bh, C_SHADOW);
			}
		}
		}
	}
}

static void draw_toolbox(void)
{
	Rect r = A.toolbox;
	if (!r.w)
		return;
	ui_fill(A.back, A.gc, r.x, r.y, r.w, r.h, C_FACE);
	ui_thin_raised(A.back, A.gc, r.x, r.y, r.w, r.h);
	for (int t = 0; t < NTOOLS; t++) {
		Rect b = tool_button(t);
		int on = t == A.tool || A.tool_down == t + 1;
		if (on) {
			ui_dither(A.back, A.gc, b.x, b.y, b.w, b.h, C_FACE, C_HILITE);
			ui_hline(A.back, A.gc, b.x, b.x + b.w - 1, b.y, C_DARK);
			ui_vline(A.back, A.gc, b.x, b.y, b.y + b.h - 1, C_DARK);
			ui_hline(A.back, A.gc, b.x + 1, b.x + b.w - 2, b.y + 1, C_SHADOW);
			ui_vline(A.back, A.gc, b.x + 1, b.y + 1, b.y + b.h - 2, C_SHADOW);
			ui_hline(A.back, A.gc, b.x, b.x + b.w - 1, b.y + b.h - 1, C_HILITE);
			ui_vline(A.back, A.gc, b.x + b.w - 1, b.y, b.y + b.h - 1, C_HILITE);
		} else {
			ui_raised(A.back, A.gc, b.x, b.y, b.w, b.h);
		}
		ui_icon(A.back, A.gc, b.x + 4 + on, b.y + 4 + on, tool_icons[t]);
	}
	draw_optbox();
}

static Rect swatch_rect(int i)
{
	return (Rect){ A.colorbox.x + 32 + (i % 14) * 16, A.colorbox.y + 6 + (i / 14) * 16, 16, 16 };
}

static void draw_colorbox(void)
{
	Rect r = A.colorbox;
	if (!r.h)
		return;
	ui_fill(A.back, A.gc, r.x, r.y, r.w, r.h, C_FACE);
	ui_thin_raised(A.back, A.gc, r.x, r.y, r.w, r.h);
	int x = r.x + 2, y = r.y + 6;
	ui_dither(A.back, A.gc, x, y, 30, 32, C_FACE, C_HILITE);
	ui_thin_sunken(A.back, A.gc, x, y, 30, 32);
	ui_fill(A.back, A.gc, x + 11, y + 13, 15, 15, A.bg);
	ui_rect(A.back, A.gc, x + 11, y + 13, 15, 15, C_HILITE);
	ui_rect(A.back, A.gc, x + 12, y + 14, 13, 13, C_FACE);
	ui_fill(A.back, A.gc, x + 13, y + 15, 11, 11, A.bg);
	ui_fill(A.back, A.gc, x + 4, y + 5, 15, 15, A.fg);
	ui_rect(A.back, A.gc, x + 4, y + 5, 15, 15, C_HILITE);
	ui_rect(A.back, A.gc, x + 5, y + 6, 13, 13, C_FACE);
	ui_fill(A.back, A.gc, x + 6, y + 7, 11, 11, A.fg);
	for (int i = 0; i < 28; i++) {
		Rect s = swatch_rect(i);
		ui_thin_sunken(A.back, A.gc, s.x, s.y, s.w, s.h);
		ui_rect(A.back, A.gc, s.x + 1, s.y + 1, s.w - 2, s.h - 2, C_DARK);
		ui_fill(A.back, A.gc, s.x + 2, s.y + 2, s.w - 4, s.h - 4, A.pal[i]);
	}
}

static void draw_status(void)
{
	Rect r = A.status;
	if (!r.h)
		return;
	ui_fill(A.back, A.gc, r.x, r.y, r.w, r.h, C_FACE);
	int pw = 110, zw = 48;
	int p3 = r.w - 18 - zw, p2 = p3 - 2 - pw, p1 = p2 - 2 - pw;
	ui_thin_sunken(A.back, A.gc, 2, r.y + 2, p1 - 4, r.h - 3);
	ui_thin_sunken(A.back, A.gc, p1, r.y + 2, pw, r.h - 3);
	ui_thin_sunken(A.back, A.gc, p2, r.y + 2, pw, r.h - 3);
	ui_thin_sunken(A.back, A.gc, p3, r.y + 2, zw, r.h - 3);
	int ty = r.y + (r.h - ui_font_height()) / 2 + 1;
	const char *msg = A.status_text ? A.status_text : "For Help, click Help Topics on the Help Menu.";
	XRectangle clip = { 4, (short)r.y, (unsigned short)(p1 > 10 ? p1 - 8 : 1), STATUS_H };
	XSetClipRectangles(X.dpy, A.gc, 0, 0, &clip, 1, Unsorted);
	ui_text(A.back, A.gc, X.font, 6, ty, msg, C_DARK);
	XSetClipMask(X.dpy, A.gc, None);
	char buf[64] = "";
	if (A.hover && A.hix >= 0 && A.hiy >= 0 && A.hix < A.img.w && A.hiy < A.img.h)
		snprintf(buf, sizeof buf, "%d,%d", A.hix, A.hiy);
	ui_text(A.back, A.gc, X.font, p1 + 6, ty, buf, C_DARK);
	buf[0] = 0;
	if (A.drag == DRAG_TOOL && (A.tool == T_RECT || A.tool == T_ELLIPSE || A.tool == T_RRECT || A.tool == T_LINE))
		snprintf(buf, sizeof buf, "%dx%d", abs(A.px - A.ax) + 1, abs(A.py - A.ay) + 1);
	else if (A.drag == DRAG_MARQUEE)
		snprintf(buf, sizeof buf, "%dx%d", abs(A.px - A.ax), abs(A.py - A.ay));
	else if (A.drag == DRAG_CANVAS)
		snprintf(buf, sizeof buf, "%dx%d", A.canvas_w, A.canvas_h);
	else if (A.sel.active)
		snprintf(buf, sizeof buf, "%dx%d", A.sel.w, A.sel.h);
	ui_text(A.back, A.gc, X.font, p2 + 6, ty, buf, C_DARK);
	snprintf(buf, sizeof buf, "%d%%", A.zoom * 100);
	ui_text(A.back, A.gc, X.font, p3 + zw - 6 - ui_text_width(X.font, buf), ty, buf, C_DARK);
	int gx = r.w - 2, gy = r.y + r.h - 2;
	for (int k = 0; k < 3; k++) {
		int o = 3 + k * 4;
		ui_line(A.back, A.gc, gx - o, gy, gx, gy - o, C_HILITE);
		ui_line(A.back, A.gc, gx - o + 1, gy, gx, gy - o + 1, C_SHADOW);
		ui_line(A.back, A.gc, gx - o + 2, gy, gx, gy - o + 2, C_SHADOW);
	}
}

/* Fills row y of the view with what it shows. */
static void canvas_row(int y, uint32_t *row)
{
	Rect v = A.view;
	int ox, oy, z = A.zoom;
	origin(&ox, &oy);
	int sw = A.img.w * z, sh = A.img.h * z;
	int grid = A.show_grid && z >= 4;
	Selection *s = &A.sel;
	int comp = s->active && s->lifted && s->w > 0 && s->h > 0;
	int sy = v.y + y - oy;
	if (sy < 0 || sy >= sh) {
		for (int x = 0; x < v.w; x++)
			row[x] = C_WORKSPACE;
		return;
	}
	int iy = sy / z;
	const uint32_t *src = A.img.px + (size_t)iy * A.img.w;
	int srow = comp && iy >= s->y && iy < s->y + s->h;
	int bv = srow ? (int)((long long)(iy - s->y) * s->buf.h / s->h) : 0;
	int gy = grid && sy % z == 0;
	int sx0 = v.x - ox;
	int xs = sx0 < 0 ? -sx0 : 0, xe = sw - sx0;
	if (xe > v.w)
		xe = v.w;
	if (xe < xs)
		xe = xs;
	for (int x = 0; x < xs; x++)
		row[x] = C_WORKSPACE;
	for (int x = xe; x < v.w; x++)
		row[x] = C_WORKSPACE;
	if (xs == xe)
		return;
	int ix = (sx0 + xs) / z, sub = (sx0 + xs) % z;
	if (z == 1 && !srow) {
		memcpy(row + xs, src + ix, (size_t)(xe - xs) * sizeof *row);
		return;
	}
	for (int x = xs; x < xe; x++) {
		uint32_t c = src[ix];
		if (srow && ix >= s->x && ix < s->x + s->w) {
			int bu = (int)((long long)(ix - s->x) * s->buf.w / s->w);
			size_t k = (size_t)bv * s->buf.w + bu;
			if (!s->mask || s->mask[k]) {
				uint32_t sc = s->buf.px[k];
				if (!(A.transparent && sc == A.bg))
					c = sc;
			}
		}
		if (grid && (gy || sub == 0))
			c = C_SHADOW;
		row[x] = c;
		if (++sub == z) {
			sub = 0;
			ix++;
		}
	}
}

static void draw_canvas(void)
{
	Rect v = A.view;
	if (v.w <= 0 || v.h <= 0)
		return;
	size_t need = (size_t)v.w * v.h;
	if (need > A.vbuf_cap) {
		/* Short of memory, the view is drawn in bands of fewer rows. */
		free(A.vbuf);
		A.vbuf = NULL;
		A.vbuf_cap = 0;
		for (size_t n = need; n >= (size_t)v.w && !A.vbuf; n = n / v.w / 2 * v.w) {
			A.vbuf = xmalloc(n * sizeof *A.vbuf);
			if (A.vbuf)
				A.vbuf_cap = n;
		}
		if (!A.vbuf) {
			ui_fill(A.back, A.gc, v.x, v.y, v.w, v.h, C_WORKSPACE);
			return;
		}
	}
	int band = (int)(A.vbuf_cap / v.w < (size_t)v.h ? A.vbuf_cap / v.w : (size_t)v.h);
	for (int y0 = 0; y0 < v.h; y0 += band) {
		int n = v.h - y0 < band ? v.h - y0 : band;
		for (int y = 0; y < n; y++)
			canvas_row(y0 + y, A.vbuf + (size_t)y * v.w);
		ui_put_rgb(A.back, A.gc, A.vbuf, v.w, n, v.x, v.y + y0);
	}
}

static void dash_rect(int x, int y, int w, int h)
{
	if (w <= 0 || h <= 0 || !ui_clip(&x, &y, &w, &h))
		return;
	static const char dashes[2] = { 4, 4 };
	XSetLineAttributes(X.dpy, A.gc, 1, LineDoubleDash, CapButt, JoinMiter);
	XSetDashes(X.dpy, A.gc, 0, dashes, 2);
	XSetForeground(X.dpy, A.gc, pix(C_DARK));
	XSetBackground(X.dpy, A.gc, pix(C_HILITE));
	XDrawRectangle(X.dpy, A.back, A.gc, x, y, w - 1, h - 1);
	XSetLineAttributes(X.dpy, A.gc, 1, LineSolid, CapButt, JoinMiter);
}

static void canvas_handles(int *xs, int *ys)
{
	int ox, oy;
	origin(&ox, &oy);
	int w = A.canvas_w * A.zoom, h = A.canvas_h * A.zoom;
	if (A.drag != DRAG_CANVAS) {
		w = A.img.w * A.zoom;
		h = A.img.h * A.zoom;
	}
	xs[0] = ox + w + 1; ys[0] = oy + h / 2;
	xs[1] = ox + w / 2; ys[1] = oy + h + 1;
	xs[2] = ox + w + 1; ys[2] = oy + h + 1;
}

static void draw_overlays(void)
{
	Rect v = A.view;
	XRectangle clip = { (short)v.x, (short)v.y, (unsigned short)v.w, (unsigned short)v.h };
	XSetClipRectangles(X.dpy, A.gc, 0, 0, &clip, 1, Unsorted);
	int ox, oy, z = A.zoom;
	origin(&ox, &oy);

	int hx[3], hy[3];
	canvas_handles(hx, hy);
	for (int i = 0; i < 3; i++)
		ui_fill(A.back, A.gc, hx[i] - 1, hy[i] - 1, 3, 3, C_SELBG);
	if (A.drag == DRAG_CANVAS)
		dash_rect(ox - 1, oy - 1, A.canvas_w * z + 2, A.canvas_h * z + 2);

	if (A.sel.active) {
		dash_rect(ox + A.sel.x * z - 1, oy + A.sel.y * z - 1, A.sel.w * z + 2, A.sel.h * z + 2);
		for (int i = 0; i < 8; i++) {
			int x, y;
			sel_handle_pos(i, &x, &y);
			ui_fill(A.back, A.gc, x - 1, y - 1, 3, 3, C_SELBG);
		}
	}
	if (A.drag == DRAG_MARQUEE || A.drag == DRAG_TEXTBOX) {
		int x0 = A.ax < A.px ? A.ax : A.px, y0 = A.ay < A.py ? A.ay : A.py;
		dash_rect(ox + x0 * z, oy + y0 * z, abs(A.px - A.ax) * z, abs(A.py - A.ay) * z);
	}
	if (A.drag == DRAG_TOOL && A.tool == T_FREESEL && A.npoly > 1) {
		XSetForeground(X.dpy, A.gc, pix(C_DARK));
		for (int i = 0; i + 1 < A.npoly; i++)
			XDrawLine(X.dpy, A.back, A.gc, ox + A.poly[2 * i] * z + z / 2, oy + A.poly[2 * i + 1] * z + z / 2,
			          ox + A.poly[2 * i + 2] * z + z / 2, oy + A.poly[2 * i + 3] * z + z / 2);
	}
	if (A.text.active) {
		dash_rect(ox + A.text.x * z - 1, oy + A.text.y * z - 1, A.text.w * z + 2, A.text.h * z + 2);
		int cx, cy;
		text_caret_pos(&cx, &cy);
		/* The text is cut off at the picture's edges, and the caret with it. */
		int ch = text_line_h();
		if (ch > A.img.h - cy)
			ch = A.img.h - cy;
		if (cx < A.img.w && ch > 0)
			ui_fill(A.back, A.gc, ox + cx * z, oy + cy * z, z > 1 ? z / 2 : 1, ch * z, C_DARK);
	}
	if (A.hover && A.drag == DRAG_NONE && !A.npop) {
		if (A.tool == T_ERASER) {
			int s = eraser_sizes[A.eraser];
			int x0 = A.hix - s / 2, y0 = A.hiy - s / 2;
			ui_rect(A.back, A.gc, ox + x0 * z, oy + y0 * z, s * z, s * z, C_DARK);
			ui_rect(A.back, A.gc, ox + x0 * z + 1, oy + y0 * z + 1, s * z - 2, s * z - 2, C_HILITE);
		} else if (A.tool == T_MAGNIFY && A.zoom == 1) {
			int w = v.w / 4, h = v.h / 4;
			if (w > A.img.w) w = A.img.w;
			if (h > A.img.h) h = A.img.h;
			int x0 = A.hix - w / 2, y0 = A.hiy - h / 2;
			if (x0 + w > A.img.w) x0 = A.img.w - w;
			if (y0 + h > A.img.h) y0 = A.img.h - h;
			if (x0 < 0) x0 = 0;
			if (y0 < 0) y0 = 0;
			ui_rect(A.back, A.gc, ox + x0, oy + y0, w, h, C_DARK);
		}
	}
	XSetClipMask(X.dpy, A.gc, None);
}

static void draw_workspace(void)
{
	Rect w = A.work;
	if (w.w <= 0 || w.h <= 0)
		return;
	ui_sunken(A.back, A.gc, w.x, w.y, w.w, w.h);
	draw_canvas();
	draw_overlays();
	if (A.has_hsb)
		ui_scrollbar(A.back, A.gc, A.hsb, 0, A.scrollx, A.view.w,
		             A.img.w * A.zoom + 2 * MARGIN + 4, 0);
	if (A.has_vsb)
		ui_scrollbar(A.back, A.gc, A.vsb, 1, A.scrolly, A.view.h,
		             A.img.h * A.zoom + 2 * MARGIN + 4, 0);
	if (A.has_hsb && A.has_vsb)
		ui_fill(A.back, A.gc, A.vsb.x, A.hsb.y, 16, 16, C_FACE);
}

static int item_h(const MenuItem *it)
{
	return it->label ? 17 : 9;
}

static void popup_size(const Menu *m, int *w, int *h)
{
	int lw = 0, aw = 0;
	*h = 6;
	for (int i = 0; i < m->n; i++) {
		const MenuItem *it = &m->items[i];
		*h += item_h(it);
		if (!it->label)
			continue;
		int a = ui_label_width(X.font, it->label), b = it->accel ? ui_text_width(X.font, it->accel) : 0;
		if (a > lw) lw = a;
		if (b > aw) aw = b;
	}
	*w = 3 + 18 + lw + (aw ? 24 + aw : 0) + 22 + 3;
}

static int cmd_checked(int cmd)
{
	switch (cmd) {
	case CMD_VTOOLS: return A.show_tools;
	case CMD_VCOLORS: return A.show_colors;
	case CMD_VSTATUS: return A.show_status;
	case CMD_VTEXT: return A.show_text;
	case CMD_GRID: return A.show_grid;
	case CMD_OPAQUE: return !A.transparent;
	}
	if (cmd >= CMD_FONT0 && cmd < CMD_FONT0 + NFAMILIES)
		return cmd - CMD_FONT0 == A.family;
	if (cmd >= CMD_SIZE0 && cmd < CMD_SIZE0 + NSIZES)
		return cmd - CMD_SIZE0 == A.fsize;
	return 0;
}

static int cmd_enabled(int cmd)
{
	switch (cmd) {
	case CMD_UNDO: return A.nundo > 0 || A.text.active || A.sel.lifted;
	case CMD_REDO: return A.nredo > 0;
	case CMD_CUT:
	case CMD_COPY:
	case CMD_CLEARSEL:
	case CMD_COPYTO: return A.sel.active;
	/* Our own copy counts only while we own the CLIPBOARD (clip_fetch). */
	case CMD_PASTE: return XGetSelectionOwner(X.dpy, X.clipboard) != None;
	case CMD_GRID: return A.zoom >= 4;
	case CMD_ZIN: return A.zoom < zoom_levels[NZOOM - 1];
	case CMD_ZOUT: return A.zoom > zoom_levels[0];
	}
	return 1;
}

static void draw_popup(int level)
{
	const Menu *m = A.pop[level].m;
	int x = A.pop[level].x, y = A.pop[level].y, w = A.pop[level].w, h = A.pop[level].h;
	ui_fill(A.back, A.gc, x, y, w, h, C_FACE);
	ui_raised(A.back, A.gc, x, y, w, h);
	int iy = y + 3;
	int accel_x = x + w - 22;
	for (int i = 0; i < m->n; i++) {
		const MenuItem *it = &m->items[i];
		int ih = item_h(it);
		if (!it->label) {
			ui_hline(A.back, A.gc, x + 1, x + w - 2, iy + 3, C_SHADOW);
			ui_hline(A.back, A.gc, x + 1, x + w - 2, iy + 4, C_HILITE);
			iy += ih;
			continue;
		}
		int hot = i == A.pop[level].hot, en = it->sub || cmd_enabled(it->cmd);
		uint32_t fg = hot ? C_SELFG : C_DARK;
		if (hot)
			ui_fill(A.back, A.gc, x + 3, iy, w - 6, ih, C_SELBG);
		int ty = iy + (ih - ui_font_height()) / 2;
		if (!en && !hot) {
			ui_label_disabled(A.back, A.gc, X.font, x + 21, ty, it->label);
			if (it->accel && *it->accel) {
				ui_text(A.back, A.gc, X.font, accel_x - ui_text_width(X.font, it->accel) + 1, ty + 1, it->accel, C_HILITE);
				ui_text(A.back, A.gc, X.font, accel_x - ui_text_width(X.font, it->accel), ty, it->accel, C_SHADOW);
			}
		} else {
			if (!en)
				fg = C_SHADOW;
			ui_label(A.back, A.gc, X.font, x + 21, ty, it->label, fg, 1);
			if (it->accel && *it->accel)
				ui_text(A.back, A.gc, X.font, accel_x - ui_text_width(X.font, it->accel), ty, it->accel, fg);
		}
		if (cmd_checked(it->cmd))
			ui_check(A.back, A.gc, x + 8, iy + 3, fg);
		if (it->sub)
			ui_arrow(A.back, A.gc, x + w - 10, iy + ih / 2, 3, fg);
		iy += ih;
	}
}

static void draw_viewbmp(void)
{
	ui_fill(A.back, A.gc, 0, 0, A.ww, A.wh, 0x000000);
	int w = A.img.w < A.ww ? A.img.w : A.ww, h = A.img.h < A.wh ? A.img.h : A.wh;
	Image c = img_crop(&A.img, 0, 0, w, h, 0);
	if (c.px)
		ui_put_rgb(A.back, A.gc, c.px, w, h, (A.ww - w) / 2, (A.wh - h) / 2);
	else /* short of memory, row by row from the picture itself */
		for (int y = 0; y < h; y++)
			ui_put_rgb(A.back, A.gc, A.img.px + (size_t)y * A.img.w, w, 1, (A.ww - w) / 2,
			           (A.wh - h) / 2 + y);
	img_free(&c);
}

static void draw_tooltip(const char *text)
{
	int w = ui_text_width(X.font, text) + 8, h = ui_font_height() + 4;
	int x = A.mx, y = A.my + 20;
	if (x + w > A.ww)
		x = A.ww - w;
	ui_fill(A.back, A.gc, x, y, w, h, 0xFFFFE1);
	ui_rect(A.back, A.gc, x, y, w, h, C_DARK);
	ui_text(A.back, A.gc, X.font, x + 4, y + 2, text, C_DARK);
}

static void redraw(void)
{
	if (!A.back)
		return;
	if (A.viewbmp) {
		draw_viewbmp();
	} else {
		ui_fill(A.back, A.gc, 0, 0, A.ww, A.wh, C_FACE);
		draw_menubar();
		draw_toolbox();
		draw_colorbox();
		draw_workspace();
		draw_status();
		draw_textbar();
		for (int i = 0; i < A.npop; i++)
			draw_popup(i);
		if (A.tip_tool && !A.npop && A.drag == DRAG_NONE) {
			char tip[64];
			snprintf(tip, sizeof tip, "%s (%s)", tool_names[A.tip_tool - 1],
			         tool_keys[A.tip_tool - 1].label);
			draw_tooltip(tip);
		}
	}
	XCopyArea(X.dpy, A.back, A.win, A.gc, 0, 0, A.ww, A.wh, 0, 0);
	XFlush(X.dpy);
}

/* Repaints the parts that change while drawing on the canvas. */
static void redraw_canvas(void)
{
	if (!A.back || A.viewbmp) {
		redraw();
		return;
	}
	draw_workspace();
	draw_status();
	draw_textbar();
	Rect r[3] = { A.work, A.status, A.textbar };
	for (int i = 0; i < 3; i++)
		if (r[i].w > 0 && r[i].h > 0)
			XCopyArea(X.dpy, A.back, A.win, A.gc, r[i].x, r[i].y, r[i].w, r[i].h, r[i].x, r[i].y);
	XFlush(X.dpy);
}

/* ---- clipboard ---- */

static int wait_event(XEvent *ev, int ms)
{
	long end = now_ms() + ms;
	for (;;) {
		if (XPending(X.dpy)) {
			XNextEvent(X.dpy, ev);
			return 1;
		}
		long left = end - now_ms();
		if (left <= 0)
			return 0;
		fd_set fds;
		FD_ZERO(&fds);
		FD_SET(ConnectionNumber(X.dpy), &fds);
		struct timeval tv = { left / 1000, (left % 1000) * 1000 };
		select(ConnectionNumber(X.dpy) + 1, &fds, NULL, NULL, &tv);
	}
}

/* Takes over im. */
static void clip_set(Image im)
{
	img_free(&A.clip);
	A.clip = im;
	XSetSelectionOwner(X.dpy, X.clipboard, A.win, A.last_time);
	if (XGetSelectionOwner(X.dpy, X.clipboard) != A.win)
		XSetSelectionOwner(X.dpy, X.clipboard, A.win, CurrentTime);
	A.clip_owned = XGetSelectionOwner(X.dpy, X.clipboard) == A.win;
}

/* Clipboard data too big for one request goes out in INCR chunks, each
 * written when the requestor has deleted the one before (ICCCM 2.7.2). */
#define INCR_CHUNK (256 * 1024)
#define MAX_INCR 8

static struct incr {
	Window w;
	Atom prop, target;
	uint8_t *data;
	size_t len, pos;
} incrs[MAX_INCR];

static void incr_end(struct incr *t)
{
	ui_trap_errors();
	XSelectInput(X.dpy, t->w, NoEventMask);
	ui_untrap_errors();
	free(t->data);
	memset(t, 0, sizeof *t);
}

/* Sends the next chunk once the requestor has taken the last one; a
 * zero-length chunk ends the transfer. */
static void incr_event(XEvent *ev)
{
	for (int i = 0; i < MAX_INCR; i++) {
		struct incr *t = &incrs[i];
		if (!t->w || ev->xany.window != t->w)
			continue;
		if (ev->type == DestroyNotify) {
			free(t->data);
			memset(t, 0, sizeof *t);
			return;
		}
		if (ev->type != PropertyNotify || ev->xproperty.atom != t->prop ||
		    ev->xproperty.state != PropertyDelete)
			continue;
		size_t n = t->len - t->pos < INCR_CHUNK ? t->len - t->pos : INCR_CHUNK;
		ui_trap_errors();
		XChangeProperty(X.dpy, t->w, t->prop, t->target, 8, PropModeReplace, t->data + t->pos, (int)n);
		int failed = ui_untrap_errors();
		if (n == 0 || failed) {
			incr_end(t);
			return;
		}
		t->pos += n;
		return;
	}
}

static void on_selection_request(XSelectionRequestEvent *r)
{
	XSelectionEvent ev;
	memset(&ev, 0, sizeof ev);
	ev.type = SelectionNotify;
	ev.display = r->display;
	ev.requestor = r->requestor;
	ev.selection = r->selection;
	ev.target = r->target;
	ev.time = r->time;
	ev.property = None;
	Atom prop = r->property ? r->property : r->target;
	/* The requestor may be gone by now; that must not end Paint. */
	ui_trap_errors();
	if (r->selection == X.clipboard && A.clip.px) {
		if (r->target == X.targets) {
			Atom t[3] = { X.targets, X.mime_png, X.mime_bmp };
			XChangeProperty(X.dpy, r->requestor, prop, XA_ATOM, 32, PropModeReplace, (unsigned char *)t, 3);
			ev.property = prop;
		} else if (r->target == X.mime_png || r->target == X.mime_bmp) {
			size_t len;
			uint8_t *data = r->target == X.mime_png ? png_encode(&A.clip, &len) : bmp_encode(&A.clip, &len);
			long maxreq = XExtendedMaxRequestSize(X.dpy);
			if (!maxreq)
				maxreq = XMaxRequestSize(X.dpy);
			if (!data) {
				/* out of memory: refused, property None */
			} else if ((long)len < maxreq * 4 - 1024 && len <= INT_MAX) {
				XChangeProperty(X.dpy, r->requestor, prop, r->target, 8, PropModeReplace, data, (int)len);
				ev.property = prop;
				free(data);
			} else {
				struct incr *t = NULL;
				for (int i = 0; i < MAX_INCR && !t; i++)
					if (!incrs[i].w)
						t = &incrs[i];
				if (t) {
					*t = (struct incr){ r->requestor, prop, r->target, data, len, 0 };
					XSelectInput(X.dpy, r->requestor, PropertyChangeMask | StructureNotifyMask);
					long size = (long)len;
					XChangeProperty(X.dpy, r->requestor, prop, X.incr, 32, PropModeReplace,
					                (unsigned char *)&size, 1);
					ev.property = prop;
				} else {
					free(data);
				}
			}
		}
	}
	XSendEvent(X.dpy, r->requestor, False, 0, (XEvent *)&ev);
	if (ui_untrap_errors()) {
		for (int i = 0; i < MAX_INCR; i++)
			if (incrs[i].w == r->requestor)
				incr_end(&incrs[i]);
	}
}

/* Set when a clipboard transfer failed for want of memory. */
static int clip_nomem;

static uint8_t *read_prop(Window w, Atom prop, size_t *len, Atom *type)
{
	unsigned char *data = NULL;
	Atom t;
	int fmt;
	unsigned long n, after;
	if (XGetWindowProperty(X.dpy, w, prop, 0, 0x7FFFFFFF / 4, True, AnyPropertyType, &t, &fmt, &n,
	                       &after, &data) != Success)
		return NULL;
	*type = t;
	size_t bytes = n * (fmt == 32 ? sizeof(long) : (size_t)fmt / 8);
	uint8_t *r = xmalloc(bytes + 1);
	if (!r) {
		clip_nomem = 1;
		XFree(data);
		return NULL;
	}
	if (bytes)
		memcpy(r, data, bytes);
	*len = bytes;
	XFree(data);
	return r;
}

void app_background_event(XEvent *ev);

/* Asks the CLIPBOARD owner to convert to `target` and waits for the data,
 * following INCR transfers. Returns a malloc'd buffer or NULL. */
static uint8_t *clip_request(Atom target, size_t *outlen, Atom *outtype)
{
	XDeleteProperty(X.dpy, A.win, X.prop);
	XConvertSelection(X.dpy, X.clipboard, target, X.prop, A.win, A.last_time);
	uint8_t *data = NULL;
	size_t len = 0;
	int incr = 0, ok = 0;
	Atom type = None;
	XEvent ev;
	while (wait_event(&ev, 3000)) {
		if (ev.type == SelectionNotify && ev.xselection.requestor == A.win && !incr) {
			if (ev.xselection.property == None)
				break;
			data = read_prop(A.win, X.prop, &len, &type);
			if (data && type == X.incr) {
				free(data);
				data = NULL;
				len = 0;
				incr = 1;
				continue;
			}
			ok = data != NULL;
			break;
		} else if (incr && ev.type == PropertyNotify && ev.xproperty.window == A.win &&
		           ev.xproperty.atom == X.prop && ev.xproperty.state == PropertyNewValue) {
			Atom t;
			size_t n;
			uint8_t *chunk = read_prop(A.win, X.prop, &n, &t);
			if (!chunk)
				break;
			if (n == 0) {
				free(chunk);
				ok = 1;
				break;
			}
			uint8_t *grown = xrealloc(data, len + n);
			if (!grown) {
				clip_nomem = 1;
				free(chunk);
				break;
			}
			data = grown;
			memcpy(data + len, chunk, n);
			len += n;
			free(chunk);
		} else {
			app_background_event(&ev);
		}
	}
	if (!ok) {
		free(data);
		return NULL;
	}
	*outlen = len;
	*outtype = type;
	return data;
}

/* Fetches a picture from the CLIPBOARD owner as PNG or BMP, whichever it
 * offers. Returns 1, 0 if there is none, or -1 if memory ran out. */
static int clip_fetch(Image *out)
{
	if (A.clip_owned && A.clip.px) {
		*out = img_dup(&A.clip);
		return out->px ? 1 : -1;
	}
	clip_nomem = 0;
	if (XGetSelectionOwner(X.dpy, X.clipboard) == None)
		return 0;
	Atom want[4] = { X.mime_png, X.mime_bmp, XInternAtom(X.dpy, "image/x-bmp", False),
	                 XInternAtom(X.dpy, "image/x-MS-bmp", False) };
	int offered[4] = { 1, 1, 1, 1 };
	size_t tlen;
	Atom ttype;
	uint8_t *t = clip_request(X.targets, &tlen, &ttype);
	if (t && ttype == XA_ATOM) {
		const unsigned long *atoms = (const unsigned long *)t;
		size_t n = tlen / sizeof(long);
		for (int k = 0; k < 4; k++) {
			offered[k] = 0;
			for (size_t i = 0; i < n; i++)
				if (atoms[i] == want[k])
					offered[k] = 1;
		}
	}
	free(t);
	for (int k = 0; k < 4; k++) {
		if (!offered[k])
			continue;
		size_t len;
		Atom type;
		uint8_t *data = clip_request(want[k], &len, &type);
		if (!data)
			continue;
		char err[256];
		int ok = k == 0 ? png_decode(data, len, out, err, sizeof err) == 0
		                : bmp_decode(data, len, out, err, sizeof err) == 0;
		free(data);
		if (ok)
			return 1;
		if (!strncmp(err, NOMEM_MSG, strlen(NOMEM_MSG)))
			clip_nomem = 1;
	}
	return clip_nomem ? -1 : 0;
}

/* ---- file handling ---- */

static int save_to(const char *path)
{
	char err[PATH_MAX + 128];
	if (img_save(path, &A.img, err, sizeof err) != 0) {
		message(err);
		return 0;
	}
	return 1;
}

static int do_save(int ask)
{
	commit_all();
	if (ask || !A.path[0]) {
		char p[PATH_MAX];
		snprintf(p, sizeof p, "%s", A.path[0] ? A.path : "untitled.bmp");
		if (!dlg_file("Save As", 1, p, sizeof p))
			return 0;
		if (!save_to(p))
			return 0;
		snprintf(A.path, sizeof A.path, "%s", p);
		set_title();
	} else if (!save_to(A.path)) {
		return 0;
	}
	A.dirty = 0;
	return 1;
}

/* Returns 0 if the user cancelled. */
static int ask_save(void)
{
	if (!A.dirty)
		return 1;
	char msg[PATH_MAX + 64];
	snprintf(msg, sizeof msg, "Save changes to %s?", A.path[0] ? A.path : "untitled");
	int r = dlg_message("Paint", msg, MB_YESNOCANCEL);
	if (r == ID_CANCEL)
		return 0;
	if (r == ID_YES)
		return do_save(0);
	return 1;
}

static void reset_document(Image im)
{
	commit_all();
	img_free(&A.img);
	A.img = im;
	clear_history();
	A.dirty = 0;
	A.scrollx = A.scrolly = 0;
	layout();
	set_title();
}

static int load_file(const char *path)
{
	Image im;
	char err[PATH_MAX + 128];
	if (img_load(path, &im, err, sizeof err) != 0) {
		message(err);
		return 0;
	}
	char real[PATH_MAX];
	if (!realpath(path, real))
		snprintf(real, sizeof real, "%s", path);
	snprintf(A.path, sizeof A.path, "%s", real);
	reset_document(im);
	return 1;
}

/* ---- image commands ---- */

/* Puts n, if there was memory for it, in place of the picture changed by
 * an operation begun with push_undo; else drops the operation and
 * returns 0. */
static int replace_image(Image n)
{
	if (!n.px) {
		drop_undo();
		no_memory();
		return 0;
	}
	img_free(&A.img);
	A.img = n;
	layout();
	return 1;
}

static int resize_canvas(int w, int h)
{
	return replace_image(img_crop(&A.img, 0, 0, w, h, A.bg));
}

/* Takes over im. */
static void paste_image(Image im)
{
	commit_all();
	if (A.tool != T_SELECT && A.tool != T_FREESEL)
		set_tool(T_SELECT);
	if (!push_undo()) {
		img_free(&im);
		return;
	}
	/* A pasted image larger than the bitmap enlarges it, without asking. */
	if ((im.w > A.img.w || im.h > A.img.h) &&
	    !resize_canvas(im.w > A.img.w ? im.w : A.img.w, im.h > A.img.h ? im.h : A.img.h)) {
		img_free(&im);
		return;
	}
	int x = (A.scrollx - MARGIN) / A.zoom, y = (A.scrolly - MARGIN) / A.zoom;
	if (x < 0) x = 0;
	if (y < 0) y = 0;
	sel_from_image(im, x, y);
}

/* op: 0 flip h, 1 flip v, 2..4 rotate 90/180/270 */
static Image transform(const Image *src, int op)
{
	switch (op) {
	case 0: return img_flip_h(src);
	case 1: return img_flip_v(src);
	default: return img_rotate(src, op - 1);
	}
}

/* Out of memory, it leaves the selection as it was. */
static void apply_to_selection(int op, int a, int b, int c, int d)
{
	Selection *s = &A.sel;
	if (!sel_lift(1) || !sel_normalize())
		return;
	if (op == 2) {
		img_invert(&s->buf);
		return;
	}
	/* The mask, as an image of 0 and 1, goes through the same steps. A
	 * skew uncovers corners, so it makes a mask if there was none. */
	int need_mask = s->mask || op == 1;
	Image m = { 0, 0, NULL }, nb, nm = { 0, 0, NULL };
	if (op == 0) {
		nb = transform(&s->buf, a);
		if (s->mask) {
			m = image_from_mask(s->mask, s->buf.w, s->buf.h);
			if (m.px)
				nm = transform(&m, a);
		}
	} else {
		int w = s->buf.w * a / 100, h = s->buf.h * b / 100;
		Image t = img_stretch(&s->buf, w, h);
		nb = t.px ? img_skew(&t, c, d, A.bg) : t;
		img_free(&t);
		m = s->mask ? image_from_mask(s->mask, s->buf.w, s->buf.h) : img_new(s->buf.w, s->buf.h, 1);
		if (m.px) {
			Image t2 = img_stretch(&m, w, h);
			if (t2.px)
				nm = img_skew(&t2, c, d, 0);
			img_free(&t2);
		}
	}
	img_free(&m);
	uint8_t *nmask = need_mask ? mask_from_image(&nm) : NULL;
	img_free(&nm);
	if (!nb.px || (need_mask && !nmask)) {
		img_free(&nb);
		free(nmask);
		no_memory();
		return;
	}
	img_free(&s->buf);
	free(s->mask);
	s->mask = nmask;
	s->buf = nb;
	s->w = nb.w;
	s->h = nb.h;
}

static void cmd_flip(void)
{
	int op;
	if (!dlg_flip_rotate(&op))
		return;
	text_end();
	if (A.sel.active) {
		apply_to_selection(0, op, 0, 0, 0);
		return;
	}
	if (push_undo())
		replace_image(transform(&A.img, op));
}

static void cmd_stretch(void)
{
	int sh, sv, kh, kv;
	int w = A.sel.active ? A.sel.w : A.img.w, h = A.sel.active ? A.sel.h : A.img.h;
	if (!dlg_stretch_skew(w, h, &sh, &sv, &kh, &kv))
		return;
	text_end();
	if (A.sel.active) {
		apply_to_selection(1, sh, sv, kh, kv);
		return;
	}
	if (!push_undo())
		return;
	Image t = img_stretch(&A.img, A.img.w * sh / 100, A.img.h * sv / 100);
	Image n = t.px ? img_skew(&t, kh, kv, A.bg) : t;
	img_free(&t);
	replace_image(n);
}

static void cmd_invert(void)
{
	text_end();
	if (A.sel.active) {
		apply_to_selection(2, 0, 0, 0, 0);
		return;
	}
	if (push_undo())
		img_invert(&A.img);
}

static void select_all(void)
{
	commit_all();
	if (A.tool != T_SELECT)
		set_tool(T_SELECT);
	sel_create(0, 0, A.img.w, A.img.h, NULL);
}

static void clear_selection(void)
{
	if (!A.sel.active)
		return;
	if (!A.sel.lifted && !sel_lift(1))
		return;
	sel_free();
}

static void cmd_undo(void)
{
	if (A.text.active) {
		A.text.len = 0;
		text_end();
		return;
	}
	if (!poly_finish())
		return; /* the polygon is gone already */
	A.curve_stage = 0;
	if (A.sel.active && !A.sel.lifted) {
		sel_free();
		return;
	}
	/* A floating selection belongs to the state being undone: stamp it,
	 * so that Redo brings back the moved or pasted pixels, not just the
	 * hole they left. */
	if (A.sel.active)
		sel_commit();
	if (!A.nundo)
		return;
	A.redo[A.nredo++] = A.img;
	A.img = A.undo[--A.nundo];
	A.dirty = 1;
	layout();
}

static void cmd_redo(void)
{
	if (!A.nredo)
		return;
	commit_all();
	if (A.nundo == UNDO_LEVELS)
		drop_oldest_undo();
	A.undo[A.nundo++] = A.img;
	A.img = A.redo[--A.nredo];
	A.dirty = 1;
	layout();
}

static void edit_palette_color(int i)
{
	uint32_t c = A.pal[i];
	if (dlg_edit_color(&c, A.custom)) {
		A.pal[i] = c;
		A.fg = c;
		A.pal_sel = i;
	}
}

static void show_help(void)
{
	dlg_message("Paint Help",
	            "Left button draws with the foreground color, right button with\n"
	            "the background color. Click a palette color with the left or right\n"
	            "button to choose it; double-click to edit it.\n"
	            "\n"
	            "Hold Shift while drawing lines, rectangles and ellipses to\n"
	            "constrain them. Drag a selection with Ctrl held to copy it, with\n"
	            "Shift held to smear it. Double-click to finish a polygon.\n"
	            "Press the other mouse button or Esc to cancel a drawing.\n"
	            "\n"
	            "Drag the handles at the edge of the picture to resize it.",
	            MB_OK);
}

static void do_cmd(int cmd)
{
	if (cmd >= CMD_FONT0 && cmd < CMD_FONT0 + NFAMILIES) {
		A.family = cmd - CMD_FONT0;
		load_text_font();
		if (A.text.active)
			text_render();
		return;
	}
	if (cmd >= CMD_SIZE0 && cmd < CMD_SIZE0 + NSIZES) {
		A.fsize = cmd - CMD_SIZE0;
		load_text_font();
		if (A.text.active)
			text_render();
		return;
	}
	if (!cmd_enabled(cmd))
		return;
	/* Commands that arrive mid-drag, such as closing the window, end it
	 * first, like the other mouse button does. */
	if (A.drag != DRAG_NONE)
		tool_cancel();
	switch (cmd) {
	case CMD_NEW:
		if (ask_save()) {
			Image n = img_new(A.img.w, A.img.h, 0xFFFFFF);
			if (!n.px) {
				/* the old picture's history goes anyway */
				clear_history();
				n = img_new(A.img.w, A.img.h, 0xFFFFFF);
			}
			if (!n.px) {
				no_memory();
				break;
			}
			A.path[0] = 0;
			reset_document(n);
		}
		break;
	case CMD_OPEN: {
		if (!ask_save())
			break;
		char p[PATH_MAX];
		snprintf(p, sizeof p, "%s", A.path);
		if (dlg_file("Open", 0, p, sizeof p))
			load_file(p);
		break;
	}
	case CMD_SAVE: do_save(0); break;
	case CMD_SAVEAS: do_save(1); break;
	case CMD_EXIT:
		if (ask_save())
			A.quit = 1;
		break;
	case CMD_UNDO: cmd_undo(); break;
	case CMD_REDO: cmd_redo(); break;
	case CMD_COPY:
	case CMD_CUT: {
		Image im = sel_image();
		if (!im.px)
			break;
		clip_set(im);
		if (cmd == CMD_CUT)
			clear_selection();
		break;
	}
	case CMD_PASTE: {
		Image im;
		int r = clip_fetch(&im);
		if (r > 0)
			paste_image(im);
		else if (r < 0)
			no_memory();
		else
			message("The Clipboard does not contain a picture Paint can use.");
		break;
	}
	case CMD_CLEARSEL: clear_selection(); break;
	case CMD_SELALL: select_all(); break;
	case CMD_COPYTO: {
		char p[PATH_MAX] = "";
		if (dlg_file("Copy To", 2, p, sizeof p)) {
			Image im = sel_image();
			char err[PATH_MAX + 128];
			if (im.px && img_save(p, &im, err, sizeof err) != 0)
				message(err);
			img_free(&im);
		}
		break;
	}
	case CMD_PASTEFROM: {
		char p[PATH_MAX] = "";
		Image im;
		char err[PATH_MAX + 128];
		if (dlg_file("Paste From", 0, p, sizeof p)) {
			if (img_load(p, &im, err, sizeof err) == 0)
				paste_image(im);
			else
				message(err);
		}
		break;
	}
	case CMD_VTOOLS: A.show_tools = !A.show_tools; break;
	case CMD_VCOLORS: A.show_colors = !A.show_colors; break;
	case CMD_VSTATUS: A.show_status = !A.show_status; break;
	case CMD_VTEXT: A.show_text = !A.show_text; break;
	case CMD_ZNORMAL: set_zoom(1, A.scrollx / A.zoom, A.scrolly / A.zoom); break;
	case CMD_ZLARGE: set_zoom(4, A.scrollx / A.zoom, A.scrolly / A.zoom); break;
	case CMD_ZIN: zoom_step(1, -1, -1); break;
	case CMD_ZOUT: zoom_step(-1, -1, -1); break;
	case CMD_ZCUSTOM: {
		int z = A.zoom;
		if (dlg_zoom(&z))
			set_zoom(z, A.scrollx / A.zoom, A.scrolly / A.zoom);
		break;
	}
	case CMD_GRID: A.show_grid = !A.show_grid; break;
	case CMD_VIEWBMP: commit_all(); A.viewbmp = 1; break;
	case CMD_FLIP: cmd_flip(); break;
	case CMD_STRETCH: cmd_stretch(); break;
	case CMD_INVERT: cmd_invert(); break;
	case CMD_ATTR: {
		commit_all();
		int w = A.img.w, h = A.img.h;
		if (dlg_attributes(&w, &h) && (w != A.img.w || h != A.img.h) && push_undo())
			resize_canvas(w, h);
		break;
	}
	case CMD_CLEARIMG:
		commit_all();
		if (push_undo())
			draw_fill_rect(&A.img, 0, 0, A.img.w - 1, A.img.h - 1, A.bg);
		break;
	case CMD_OPAQUE:
		A.transparent = !A.transparent;
		if (A.text.active)
			text_render();
		break;
	case CMD_EDITCOLORS: edit_palette_color(A.pal_sel); break;
	case CMD_HELP: show_help(); break;
	case CMD_ABOUT: dlg_about(); break;
	}
	layout();
}

/* ---- menus ---- */

static void open_popup(int level, const Menu *m, int x, int y)
{
	int w, h;
	popup_size(m, &w, &h);
	if (x + w > A.ww) x = A.ww - w;
	if (y + h > A.wh) y = A.wh - h;
	if (x < 0) x = 0;
	if (y < 0) y = 0;
	A.pop[level].m = m;
	A.pop[level].x = x;
	A.pop[level].y = y;
	A.pop[level].w = w;
	A.pop[level].h = h;
	A.pop[level].hot = -1;
	A.npop = level + 1;
}

static void open_menu(int i, int kbd)
{
	int x = MENU_X;
	for (int k = 0; k < i; k++)
		x += ui_label_width(X.font, menubar[k].label) + 12;
	A.menu_top = i;
	A.menu_kbd = kbd;
	open_popup(0, &menubar[i].menu, x, MENU_H - 1);
	if (kbd)
		A.pop[0].hot = 0;
}

static void open_dropdown(Rect r, int sizes)
{
	int n = sizes ? NSIZES : A.nfam;
	for (int i = 0; i < n; i++) {
		MenuItem *it = &A.drop_items[i];
		it->label = sizes ? font_sizes[i] : font_families[A.families[i]].name;
		it->accel = NULL;
		it->cmd = (sizes ? CMD_SIZE0 : CMD_FONT0) + i;
		it->sub = NULL;
		it->help = NULL;
	}
	A.drop_menu.items = A.drop_items;
	A.drop_menu.n = n;
	A.menu_top = -1;
	A.menu_kbd = 0;
	open_popup(0, &A.drop_menu, r.x, r.y + r.h);
	if (A.pop[0].w < r.w)
		A.pop[0].w = r.w;
}

static void close_menus(void)
{
	A.npop = 0;
	A.menu_top = -1;
	A.status_text = NULL;
}

static int popup_item_at(int level, int x, int y)
{
	if (level >= A.npop)
		return -1;
	if (x < A.pop[level].x || x >= A.pop[level].x + A.pop[level].w || y < A.pop[level].y ||
	    y >= A.pop[level].y + A.pop[level].h)
		return -1;
	int iy = A.pop[level].y + 3;
	const Menu *m = A.pop[level].m;
	for (int i = 0; i < m->n; i++) {
		int ih = item_h(&m->items[i]);
		if (y >= iy && y < iy + ih)
			return m->items[i].label ? i : -2;
		iy += ih;
	}
	return -2;
}

static int item_y(int level, int idx)
{
	int iy = A.pop[level].y + 3;
	for (int i = 0; i < idx; i++)
		iy += item_h(&A.pop[level].m->items[i]);
	return iy;
}

static void set_hot(int level, int i)
{
	A.pop[level].hot = i;
	const MenuItem *it = i >= 0 ? &A.pop[level].m->items[i] : NULL;
	A.status_text = it ? it->help : NULL;
	if (level == 0 && A.npop > 1 && (!it || it->sub != A.pop[1].m))
		A.npop = 1;
	if (it && it->sub && A.npop == level + 1)
		open_popup(level + 1, it->sub, A.pop[level].x + A.pop[level].w - 3, item_y(level, i) - 3);
}

static void activate_item(int level, int i)
{
	const MenuItem *it = &A.pop[level].m->items[i];
	if (it->sub) {
		set_hot(level, i);
		if (A.npop > level + 1)
			A.pop[level + 1].hot = 0;
		return;
	}
	if (!cmd_enabled(it->cmd))
		return;
	close_menus();
	redraw();
	do_cmd(it->cmd);
}

static void menu_motion(int x, int y)
{
	for (int l = A.npop - 1; l >= 0; l--) {
		int i = popup_item_at(l, x, y);
		if (i == -1)
			continue;
		if (i >= 0 && i != A.pop[l].hot)
			set_hot(l, i);
		return;
	}
	int m = menubar_at(x, y, NULL);
	if (m >= 0 && A.menu_top >= 0 && m != A.menu_top)
		open_menu(m, 0);
}

static void menu_key(KeySym ks, const char *txt, int n)
{
	int l = A.npop - 1;
	const Menu *m = A.pop[l].m;
	int hot = A.pop[l].hot;
	switch (ks) {
	case XK_Escape:
		if (A.npop > 1)
			A.npop--;
		else
			close_menus();
		return;
	case XK_Up:
	case XK_Down: {
		int dir = ks == XK_Up ? -1 : 1, i = hot;
		for (int k = 0; k < m->n; k++) {
			i = ((i + dir) % m->n + m->n) % m->n;
			if (m->items[i].label)
				break;
		}
		A.pop[l].hot = i;
		A.status_text = m->items[i].help;
		return;
	}
	case XK_Right:
		if (hot >= 0 && m->items[hot].sub) {
			activate_item(l, hot);
		} else if (A.menu_top >= 0) {
			open_menu((A.menu_top + 1) % NMENUS, 1);
		}
		return;
	case XK_Left:
		if (A.npop > 1)
			A.npop--;
		else if (A.menu_top >= 0)
			open_menu((A.menu_top + NMENUS - 1) % NMENUS, 1);
		return;
	case XK_Return:
	case XK_KP_Enter:
		if (hot >= 0)
			activate_item(l, hot);
		return;
	}
	if (n == 1) {
		char c = (char)tolower((unsigned char)txt[0]);
		for (int i = 0; i < m->n; i++) {
			const char *a = m->items[i].label ? strchr(m->items[i].label, '&') : NULL;
			if (a && tolower((unsigned char)a[1]) == c) {
				A.pop[l].hot = i;
				activate_item(l, i);
				return;
			}
		}
	}
}

/* ---- cursors ---- */

static Cursor icon_cursor(const char *const *art, int hx, int hy)
{
	char src[32] = { 0 }, msk[32] = { 0 };
	for (int y = 0; y < 16; y++) {
		for (int x = 0; x < 16; x++) {
			char c = art[y][x];
			if (c == '.')
				continue;
			msk[y * 2 + x / 8] |= 1 << (x % 8);
			if (c == 'k' || c == 'B' || c == 'R' || c == 'e' || c == 'G' || c == 'C' || c == 'g')
				src[y * 2 + x / 8] |= 1 << (x % 8);
		}
	}
	Window root = RootWindow(X.dpy, X.screen);
	Pixmap ps = XCreateBitmapFromData(X.dpy, root, src, 16, 16);
	Pixmap pm = XCreateBitmapFromData(X.dpy, root, msk, 16, 16);
	XColor black = { .red = 0, .green = 0, .blue = 0 };
	XColor white = { .red = 0xFFFF, .green = 0xFFFF, .blue = 0xFFFF };
	Cursor c = XCreatePixmapCursor(X.dpy, ps, pm, &black, &white, hx, hy);
	XFreePixmap(X.dpy, ps);
	XFreePixmap(X.dpy, pm);
	return c;
}

static void make_cursors(void)
{
	Cursor cross = XCreateFontCursor(X.dpy, XC_tcross);
	for (int t = 0; t < NTOOLS; t++)
		A.cursors[t] = cross;
	A.cursors[T_FILL] = icon_cursor(tool_icons[T_FILL], 13, 12);
	A.cursors[T_PICK] = icon_cursor(tool_icons[T_PICK], 2, 14);
	A.cursors[T_MAGNIFY] = icon_cursor(tool_icons[T_MAGNIFY], 6, 6);
	A.cursors[T_PENCIL] = icon_cursor(tool_icons[T_PENCIL], 2, 12);
	A.cursors[T_AIRBRUSH] = icon_cursor(tool_icons[T_AIRBRUSH], 1, 1);
	A.cursors[T_ERASER] = XCreateFontCursor(X.dpy, XC_dotbox);
	A.cur_arrow = XCreateFontCursor(X.dpy, XC_left_ptr);
	A.cur_move = XCreateFontCursor(X.dpy, XC_fleur);
	A.cur_text = XCreateFontCursor(X.dpy, XC_xterm);
	static const unsigned shapes[8] = {
		XC_top_left_corner, XC_top_side, XC_top_right_corner, XC_right_side,
		XC_bottom_right_corner, XC_bottom_side, XC_bottom_left_corner, XC_left_side,
	};
	for (int i = 0; i < 8; i++)
		A.cur_size[i] = XCreateFontCursor(X.dpy, shapes[i]);
}

static int canvas_handle_at(int sx, int sy)
{
	int hx[3], hy[3];
	canvas_handles(hx, hy);
	for (int i = 0; i < 3; i++)
		if (abs(sx - hx[i]) <= 2 && abs(sy - hy[i]) <= 2)
			return i;
	return -1;
}

static void update_cursor(void)
{
	Cursor c = A.cur_arrow;
	int sx = A.mx, sy = A.my;
	if (A.viewbmp || A.npop || A.drag == DRAG_FONTBAR ||
	    (A.textbar.h && rect_has(A.textbar, sx, sy) && A.drag == DRAG_NONE)) {
		c = A.cur_arrow;
	} else if (A.drag == DRAG_SELMOVE) {
		c = A.cur_move;
	} else if (A.drag == DRAG_SELSIZE) {
		c = A.cur_size[A.handle];
	} else if (A.drag == DRAG_CANVAS) {
		c = A.cur_size[A.handle == 0 ? 3 : A.handle == 1 ? 5 : 4];
	} else if (A.drag == DRAG_TOOL || A.drag == DRAG_MARQUEE || A.drag == DRAG_TEXTBOX) {
		c = A.cursors[A.tool];
	} else if (rect_has(A.view, sx, sy)) {
		int h = canvas_handle_at(sx, sy), sh = (A.tool == T_SELECT || A.tool == T_FREESEL) ? sel_handle_at(sx, sy) : -1;
		if (sh >= 0)
			c = A.cur_size[sh];
		else if (h >= 0)
			c = A.cur_size[h == 0 ? 3 : h == 1 ? 5 : 4];
		else if (A.hix >= 0 && A.hiy >= 0 && A.hix < A.img.w && A.hiy < A.img.h) {
			if ((A.tool == T_SELECT || A.tool == T_FREESEL) && sel_contains(A.hix, A.hiy))
				c = A.cur_move;
			else if (A.tool == T_TEXT && A.text.active && A.hix >= A.text.x && A.hiy >= A.text.y &&
			         A.hix < A.text.x + A.text.w && A.hiy < A.text.y + A.text.h)
				c = A.cur_text;
			else
				c = A.cursors[A.tool];
		}
	}
	if (c != A.cur_now) {
		XDefineCursor(X.dpy, A.win, c);
		A.cur_now = c;
	}
}

/* ---- canvas input ---- */

static void constrain(int ax, int ay, int *x, int *y, int square)
{
	int dx = *x - ax, dy = *y - ay;
	if (square) {
		int m = abs(dx) > abs(dy) ? abs(dx) : abs(dy);
		*x = ax + (dx < 0 ? -m : m);
		*y = ay + (dy < 0 ? -m : m);
		return;
	}
	double ang = atan2(dy, dx), len = hypot(dx, dy);
	double snap = round(ang / (M_PI / 4)) * (M_PI / 4);
	if (fabs(cos(snap)) > 0.5 && fabs(sin(snap)) > 0.5) {
		int m = (int)lround(len / sqrt(2.0));
		*x = ax + (cos(snap) < 0 ? -m : m);
		*y = ay + (sin(snap) < 0 ? -m : m);
	} else {
		*x = ax + (int)lround(cos(snap) * len);
		*y = ay + (int)lround(sin(snap) * len);
	}
}

static uint32_t c_main(void) { return A.drag_btn == Button3 ? A.bg : A.fg; }
static uint32_t c_other(void) { return A.drag_btn == Button3 ? A.fg : A.bg; }

static void tool_update(int ix, int iy, unsigned state)
{
	int shift = state & ShiftMask;
	switch (A.tool) {
	case T_PENCIL:
		draw_line(&A.img, A.px, A.py, ix, iy, 1, c_main());
		break;
	case T_BRUSH:
		draw_brush_line(&A.img, A.px, A.py, ix, iy, A.brush, c_main());
		break;
	case T_ERASER:
		if (A.drag_btn == Button3)
			draw_color_eraser_line(&A.img, A.px, A.py, ix, iy, eraser_sizes[A.eraser], A.fg, A.bg);
		else
			draw_eraser_line(&A.img, A.px, A.py, ix, iy, eraser_sizes[A.eraser], A.bg);
		break;
	case T_LINE:
		if (shift)
			constrain(A.ax, A.ay, &ix, &iy, 0);
		restore_base();
		draw_line(&A.img, A.ax, A.ay, ix, iy, A.linew, c_main());
		break;
	case T_RECT:
	case T_ELLIPSE:
	case T_RRECT: {
		if (shift)
			constrain(A.ax, A.ay, &ix, &iy, 1);
		restore_base();
		int kind = A.tool == T_RECT ? SHAPE_RECT : A.tool == T_ELLIPSE ? SHAPE_ELLIPSE : SHAPE_RRECT;
		draw_shape(&A.img, kind, A.ax, A.ay, ix, iy, A.linew, A.fillmode, c_main(), c_other());
		break;
	}
	case T_POLYGON:
		if (shift)
			constrain(A.poly[2 * A.npoly - 4], A.poly[2 * A.npoly - 3], &ix, &iy, 0);
		A.poly[2 * A.npoly - 2] = ix;
		A.poly[2 * A.npoly - 1] = iy;
		poly_preview();
		break;
	case T_CURVE:
		if (A.curve_stage == 0) {
			A.curve[2] = A.curve[4] = A.curve[0];
			A.curve[3] = A.curve[5] = A.curve[1];
			A.curve[6] = ix;
			A.curve[7] = iy;
			if (shift)
				constrain(A.curve[0], A.curve[1], &A.curve[6], &A.curve[7], 0);
		} else if (A.curve_stage == 1) {
			A.curve[2] = A.curve[4] = ix;
			A.curve[3] = A.curve[5] = iy;
		} else {
			A.curve[4] = ix;
			A.curve[5] = iy;
		}
		curve_preview();
		break;
	case T_FREESEL:
		/* out of memory, the outline is dropped when the button is let go */
		if ((ix != A.px || iy != A.py) && A.poly_ok)
			A.poly_ok = poly_add(ix, iy);
		break;
	}
	A.px = ix;
	A.py = iy;
}

static void airbrush_tick(void)
{
	int r = airbrush_radius[A.airbrush];
	draw_spray(&A.img, A.px, A.py, r, r * 2, c_main());
}

static void tool_cancel(void)
{
	switch (A.drag) {
	case DRAG_TOOL:
		if (A.tool == T_FREESEL) {
			A.npoly = 0;
		} else if (A.tool == T_POLYGON) {
			A.poly_active = 0;
			A.npoly = 0;
			drop_undo();
		} else if (A.tool == T_CURVE) {
			A.curve_stage = 0;
			drop_undo();
		} else if (A.tool != T_PICK && A.tool != T_MAGNIFY) {
			drop_undo();
		}
		break;
	case DRAG_SELSIZE:
		A.sel.x = A.sel_start.x;
		A.sel.y = A.sel_start.y;
		A.sel.w = A.sel_start.w;
		A.sel.h = A.sel_start.h;
		break;
	case DRAG_SELMOVE:
		A.sel.x = A.sel_start.x;
		A.sel.y = A.sel_start.y;
		break;
	}
	A.drag = DRAG_NONE;
}

static void canvas_press(XButtonEvent *e)
{
	int ix, iy;
	to_image(e->x, e->y, &ix, &iy);
	int btn = e->button;
	int dbl = e->time - A.last_press < DBLCLICK_MS && abs(e->x - A.last_press_x) < 4 &&
	          abs(e->y - A.last_press_y) < 4;
	A.last_press = e->time;
	A.last_press_x = e->x;
	A.last_press_y = e->y;

	int ch = canvas_handle_at(e->x, e->y);
	int shd = (A.tool == T_SELECT || A.tool == T_FREESEL) ? sel_handle_at(e->x, e->y) : -1;
	if (btn == Button1 && shd >= 0) {
		if (!sel_lift(1))
			return;
		A.drag = DRAG_SELSIZE;
		A.drag_btn = btn;
		A.handle = shd;
		A.sel_start = (Rect){ A.sel.x, A.sel.y, A.sel.w, A.sel.h };
		A.ax = ix;
		A.ay = iy;
		return;
	}
	if (btn == Button1 && ch >= 0) {
		commit_all();
		A.drag = DRAG_CANVAS;
		A.drag_btn = btn;
		A.handle = ch;
		A.canvas_w = A.img.w;
		A.canvas_h = A.img.h;
		return;
	}

	A.drag_btn = btn;
	A.ax = A.px = ix;
	A.ay = A.py = iy;
	switch (A.tool) {
	case T_SELECT:
	case T_FREESEL:
		if (sel_contains(ix, iy) && btn == Button1) {
			if (e->state & ControlMask) {
				if (A.sel.lifted)
					sel_stamp();
				else if (!sel_lift(0))
					return;
			} else if (!sel_lift(1)) {
				return;
			}
			A.drag = DRAG_SELMOVE;
			A.grab_x = ix - A.sel.x;
			A.grab_y = iy - A.sel.y;
			A.sel_start = (Rect){ A.sel.x, A.sel.y, A.sel.w, A.sel.h };
			return;
		}
		commit_all();
		if (A.tool == T_SELECT) {
			A.drag = DRAG_MARQUEE;
		} else {
			A.npoly = 0;
			if (!poly_add(ix, iy)) {
				no_memory();
				return;
			}
			A.poly_ok = 1;
			A.drag = DRAG_TOOL;
		}
		return;
	case T_TEXT:
		if (A.text.active && ix >= A.text.x && iy >= A.text.y && ix < A.text.x + A.text.w &&
		    iy < A.text.y + A.text.h)
			return;
		commit_all();
		A.drag = DRAG_TEXTBOX;
		return;
	case T_MAGNIFY:
		if (A.zoom == 1) {
			int z = 4, w = A.view.w / z, h = A.view.h / z;
			set_zoom(z, ix - w / 2 > 0 ? ix - w / 2 : 0, iy - h / 2 > 0 ? iy - h / 2 : 0);
		} else {
			set_zoom(1, 0, 0);
			A.scrollx = ix - A.view.w / 2;
			A.scrolly = iy - A.view.h / 2;
			layout();
		}
		return;
	case T_PICK:
		if (ix >= 0 && iy >= 0 && ix < A.img.w && iy < A.img.h) {
			if (btn == Button1)
				A.fg = img_get(&A.img, ix, iy);
			else
				A.bg = img_get(&A.img, ix, iy);
		}
		A.drag = DRAG_TOOL;
		return;
	case T_FILL:
		if (!push_undo())
			return;
		if (!flood_fill(&A.img, ix, iy, btn == Button1 ? A.fg : A.bg)) {
			drop_undo();
			no_memory();
		}
		return;
	case T_POLYGON:
		if (!A.poly_active) {
			A.npoly = 0;
			if (!poly_add(ix, iy) || !poly_add(ix, iy)) {
				no_memory();
				return;
			}
			if (!push_undo())
				return;
			A.poly_active = 1;
			A.poly_line = btn == Button1 ? A.fg : A.bg;
			A.poly_fill = btn == Button1 ? A.bg : A.fg;
		} else {
			int fx = A.poly[0], fy = A.poly[1];
			int lx = A.poly[2 * A.npoly - 2], ly = A.poly[2 * A.npoly - 1];
			if (dbl) {
				poly_finish();
				return;
			}
			if (abs(ix - fx) * A.zoom <= 3 && abs(iy - fy) * A.zoom <= 3 && A.npoly > 2) {
				poly_finish();
				return;
			}
			(void)lx;
			(void)ly;
			if (!poly_add(ix, iy)) {
				no_memory();
				return;
			}
		}
		A.drag = DRAG_TOOL;
		poly_preview();
		return;
	case T_CURVE:
		if (A.curve_stage == 0) {
			if (!push_undo())
				return;
			A.curve_color = btn == Button1 ? A.fg : A.bg;
			for (int i = 0; i < 4; i++) {
				A.curve[2 * i] = ix;
				A.curve[2 * i + 1] = iy;
			}
		}
		A.drag = DRAG_TOOL;
		tool_update(ix, iy, e->state);
		return;
	default:
		break;
	}
	if (!push_undo())
		return;
	A.drag = DRAG_TOOL;
	switch (A.tool) {
	case T_PENCIL: img_put(&A.img, ix, iy, c_main()); break;
	case T_BRUSH: draw_brush(&A.img, ix, iy, A.brush, c_main()); break;
	case T_ERASER:
	case T_LINE:
	case T_RECT:
	case T_ELLIPSE:
	case T_RRECT: tool_update(ix, iy, e->state); break;
	case T_AIRBRUSH: airbrush_tick(); break;
	}
}

/* A drag that draws along the pointer's path. */
static int freehand_stroke(void)
{
	return A.drag == DRAG_TOOL && (A.tool == T_PENCIL || A.tool == T_BRUSH || A.tool == T_ERASER ||
	                               A.tool == T_AIRBRUSH || A.tool == T_FREESEL);
}

static void canvas_motion(int sx, int sy, unsigned state)
{
	int ix, iy;
	to_image(sx, sy, &ix, &iy);
	switch (A.drag) {
	case DRAG_TOOL:
		if (A.tool == T_PICK) {
			if (ix >= 0 && iy >= 0 && ix < A.img.w && iy < A.img.h) {
				if (A.drag_btn == Button1)
					A.fg = img_get(&A.img, ix, iy);
				else
					A.bg = img_get(&A.img, ix, iy);
			}
		} else if (A.tool == T_AIRBRUSH) {
			A.px = ix;
			A.py = iy;
		} else {
			tool_update(ix, iy, state);
		}
		break;
	case DRAG_MARQUEE:
	case DRAG_TEXTBOX:
		A.px = ix < 0 ? 0 : ix > A.img.w ? A.img.w : ix;
		A.py = iy < 0 ? 0 : iy > A.img.h ? A.img.h : iy;
		break;
	case DRAG_SELMOVE:
		A.sel.x = ix - A.grab_x;
		A.sel.y = iy - A.grab_y;
		if (state & ShiftMask)
			sel_stamp();
		break;
	case DRAG_SELSIZE: {
		Rect s = A.sel_start;
		int l = s.x, t = s.y, r = s.x + s.w, b = s.y + s.h;
		int h = A.handle;
		if (h == 0 || h == 6 || h == 7) l = ix;
		if (h == 2 || h == 3 || h == 4) r = ix;
		if (h == 0 || h == 1 || h == 2) t = iy;
		if (h == 4 || h == 5 || h == 6) b = iy;
		if (r - l < 1) { if (h == 0 || h == 6 || h == 7) l = r - 1; else r = l + 1; }
		if (b - t < 1) { if (h == 0 || h == 1 || h == 2) t = b - 1; else b = t + 1; }
		A.sel.x = l;
		A.sel.y = t;
		A.sel.w = r - l;
		A.sel.h = b - t;
		break;
	}
	case DRAG_CANVAS: {
		int ox, oy;
		origin(&ox, &oy);
		int w = floordiv(sx - ox + A.zoom / 2, A.zoom), h = floordiv(sy - oy + A.zoom / 2, A.zoom);
		if (w < 1) w = 1;
		if (h < 1) h = 1;
		if (w > IMG_MAX) w = IMG_MAX;
		if (h > IMG_MAX) h = IMG_MAX;
		if (A.handle != 1)
			A.canvas_w = w;
		if (A.handle != 0)
			A.canvas_h = h;
		break;
	}
	}
}

static void canvas_release(XButtonEvent *e)
{
	int ix, iy;
	to_image(e->x, e->y, &ix, &iy);
	int d = A.drag;
	A.drag = DRAG_NONE;
	switch (d) {
	case DRAG_TOOL:
		switch (A.tool) {
		case T_PICK:
			set_tool(A.prev_tool);
			break;
		case T_FREESEL: {
			if (!A.poly_ok) {
				A.npoly = 0;
				no_memory();
				break;
			}
			if (A.npoly < 3)
				break;
			int l = INT_MAX, t = INT_MAX, r = INT_MIN, b = INT_MIN;
			for (int i = 0; i < A.npoly; i++) {
				int x = A.poly[2 * i], y = A.poly[2 * i + 1];
				if (x < l) l = x;
				if (x > r) r = x;
				if (y < t) t = y;
				if (y > b) b = y;
			}
			if (l < 0) l = 0;
			if (t < 0) t = 0;
			if (r >= A.img.w) r = A.img.w - 1;
			if (b >= A.img.h) b = A.img.h - 1;
			if (r < l || b < t)
				break;
			uint8_t *m = polygon_mask(A.poly, A.npoly, l, t, r - l + 1, b - t + 1);
			if (m)
				sel_create(l, t, r - l + 1, b - t + 1, m);
			else
				no_memory();
			A.npoly = 0;
			break;
		}
		case T_CURVE:
			if (A.curve_stage == 0 && A.curve[6] == A.curve[0] && A.curve[7] == A.curve[1]) {
				A.curve_stage = 0;
				break;
			}
			if (++A.curve_stage == 3)
				A.curve_stage = 0;
			break;
		case T_POLYGON:
			break;
		}
		break;
	case DRAG_SELSIZE:
		/* Resample now, while a message about memory can be shown. */
		sel_normalize();
		break;
	case DRAG_MARQUEE: {
		int l = A.ax < A.px ? A.ax : A.px, t = A.ay < A.py ? A.ay : A.py;
		int w = abs(A.px - A.ax), h = abs(A.py - A.ay);
		if (l < 0) { w += l; l = 0; }
		if (t < 0) { h += t; t = 0; }
		if (w > 0 && h > 0)
			sel_create(l, t, w, h, NULL);
		break;
	}
	case DRAG_TEXTBOX: {
		int l = A.ax < A.px ? A.ax : A.px, t = A.ay < A.py ? A.ay : A.py;
		int w = abs(A.px - A.ax), h = abs(A.py - A.ay);
		if (l < 0) l = 0;
		if (t < 0) t = 0;
		if (l >= A.img.w || t >= A.img.h)
			break;
		if (w < 8 || h < 8) {
			w = 160;
			h = text_line_h() + 2;
		}
		if (l + w > A.img.w) w = A.img.w - l;
		if (t + h > A.img.h) h = A.img.h - t;
		text_begin(l, t, w, h);
		break;
	}
	case DRAG_CANVAS:
		if ((A.canvas_w != A.img.w || A.canvas_h != A.img.h) && push_undo())
			resize_canvas(A.canvas_w, A.canvas_h);
		break;
	}
	(void)ix;
	(void)iy;
}

/* ---- scrollbars ---- */

static void scroll_by(int dx, int dy)
{
	A.scrollx += dx;
	A.scrolly += dy;
	layout();
}

static void scrollbar_press(int vertical, int sx, int sy)
{
	Rect r = vertical ? A.vsb : A.hsb;
	int pos = vertical ? A.scrolly : A.scrollx, page = vertical ? A.view.h : A.view.w;
	int total = vertical ? A.img.h * A.zoom + 2 * MARGIN + 4 : A.img.w * A.zoom + 2 * MARGIN + 4;
	int p = vertical ? sy - r.y : sx - r.x, len = vertical ? r.h : r.w;
	int step = 16 * (A.zoom > 1 ? A.zoom : 1);
	int delta = 0;
	if (p < 16)
		delta = -step;
	else if (p >= len - 16)
		delta = step;
	else {
		int tp, tl;
		if (!ui_scroll_thumb(r, vertical, pos, page, total, &tp, &tl))
			return;
		if (p < tp)
			delta = -page;
		else if (p >= tp + tl)
			delta = page;
		else {
			A.drag = vertical ? DRAG_VSB : DRAG_HSB;
			A.sb_grab = p - tp;
			return;
		}
	}
	scroll_by(vertical ? 0 : delta, vertical ? delta : 0);
}

static void scrollbar_drag(int sx, int sy)
{
	int vertical = A.drag == DRAG_VSB;
	Rect r = vertical ? A.vsb : A.hsb;
	int page = vertical ? A.view.h : A.view.w;
	int total = vertical ? A.img.h * A.zoom + 2 * MARGIN + 4 : A.img.w * A.zoom + 2 * MARGIN + 4;
	int tp, tl;
	if (!ui_scroll_thumb(r, vertical, vertical ? A.scrolly : A.scrollx, page, total, &tp, &tl))
		return;
	int len = vertical ? r.h : r.w, track = len - 32 - tl;
	int p = (vertical ? sy - r.y : sx - r.x) - A.sb_grab - 16;
	int pos = track > 0 ? (int)((long long)p * (total - page) / track) : 0;
	if (vertical)
		A.scrolly = pos;
	else
		A.scrollx = pos;
	layout();
}

/* ---- window input ---- */

static void on_press(XButtonEvent *e)
{
	A.last_time = e->time;
	if (A.viewbmp) {
		A.viewbmp = 0;
		return;
	}
	if (A.npop) {
		for (int l = A.npop - 1; l >= 0; l--)
			if (popup_item_at(l, e->x, e->y) != -1)
				return;
		int m = menubar_at(e->x, e->y, NULL);
		if (m >= 0 && m == A.menu_top) {
			close_menus();
			return;
		}
		close_menus();
		if (m >= 0)
			open_menu(m, 0);
		return;
	}
	if (A.drag != DRAG_NONE) {
		if (e->button != (unsigned)A.drag_btn && (e->button == Button1 || e->button == Button3))
			tool_cancel();
		return;
	}
	if ((e->button == Button4 || e->button == Button5) && (e->state & ControlMask)) {
		zoom_step(e->button == Button4 ? 1 : -1, e->x, e->y);
		return;
	}
	if (e->button == Button4 || e->button == Button5 || e->button == 6 || e->button == 7) {
		int d = (e->button == Button4 || e->button == 6) ? -48 : 48;
		if (e->button >= 6 || (e->state & ShiftMask))
			scroll_by(d, 0);
		else
			scroll_by(0, d);
		return;
	}
	int m = menubar_at(e->x, e->y, NULL);
	if (m >= 0) {
		if (e->button == Button1)
			open_menu(m, 0);
		return;
	}
	if (A.textbar.h && rect_has(A.textbar, e->x, e->y)) {
		if (rect_has(textbar_item(6), e->x, e->y)) {
			A.show_text = 0;
			layout();
			return;
		}
		if (rect_has(textbar_item(5), e->x, e->y)) {
			A.drag = DRAG_FONTBAR;
			A.drag_btn = e->button;
			A.grab_x = e->x - A.textbar.x;
			A.grab_y = e->y - A.textbar.y;
			return;
		}
		for (int i = 0; i < 5; i++) {
			Rect r = textbar_item(i);
			if (!rect_has(r, e->x, e->y))
				continue;
			if (i < 2) {
				open_dropdown(r, i == 1);
				return;
			}
			if (i == 2) A.fbold = !A.fbold;
			if (i == 3) A.fitalic = !A.fitalic;
			if (i == 4) A.funder = !A.funder;
			load_text_font();
			if (A.text.active)
				text_render();
		}
		return;
	}
	if (A.toolbox.w && rect_has(A.toolbox, e->x, e->y)) {
		if (e->button != Button1)
			return;
		for (int t = 0; t < NTOOLS; t++) {
			if (rect_has(tool_button(t), e->x, e->y)) {
				A.tool_down = t + 1;
				return;
			}
		}
		Rect r[NBRUSH];
		int n = option_rects(r);
		for (int i = 0; i < n; i++) {
			if (!rect_has(r[i], e->x, e->y))
				continue;
			switch (A.tool) {
			case T_FREESEL:
			case T_SELECT:
			case T_TEXT:
				A.transparent = i;
				if (A.text.active)
					text_render();
				break;
			case T_ERASER: A.eraser = i; break;
			case T_MAGNIFY: set_zoom(mag_levels[i], A.scrollx / A.zoom, A.scrolly / A.zoom); break;
			case T_BRUSH: A.brush = i; break;
			case T_AIRBRUSH: A.airbrush = i; break;
			case T_LINE:
			case T_CURVE: A.linew = i + 1; break;
			default: A.fillmode = i; break;
			}
		}
		return;
	}
	if (A.colorbox.h && rect_has(A.colorbox, e->x, e->y)) {
		for (int i = 0; i < 28; i++) {
			if (!rect_has(swatch_rect(i), e->x, e->y))
				continue;
			int dbl = e->time - A.last_press < DBLCLICK_MS && abs(e->x - A.last_press_x) < 4 &&
			          abs(e->y - A.last_press_y) < 4;
			A.last_press = e->time;
			A.last_press_x = e->x;
			A.last_press_y = e->y;
			if (e->button == Button1) {
				A.fg = A.pal[i];
				A.pal_sel = i;
				if (dbl) {
					A.last_press = 0;
					redraw();
					edit_palette_color(i);
				}
			} else if (e->button == Button3) {
				A.bg = A.pal[i];
			}
			if (A.text.active)
				text_render();
		}
		return;
	}
	if (A.has_hsb && rect_has(A.hsb, e->x, e->y) && e->button == Button1) {
		scrollbar_press(0, e->x, e->y);
		return;
	}
	if (A.has_vsb && rect_has(A.vsb, e->x, e->y) && e->button == Button1) {
		scrollbar_press(1, e->x, e->y);
		return;
	}
	if (rect_has(A.view, e->x, e->y) && (e->button == Button1 || e->button == Button3))
		canvas_press(e);
}

static void on_motion(int x, int y, unsigned state)
{
	A.mx = x;
	A.my = y;
	A.hover = rect_has(A.view, x, y) && !rect_has(A.textbar, x, y) && !A.viewbmp;
	to_image(x, y, &A.hix, &A.hiy);
	if (A.npop) {
		menu_motion(x, y);
		return;
	}
	int m = menubar_at(x, y, NULL);
	A.menu_hot = m;
	if (A.drag == DRAG_HSB || A.drag == DRAG_VSB) {
		scrollbar_drag(x, y);
		return;
	}
	if (A.drag == DRAG_FONTBAR) {
		A.fontbar_x = x - A.grab_x - A.work.x;
		A.fontbar_y = y - A.grab_y - A.work.y;
		layout();
		return;
	}
	if (A.drag != DRAG_NONE) {
		canvas_motion(x, y, state);
		return;
	}
	A.status_text = NULL;
	A.tip_tool = 0;
	if (A.toolbox.w && rect_has(A.toolbox, x, y)) {
		for (int t = 0; t < NTOOLS; t++) {
			if (rect_has(tool_button(t), x, y)) {
				A.status_text = tool_help[t];
				A.tip_tool = t + 1;
			}
		}
	}
}

static void on_release(XButtonEvent *e)
{
	A.last_time = e->time;
	if (A.npop) {
		for (int l = A.npop - 1; l >= 0; l--) {
			int i = popup_item_at(l, e->x, e->y);
			if (i >= 0) {
				activate_item(l, i);
				return;
			}
		}
		return;
	}
	if (A.tool_down) {
		int t = A.tool_down - 1;
		A.tool_down = 0;
		if (rect_has(tool_button(t), e->x, e->y))
			set_tool(t);
		return;
	}
	if (A.drag == DRAG_HSB || A.drag == DRAG_VSB || A.drag == DRAG_FONTBAR) {
		A.drag = DRAG_NONE;
		return;
	}
	if (A.drag != DRAG_NONE && e->button == (unsigned)A.drag_btn)
		canvas_release(e);
}

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

/* [ and ]: one step thinner or thicker in the current tool's size options */
static void step_size(int d)
{
	switch (A.tool) {
	case T_ERASER: A.eraser = clampi(A.eraser + d, 0, 3); break;
	case T_AIRBRUSH: A.airbrush = clampi(A.airbrush + d, 0, 2); break;
	case T_BRUSH: {
		/* each row holds one shape, largest first */
		int row = A.brush / 3, col = clampi(A.brush % 3 - d, 0, 2);
		A.brush = row * 3 + col;
		break;
	}
	case T_LINE:
	case T_CURVE:
	case T_RECT:
	case T_POLYGON:
	case T_ELLIPSE:
	case T_RRECT:
		A.linew = clampi(A.linew + d, 1, 5);
		if (A.poly_active)
			poly_preview();
		break;
	}
}

/* Single keys without Ctrl: tools, sizes and colors. ks is the unshifted keysym. */
static int tool_key(KeySym ks, int shift)
{
	/* Shift picks a key's second tool; on a key with one tool it is ignored. */
	int t = -1;
	for (int i = 0; i < NTOOLS; i++)
		if (tool_keys[i].ks == ks && (tool_keys[i].shift == shift || (t < 0 && !tool_keys[i].shift)))
			t = i;
	switch (ks) {
	case XK_bracketleft: step_size(-1); return 1;
	case XK_bracketright: step_size(1); return 1;
	case XK_x: {
		uint32_t c = A.fg;
		A.fg = A.bg;
		A.bg = c;
		return 1;
	}
	case XK_d:
		A.fg = 0x000000;
		A.bg = 0xFFFFFF;
		return 1;
	}
	if (t >= 0) {
		set_tool(t);
		return 1;
	}
	if (ks >= XK_0 && ks <= XK_9) {
		/* palette slots of black, white, red, green, blue, yellow, cyan,
		   magenta, gray and orange, for keys 1-9 and 0 */
		static const int digit_color[10] = { 0, 14, 16, 18, 20, 17, 19, 21, 1, 27 };
		int i = digit_color[ks == XK_0 ? 9 : ks - XK_1];
		if (shift) {
			A.bg = A.pal[i];
		} else {
			A.fg = A.pal[i];
			A.pal_sel = i;
		}
		return 1;
	}
	return 0;
}

static void on_key(XKeyEvent *e)
{
	char txt[16];
	KeySym ks;
	int n = XLookupString(e, txt, sizeof txt, &ks, NULL);
	int ctrl = e->state & ControlMask, alt = e->state & Mod1Mask, shift = e->state & ShiftMask;
	A.last_time = e->time;
	if (A.viewbmp) {
		A.viewbmp = 0;
		return;
	}
	if (A.npop) {
		menu_key(ks, txt, n);
		return;
	}
	/* While a mouse button draws, moves or resizes something, the only key
	 * is Esc to cancel: a command now would change the picture or the undo
	 * history under the drag, which then restores from a base that is gone. */
	if (A.drag != DRAG_NONE) {
		if (ks == XK_Escape)
			tool_cancel();
		return;
	}
	if (alt && ks == XK_F4) {
		do_cmd(CMD_EXIT);
		return;
	}
	if (alt && n == 1) {
		char c = (char)tolower((unsigned char)txt[0]);
		for (int i = 0; i < NMENUS; i++) {
			const char *a = strchr(menubar[i].label, '&');
			if (a && tolower((unsigned char)a[1]) == c) {
				open_menu(i, 1);
				return;
			}
		}
		return;
	}
	if (ks == XK_F10) {
		open_menu(0, 1);
		return;
	}
	if (ctrl) {
		KeySym k = XLookupKeysym(e, 0);
		switch (k) {
		case XK_n: do_cmd(shift ? CMD_CLEARIMG : CMD_NEW); return;
		case XK_o: do_cmd(CMD_OPEN); return;
		case XK_s: do_cmd(CMD_SAVE); return;
		case XK_z: do_cmd(CMD_UNDO); return;
		case XK_y: do_cmd(CMD_REDO); return;
		case XK_x: do_cmd(CMD_CUT); return;
		case XK_c: do_cmd(CMD_COPY); return;
		case XK_v: do_cmd(CMD_PASTE); return;
		case XK_a: do_cmd(CMD_SELALL); return;
		case XK_t: do_cmd(CMD_VTOOLS); return;
		case XK_l: do_cmd(CMD_VCOLORS); return;
		case XK_g: do_cmd(CMD_GRID); return;
		case XK_f: do_cmd(CMD_VIEWBMP); return;
		case XK_r: do_cmd(CMD_FLIP); return;
		case XK_w: do_cmd(CMD_STRETCH); return;
		case XK_i: do_cmd(CMD_INVERT); return;
		case XK_e: do_cmd(CMD_ATTR); return;
		case XK_Prior: do_cmd(CMD_ZNORMAL); return;
		case XK_Next: do_cmd(CMD_ZLARGE); return;
		case XK_equal:
		case XK_plus:
		case XK_KP_Add: do_cmd(CMD_ZIN); return;
		case XK_minus:
		case XK_KP_Subtract: do_cmd(CMD_ZOUT); return;
		case XK_q: do_cmd(CMD_EXIT); return;
		}
		return;
	}
	if (ks == XK_F4) {
		do_cmd(CMD_REDO);
		return;
	}
	if (A.text.active) {
		text_key(ks, txt, n);
		return;
	}
	if (ks == XK_Escape) {
		/* Esc cancels a drawing, as the help says, also between the
		 * clicks of a polygon or curve. */
		if (A.poly_active) {
			A.poly_active = 0;
			A.npoly = 0;
			drop_undo();
		} else if (A.curve_stage) {
			A.curve_stage = 0;
			drop_undo();
		} else if (A.sel.active)
			sel_commit();
		return;
	}
	if (ks == XK_Delete) {
		do_cmd(CMD_CLEARSEL);
		return;
	}
	if (!alt && tool_key(XLookupKeysym(e, 0), shift))
		return;
	if (A.sel.active && (ks == XK_Left || ks == XK_Right || ks == XK_Up || ks == XK_Down) &&
	    sel_lift(1)) {
		A.sel.x += ks == XK_Left ? -1 : ks == XK_Right ? 1 : 0;
		A.sel.y += ks == XK_Up ? -1 : ks == XK_Down ? 1 : 0;
	}
}

static void resize_back(int w, int h)
{
	if (w == A.ww && h == A.wh && A.back)
		return;
	A.ww = w;
	A.wh = h;
	if (A.back)
		XFreePixmap(X.dpy, A.back);
	A.back = XCreatePixmap(X.dpy, A.win, w, h, X.depth);
	layout();
}

void app_background_event(XEvent *ev)
{
	switch (ev->type) {
	case Expose:
		if (ev->xexpose.window == A.win && ev->xexpose.count == 0)
			redraw();
		break;
	case ConfigureNotify:
		if (ev->xconfigure.window == A.win) {
			resize_back(ev->xconfigure.width, ev->xconfigure.height);
			redraw();
		}
		break;
	case SelectionRequest:
		on_selection_request(&ev->xselectionrequest);
		break;
	case SelectionClear:
		if (ev->xselectionclear.selection == X.clipboard)
			A.clip_owned = 0;
		break;
	case PropertyNotify:
	case DestroyNotify:
		incr_event(ev);
		break;
	}
}

static void handle(XEvent *ev)
{
	switch (ev->type) {
	case ButtonPress:
		on_press(&ev->xbutton);
		break;
	case ButtonRelease:
		on_release(&ev->xbutton);
		break;
	case MotionNotify: {
		/* Motion piled up while Paint was busy is skipped to the latest,
		 * except in a freehand stroke, which must pass through every
		 * point or it cuts corners. */
		XEvent next;
		while (!freehand_stroke() && XPending(X.dpy)) {
			XPeekEvent(X.dpy, &next);
			if (next.type != MotionNotify || next.xmotion.window != A.win)
				break;
			XNextEvent(X.dpy, ev);
		}
		int tip = A.tip_tool, hot = A.menu_hot;
		on_motion(ev->xmotion.x, ev->xmotion.y, ev->xmotion.state);
		A.partial = !A.npop && tip == A.tip_tool && hot == A.menu_hot && A.drag != DRAG_FONTBAR &&
		            !(A.toolbox.w && rect_has(A.toolbox, ev->xmotion.x, ev->xmotion.y));
		break;
	}
	case LeaveNotify:
		A.hover = 0;
		A.tip_tool = 0;
		A.menu_hot = -1;
		break;
	case KeyPress:
		on_key(&ev->xkey);
		break;
	case ClientMessage:
		if ((Atom)ev->xclient.data.l[0] == X.wm_delete)
			do_cmd(CMD_EXIT);
		break;
	default:
		app_background_event(ev);
		return;
	}
	update_cursor();
}

static void usage(void)
{
	fprintf(stderr, "usage: mspaint [-name NAME] [FILE]\n");
	exit(2);
}

int main(int argc, char **argv)
{
	/* -name sets the instance name in WM_CLASS, as for other X programs;
	 * the picture to open is the first argument that is not an option. */
	char *name = "mspaint";
	const char *file = NULL;
	for (int i = 1; i < argc; i++) {
		if (!strcmp(argv[i], "-name")) {
			if (++i == argc)
				usage();
			name = argv[i];
		} else if (!strcmp(argv[i], "--")) {
			if (!file && i + 1 < argc)
				file = argv[i + 1];
			break;
		} else if (argv[i][0] == '-' && argv[i][1]) {
			usage();
		} else if (!file) {
			file = argv[i];
		}
	}

	errno = 0;
	X.dpy = XOpenDisplay(NULL);
	if (!X.dpy) {
		int e = errno;
		fprintf(stderr, "mspaint: cannot open display \"%s\"%s%s\n", XDisplayName(NULL),
		        e ? ": " : "", e ? strerror(e) : "");
		return 1;
	}
	ui_init_ctx();
	const char *seed = getenv("MSPAINT_SEED");
	srand(seed ? (unsigned)strtoul(seed, NULL, 10) : (unsigned)time(NULL));

	A.img = img_new(DEFAULT_W, DEFAULT_H, 0xFFFFFF);
	if (!A.img.px) {
		fprintf(stderr, "mspaint: not enough memory\n");
		return 1;
	}
	memcpy(A.pal, default_palette, sizeof A.pal);
	for (int i = 0; i < 16; i++)
		A.custom[i] = 0xFFFFFF;
	A.fg = 0x000000;
	A.bg = 0xFFFFFF;
	A.tool = A.prev_tool = T_PENCIL;
	A.brush = 1;
	A.eraser = 1;
	A.linew = 1;
	A.zoom = 1;
	A.show_tools = A.show_colors = A.show_status = A.show_text = 1;
	A.menu_top = A.menu_hot = -1;
	A.fontbar_x = 120;
	A.fontbar_y = 8;

	int w = 640, h = 520;
	XSetWindowAttributes swa;
	swa.background_pixel = pix(C_FACE);
	swa.border_pixel = 0;
	swa.colormap = X.cmap;
	swa.bit_gravity = NorthWestGravity;
	swa.event_mask = ExposureMask | KeyPressMask | ButtonPressMask | ButtonReleaseMask |
	                 PointerMotionMask | StructureNotifyMask | LeaveWindowMask | PropertyChangeMask;
	A.win = XCreateWindow(X.dpy, RootWindow(X.dpy, X.screen), 0, 0, w, h, 0, X.depth, InputOutput,
	                      X.visual, CWBackPixel | CWBorderPixel | CWColormap | CWEventMask | CWBitGravity,
	                      &swa);
	XSizeHints *sh = XAllocSizeHints();
	sh->flags = PMinSize;
	sh->min_width = 320;
	sh->min_height = 330;
	XSetWMNormalHints(X.dpy, A.win, sh);
	XFree(sh);
	XWMHints *wmh = XAllocWMHints();
	wmh->flags = InputHint | StateHint;
	wmh->input = True;
	wmh->initial_state = NormalState;
	XSetWMHints(X.dpy, A.win, wmh);
	XFree(wmh);
	XClassHint ch = { name, "Mspaint" };
	XSetClassHint(X.dpy, A.win, &ch);
	XSetWMProtocols(X.dpy, A.win, &X.wm_delete, 1);
	A.gc = XCreateGC(X.dpy, A.win, 0, NULL);
	XSetGraphicsExposures(X.dpy, A.gc, False);
	dlg_init(A.win);
	make_cursors();
	find_families();
	load_text_font();
	resize_back(w, h);
	set_title();

	if (file)
		load_file(file);

	XMapWindow(X.dpy, A.win);
	long next_tick = 0;
	while (!A.quit) {
		XEvent ev;
		int airbrush = A.drag == DRAG_TOOL && A.tool == T_AIRBRUSH;
		if (airbrush) {
			long t = now_ms();
			if (t >= next_tick) {
				airbrush_tick();
				next_tick = t + AIRBRUSH_MS;
				redraw_canvas();
			}
			if (!wait_event(&ev, (int)(next_tick - now_ms())))
				continue;
		} else {
			XNextEvent(X.dpy, &ev);
		}
		A.partial = 0;
		handle(&ev);
		if (!XPending(X.dpy)) {
			if (A.partial)
				redraw_canvas();
			else
				redraw();
		}
	}
	XCloseDisplay(X.dpy);
	return 0;
}
