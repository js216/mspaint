#include <ctype.h>
#include <dirent.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#include <X11/Xatom.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>

#include "paint.h"

enum { W_LABEL, W_EDIT, W_RADIO, W_CHECK, W_BUTTON, W_GROUP, W_LIST, W_CUSTOM };
enum { WF_DEFAULT = 1, WF_DISABLED = 2, WF_NUMERIC = 4, WF_SIGNED = 8, WF_DECIMAL = 16 };
enum { EV_CHANGED, EV_ACTIVATE, EV_BUTTON };

#define MAXW 48
#define LIST_ITEM_H 16

typedef struct Dialog Dialog;
typedef struct Widget Widget;

struct Widget {
	int type, x, y, w, h;
	const char *text;
	int id, group, value, flags;
	char buf[PATH_MAX];
	int selall;
	char **items;
	int *kinds;
	int nitems, top;
	void (*draw)(Dialog *d, Widget *w);
	void (*click)(Dialog *d, Widget *w, int x, int y);
};

struct Dialog {
	const char *title;
	int w, h;
	Widget ws[MAXW];
	int n, focus;
	Window win;
	Pixmap back;
	GC gc;
	int done, result, pressed, pressed_in;
	int (*notify)(Dialog *d, Widget *w, int ev);
	void *user;
	Time last_click;
	int last_item;
	int sb_drag, sb_grab;
};

static Window owner;
static Dialog *stack[8];
static int nstack;

void dlg_init(Window w)
{
	owner = w;
}

/* Gives w the input focus if it can take it: only a viewable window can,
 * and the main window is not yet mapped while a picture named on the
 * command line loads, nor is a dialog whose frame the window manager has
 * not mapped yet (ui_x_error covers the window being unmapped after this
 * check). Returns whether the focus was set. */
static int take_focus(Window w)
{
	XWindowAttributes wa;
	if (!w || !XGetWindowAttributes(X.dpy, w, &wa) || wa.map_state != IsViewable)
		return 0;
	XSetInputFocus(X.dpy, w, RevertToParent, CurrentTime);
	return 1;
}

/* The number in an edit box, clamped to lo..hi. Unlike atoi, a number too
 * big for an int is defined: it is clamped too. */
static long edit_value(const Widget *w, long lo, long hi)
{
	long v = strtol(w->buf, NULL, 10);
	return v < lo ? lo : v > hi ? hi : v;
}

static Widget *add(Dialog *d, int type, int x, int y, int w, int h, const char *text)
{
	Widget *wd = &d->ws[d->n++];
	memset(wd, 0, sizeof *wd);
	wd->type = type;
	wd->x = x;
	wd->y = y;
	wd->w = w;
	wd->h = h;
	wd->text = text;
	return wd;
}

static Widget *add_button(Dialog *d, int x, int y, const char *text, int id, int flags)
{
	Widget *w = add(d, W_BUTTON, x, y, 75, 23, text);
	w->id = id;
	w->flags = flags;
	return w;
}

static Widget *add_edit(Dialog *d, int x, int y, int w, const char *text, int flags)
{
	Widget *wd = add(d, W_EDIT, x, y, w, 21, NULL);
	snprintf(wd->buf, sizeof wd->buf, "%s", text);
	wd->flags = flags;
	return wd;
}

static Widget *add_radio(Dialog *d, int x, int y, int w, const char *text, int group, int on)
{
	Widget *wd = add(d, W_RADIO, x, y, w, 16, text);
	wd->group = group;
	wd->value = on;
	return wd;
}

static int focusable(const Widget *w)
{
	if (w->flags & WF_DISABLED)
		return 0;
	if (w->type == W_RADIO)
		return w->value;
	return w->type == W_EDIT || w->type == W_BUTTON || w->type == W_LIST ||
	       w->type == W_CHECK;
}

/* ---- drawing ---- */

static const char *const radio_art[16] = {
	"....gggg....",
	"..ggkkkkgg..",
	".gkkwwwwkkw.",
	".gkwwwwwwlw.",
	"gkwwwwwwwwlw",
	"gkwwwwwwwwlw",
	"gkwwwwwwwwlw",
	"gkwwwwwwwwlw",
	".gkwwwwwwlw.",
	".wllwwwwllw.",
	"..wwllllww..",
	"....wwww....",
};

static void draw_widget(Dialog *d, Widget *w, int idx)
{
	Drawable p = d->back;
	GC gc = d->gc;
	int fh = ui_font_height();
	int focused = idx == d->focus;
	int disabled = w->flags & WF_DISABLED;

	switch (w->type) {
	case W_LABEL:
		if (w->text) {
			const char *s = w->text;
			int y = w->y;
			while (*s) {
				const char *e = strchr(s, '\n');
				size_t n = e ? (size_t)(e - s) : strlen(s);
				char line[512];
				if (n >= sizeof line)
					n = sizeof line - 1;
				memcpy(line, s, n);
				line[n] = 0;
				if (disabled)
					ui_label_disabled(p, gc, X.font, w->x, y, line);
				else
					ui_label(p, gc, X.font, w->x, y, line, C_DARK, 1);
				y += fh + 1;
				s += n;
				if (*s == '\n')
					s++;
			}
		}
		break;
	case W_GROUP: {
		int ty = w->y + fh / 2;
		ui_rect(p, gc, w->x, ty, w->w - 1, w->h - (ty - w->y) - 1, C_SHADOW);
		ui_rect(p, gc, w->x + 1, ty + 1, w->w - 1, w->h - (ty - w->y) - 1, C_HILITE);
		if (w->text) {
			int tw = ui_label_width(X.font, w->text);
			ui_fill(p, gc, w->x + 6, w->y, tw + 4, fh, C_FACE);
			ui_label(p, gc, X.font, w->x + 8, w->y, w->text, C_DARK, 1);
		}
		break;
	}
	case W_EDIT: {
		ui_fill(p, gc, w->x, w->y, w->w, w->h, disabled ? C_FACE : 0xFFFFFF);
		ui_sunken(p, gc, w->x, w->y, w->w, w->h);
		int tx = w->x + 4, ty = w->y + (w->h - fh) / 2;
		const char *s = w->buf;
		int tw = ui_text_width(X.font, s);
		/* Show the end of a text too long for the box; one pass, as
		 * measuring each tail anew made long names quadratic to type. */
		while (tw > w->w - 10 && *s)
			tw -= ui_text_nwidth(X.font, s++, 1);
		if (focused && w->selall && *s) {
			ui_fill(p, gc, tx, ty, tw, fh, C_SELBG);
			ui_text(p, gc, X.font, tx, ty, s, C_SELFG);
		} else {
			ui_text(p, gc, X.font, tx, ty, s, disabled ? C_SHADOW : C_DARK);
			if (focused)
				ui_vline(p, gc, tx + tw, ty, ty + fh - 1, C_DARK);
		}
		break;
	}
	case W_RADIO:
	case W_CHECK: {
		int by = w->y + (w->h - 12) / 2;
		if (w->type == W_RADIO) {
			ui_icon(p, gc, w->x, by, radio_art);
			if (w->value) {
				uint32_t c = disabled ? C_SHADOW : C_DARK;
				ui_hline(p, gc, w->x + 5, w->x + 6, by + 4, c);
				ui_hline(p, gc, w->x + 4, w->x + 7, by + 5, c);
				ui_hline(p, gc, w->x + 4, w->x + 7, by + 6, c);
				ui_hline(p, gc, w->x + 5, w->x + 6, by + 7, c);
			}
		} else {
			by = w->y + (w->h - 13) / 2;
			ui_fill(p, gc, w->x, by, 13, 13, disabled ? C_FACE : 0xFFFFFF);
			ui_sunken(p, gc, w->x, by, 13, 13);
			if (w->value)
				ui_check(p, gc, w->x + 3, by + 1, disabled ? C_SHADOW : C_DARK);
		}
		int tx = w->x + 18, ty = w->y + (w->h - fh) / 2;
		if (disabled)
			ui_label_disabled(p, gc, X.font, tx, ty, w->text);
		else
			ui_label(p, gc, X.font, tx, ty, w->text, C_DARK, 1);
		if (focused)
			ui_focus_rect(p, gc, tx - 2, ty - 1, ui_label_width(X.font, w->text) + 4, fh + 2);
		break;
	}
	case W_BUTTON: {
		int down = d->pressed == idx && d->pressed_in;
		int x = w->x, y = w->y, ww = w->w, hh = w->h;
		ui_fill(p, gc, x, y, ww, hh, C_FACE);
		int bold = focused || ((w->flags & WF_DEFAULT) && !(d->focus >= 0 && d->ws[d->focus].type == W_BUTTON));
		if (bold) {
			ui_rect(p, gc, x, y, ww, hh, C_DARK);
			x++;
			y++;
			ww -= 2;
			hh -= 2;
		}
		if (down)
			ui_rect(p, gc, x, y, ww, hh, C_SHADOW);
		else
			ui_raised(p, gc, x, y, ww, hh);
		int tw = ui_label_width(X.font, w->text);
		int tx = w->x + (w->w - tw) / 2 + down, ty = w->y + (w->h - fh) / 2 + down;
		if (disabled)
			ui_label_disabled(p, gc, X.font, tx, ty, w->text);
		else
			ui_label(p, gc, X.font, tx, ty, w->text, C_DARK, 1);
		if (focused)
			ui_focus_rect(p, gc, w->x + 4, w->y + 4, w->w - 8, w->h - 8);
		break;
	}
	case W_LIST: {
		ui_fill(p, gc, w->x, w->y, w->w, w->h, 0xFFFFFF);
		ui_sunken(p, gc, w->x, w->y, w->w, w->h);
		int rows = (w->h - 4) / LIST_ITEM_H;
		int sbw = w->nitems > rows ? 16 : 0;
		for (int i = 0; i < rows && w->top + i < w->nitems; i++) {
			int k = w->top + i, y = w->y + 2 + i * LIST_ITEM_H;
			int tx = w->x + 4;
			if (w->kinds) {
				ui_icon(p, gc, tx, y, w->kinds[k] ? icon_folder : icon_bmpfile);
				tx += 20;
			}
			int tw = ui_text_width(X.font, w->items[k]);
			int ty = y + (LIST_ITEM_H - fh) / 2;
			if (k == w->value) {
				ui_fill(p, gc, tx - 1, ty, tw + 2, fh, focused ? C_SELBG : C_FACE);
				ui_text(p, gc, X.font, tx, ty, w->items[k], focused ? C_SELFG : C_DARK);
				if (focused)
					ui_focus_rect(p, gc, tx - 1, ty, tw + 2, fh);
			} else {
				ui_text(p, gc, X.font, tx, ty, w->items[k], C_DARK);
			}
		}
		if (sbw) {
			Rect r = { w->x + w->w - 2 - sbw, w->y + 2, sbw, w->h - 4 };
			ui_scrollbar(p, gc, r, 1, w->top, rows, w->nitems, 0);
		}
		break;
	}
	case W_CUSTOM:
		if (w->draw)
			w->draw(d, w);
		break;
	}
}

static void redraw(Dialog *d)
{
	ui_fill(d->back, d->gc, 0, 0, d->w, d->h, C_FACE);
	for (int i = 0; i < d->n; i++)
		draw_widget(d, &d->ws[i], i);
	XCopyArea(X.dpy, d->back, d->win, d->gc, 0, 0, d->w, d->h, 0, 0);
	XFlush(X.dpy);
}

/* ---- event handling ---- */

static void set_focus(Dialog *d, int i)
{
	if (d->focus >= 0 && d->ws[d->focus].type == W_EDIT)
		d->ws[d->focus].selall = 0;
	d->focus = i;
	if (i >= 0 && d->ws[i].type == W_EDIT)
		d->ws[i].selall = 1;
}

static void cycle_focus(Dialog *d, int dir)
{
	for (int k = 1; k <= d->n; k++) {
		int i = ((d->focus + dir * k) % d->n + d->n) % d->n;
		if (focusable(&d->ws[i])) {
			set_focus(d, i);
			return;
		}
	}
}

static void select_radio(Dialog *d, Widget *w)
{
	for (int i = 0; i < d->n; i++)
		if (d->ws[i].type == W_RADIO && d->ws[i].group == w->group)
			d->ws[i].value = 0;
	w->value = 1;
	if (d->notify)
		d->notify(d, w, EV_CHANGED);
}

static void activate_button(Dialog *d, Widget *w)
{
	if (w->flags & WF_DISABLED)
		return;
	if (d->notify && d->notify(d, w, EV_BUTTON))
		return;
	if (w->id) {
		d->result = w->id;
		d->done = 1;
	}
}

static void list_ensure_visible(Widget *w)
{
	int rows = (w->h - 4) / LIST_ITEM_H;
	if (w->value < w->top)
		w->top = w->value;
	if (w->value >= w->top + rows)
		w->top = w->value - rows + 1;
	if (w->top > w->nitems - rows)
		w->top = w->nitems - rows;
	if (w->top < 0)
		w->top = 0;
}

static void list_scroll(Widget *w, int delta)
{
	int rows = (w->h - 4) / LIST_ITEM_H;
	w->top += delta;
	if (w->top > w->nitems - rows)
		w->top = w->nitems - rows;
	if (w->top < 0)
		w->top = 0;
}

static void list_select(Dialog *d, Widget *w, int k)
{
	if (k < 0 || k >= w->nitems)
		return;
	w->value = k;
	list_ensure_visible(w);
	if (d->notify)
		d->notify(d, w, EV_CHANGED);
}

static void edit_key(Dialog *d, Widget *w, KeySym ks, const char *txt, int n)
{
	size_t len = strlen(w->buf);
	if (ks == XK_BackSpace) {
		if (w->selall)
			w->buf[0] = 0;
		else if (len)
			w->buf[len - 1] = 0;
		w->selall = 0;
	} else if (n == 1 && (unsigned char)txt[0] >= 32 && txt[0] != 127) {
		char c = txt[0];
		if (w->flags & WF_NUMERIC) {
			int ok = isdigit((unsigned char)c) || ((w->flags & WF_SIGNED) && c == '-') ||
			         ((w->flags & WF_DECIMAL) && c == '.');
			if (!ok)
				return;
		}
		if (w->selall) {
			w->buf[0] = 0;
			len = 0;
		}
		w->selall = 0;
		if (len + 1 < sizeof w->buf) {
			w->buf[len] = c;
			w->buf[len + 1] = 0;
		}
	} else {
		return;
	}
	if (d->notify)
		d->notify(d, w, EV_CHANGED);
}

static int widget_at(Dialog *d, int x, int y)
{
	for (int i = d->n - 1; i >= 0; i--) {
		Widget *w = &d->ws[i];
		if (w->type == W_GROUP || ((w->type == W_LABEL || w->type == W_CUSTOM) && !w->click))
			continue;
		int ww = w->w;
		if (w->type == W_RADIO || w->type == W_CHECK)
			ww = 18 + ui_label_width(X.font, w->text) + 4;
		if (x >= w->x && y >= w->y && x < w->x + ww && y < w->y + w->h)
			return i;
	}
	return -1;
}

static void on_press(Dialog *d, XButtonEvent *e)
{
	int i = widget_at(d, e->x, e->y);
	if (i < 0)
		return;
	Widget *w = &d->ws[i];
	if (w->flags & WF_DISABLED)
		return;
	if (w->type == W_LIST && (e->button == Button4 || e->button == Button5)) {
		list_scroll(w, e->button == Button4 ? -3 : 3);
		return;
	}
	if (e->button != Button1)
		return;
	switch (w->type) {
	case W_BUTTON:
		set_focus(d, i);
		d->pressed = i;
		d->pressed_in = 1;
		break;
	case W_RADIO:
		set_focus(d, i);
		select_radio(d, w);
		break;
	case W_CHECK:
		set_focus(d, i);
		w->value = !w->value;
		if (d->notify)
			d->notify(d, w, EV_CHANGED);
		break;
	case W_EDIT:
		set_focus(d, i);
		w->selall = 0;
		break;
	case W_LIST: {
		set_focus(d, i);
		int rows = (w->h - 4) / LIST_ITEM_H;
		if (w->nitems > rows && e->x >= w->x + w->w - 18) {
			Rect r = { w->x + w->w - 18, w->y + 2, 16, w->h - 4 };
			int tp, tl;
			int ry = e->y - r.y;
			if (ry < 16)
				list_scroll(w, -1);
			else if (ry >= r.h - 16)
				list_scroll(w, 1);
			else if (ui_scroll_thumb(r, 1, w->top, rows, w->nitems, &tp, &tl)) {
				if (ry < tp)
					list_scroll(w, -rows);
				else if (ry >= tp + tl)
					list_scroll(w, rows);
				else {
					d->sb_drag = i + 1;
					d->sb_grab = ry - tp;
				}
			}
			break;
		}
		int k = w->top + (e->y - w->y - 2) / LIST_ITEM_H;
		if (k >= w->nitems)
			break;
		int dbl = k == d->last_item && e->time - d->last_click < 400;
		d->last_click = e->time;
		d->last_item = k;
		list_select(d, w, k);
		if (dbl && d->notify) {
			d->last_item = -1;
			d->notify(d, w, EV_ACTIVATE);
		}
		break;
	}
	case W_CUSTOM:
	case W_LABEL:
		if (w->click)
			w->click(d, w, e->x - w->x, e->y - w->y);
		break;
	}
}

static void on_motion(Dialog *d, XMotionEvent *e)
{
	if (d->sb_drag) {
		Widget *w = &d->ws[d->sb_drag - 1];
		int rows = (w->h - 4) / LIST_ITEM_H;
		Rect r = { w->x + w->w - 18, w->y + 2, 16, w->h - 4 };
		int tp, tl;
		if (ui_scroll_thumb(r, 1, w->top, rows, w->nitems, &tp, &tl)) {
			int track = r.h - 32 - tl;
			int pos = e->y - r.y - d->sb_grab - 16;
			if (track > 0) {
				w->top = (int)((long long)pos * (w->nitems - rows) / track);
				list_scroll(w, 0);
			}
		}
		return;
	}
	if (d->pressed >= 0) {
		Widget *w = &d->ws[d->pressed];
		d->pressed_in = e->x >= w->x && e->y >= w->y && e->x < w->x + w->w && e->y < w->y + w->h;
	}
}

static void on_release(Dialog *d, XButtonEvent *e)
{
	(void)e;
	d->sb_drag = 0;
	if (d->pressed >= 0) {
		int i = d->pressed, in = d->pressed_in;
		d->pressed = -1;
		if (in)
			activate_button(d, &d->ws[i]);
	}
}

static Widget *find_default(Dialog *d)
{
	for (int i = 0; i < d->n; i++)
		if (d->ws[i].type == W_BUTTON && (d->ws[i].flags & WF_DEFAULT))
			return &d->ws[i];
	return NULL;
}

static Widget *find_id(Dialog *d, int id)
{
	for (int i = 0; i < d->n; i++)
		if (d->ws[i].type == W_BUTTON && d->ws[i].id == id)
			return &d->ws[i];
	return NULL;
}

/* Alt+letter or a bare letter (when no edit is focused) triggers the widget
 * whose label has that mnemonic. */
static int mnemonic(Dialog *d, char c)
{
	c = (char)tolower((unsigned char)c);
	for (int i = 0; i < d->n; i++) {
		Widget *w = &d->ws[i];
		const char *a = w->text ? strchr(w->text, '&') : NULL;
		if (!a || tolower((unsigned char)a[1]) != c || (w->flags & WF_DISABLED))
			continue;
		if (w->type == W_BUTTON) {
			set_focus(d, i);
			activate_button(d, w);
		} else if (w->type == W_RADIO) {
			set_focus(d, i);
			select_radio(d, w);
		} else if (w->type == W_CHECK) {
			set_focus(d, i);
			w->value = !w->value;
		} else if (w->type == W_LABEL && i + 1 < d->n && focusable(&d->ws[i + 1])) {
			set_focus(d, i + 1);
		} else {
			continue;
		}
		return 1;
	}
	return 0;
}

static void on_key(Dialog *d, XKeyEvent *e)
{
	char txt[8];
	KeySym ks;
	int n = XLookupString(e, txt, sizeof txt, &ks, NULL);
	Widget *f = d->focus >= 0 ? &d->ws[d->focus] : NULL;

	if (ks == XK_Escape) {
		Widget *c = find_id(d, ID_CANCEL);
		if (c)
			activate_button(d, c);
		else {
			d->result = ID_CANCEL;
			d->done = 1;
		}
		return;
	}
	if (ks == XK_Tab || ks == XK_ISO_Left_Tab) {
		cycle_focus(d, (e->state & ShiftMask) || ks == XK_ISO_Left_Tab ? -1 : 1);
		return;
	}
	if (ks == XK_Return || ks == XK_KP_Enter) {
		if (f && f->type == W_BUTTON)
			activate_button(d, f);
		else if (f && f->type == W_LIST && d->notify && d->notify(d, f, EV_ACTIVATE))
			;
		else {
			Widget *def = find_default(d);
			if (def)
				activate_button(d, def);
		}
		return;
	}
	if (f && f->type == W_BUTTON && ks == XK_space) {
		activate_button(d, f);
		return;
	}
	if (f && f->type == W_CHECK && ks == XK_space) {
		f->value = !f->value;
		return;
	}
	if (f && f->type == W_LIST) {
		int rows = (f->h - 4) / LIST_ITEM_H;
		switch (ks) {
		case XK_Up: list_select(d, f, f->value - 1); return;
		case XK_Down: list_select(d, f, f->value + 1); return;
		case XK_Page_Up: list_select(d, f, f->value - rows > 0 ? f->value - rows : 0); return;
		case XK_Page_Down:
			list_select(d, f, f->value + rows < f->nitems ? f->value + rows : f->nitems - 1);
			return;
		case XK_Home: list_select(d, f, 0); return;
		case XK_End: list_select(d, f, f->nitems - 1); return;
		case XK_BackSpace:
			if (d->notify) {
				f->value = 0;
				d->notify(d, f, EV_ACTIVATE);
			}
			return;
		}
	}
	if (f && f->type == W_RADIO && (ks == XK_Up || ks == XK_Down || ks == XK_Left || ks == XK_Right)) {
		int dir = ks == XK_Up || ks == XK_Left ? -1 : 1;
		for (int k = 1; k < d->n; k++) {
			int i = ((d->focus + dir * k) % d->n + d->n) % d->n;
			Widget *w = &d->ws[i];
			if (w->type == W_RADIO && w->group == f->group && !(w->flags & WF_DISABLED)) {
				set_focus(d, i);
				select_radio(d, w);
				break;
			}
		}
		return;
	}
	if (f && f->type == W_EDIT && !(e->state & Mod1Mask)) {
		edit_key(d, f, ks, txt, n);
		return;
	}
	if (n == 1 && isalnum((unsigned char)txt[0]))
		mnemonic(d, txt[0]);
}

static void center_window(int w, int h, int *x, int *y)
{
	Window root = RootWindow(X.dpy, X.screen), child;
	XWindowAttributes wa;
	int ox = 0, oy = 0, ow = DisplayWidth(X.dpy, X.screen), oh = DisplayHeight(X.dpy, X.screen);
	if (owner && XGetWindowAttributes(X.dpy, owner, &wa)) {
		XTranslateCoordinates(X.dpy, owner, root, 0, 0, &ox, &oy, &child);
		ow = wa.width;
		oh = wa.height;
	}
	*x = ox + (ow - w) / 2;
	*y = oy + (oh - h) / 3;
	if (*x < 0) *x = 0;
	if (*y < 0) *y = 0;
}

static int run(Dialog *d)
{
	int x, y;
	center_window(d->w, d->h, &x, &y);
	XSetWindowAttributes swa;
	swa.background_pixel = pix(C_FACE);
	swa.border_pixel = 0;
	swa.colormap = X.cmap;
	swa.event_mask = ExposureMask | KeyPressMask | ButtonPressMask | ButtonReleaseMask |
	                 PointerMotionMask | StructureNotifyMask;
	d->win = XCreateWindow(X.dpy, RootWindow(X.dpy, X.screen), x, y, d->w, d->h, 0, X.depth,
	                       InputOutput, X.visual, CWBackPixel | CWBorderPixel | CWColormap | CWEventMask,
	                       &swa);
	XSizeHints *sh = XAllocSizeHints();
	sh->flags = PMinSize | PMaxSize | PPosition;
	sh->min_width = sh->max_width = d->w;
	sh->min_height = sh->max_height = d->h;
	sh->x = x;
	sh->y = y;
	XSetWMNormalHints(X.dpy, d->win, sh);
	XFree(sh);
	XStoreName(X.dpy, d->win, d->title);
	if (owner)
		XSetTransientForHint(X.dpy, d->win, owner);
	Atom type = XInternAtom(X.dpy, "_NET_WM_WINDOW_TYPE", False);
	Atom dialog = XInternAtom(X.dpy, "_NET_WM_WINDOW_TYPE_DIALOG", False);
	XChangeProperty(X.dpy, d->win, type, XA_ATOM, 32, PropModeReplace, (unsigned char *)&dialog, 1);
	Atom state = XInternAtom(X.dpy, "_NET_WM_STATE", False);
	Atom modal = XInternAtom(X.dpy, "_NET_WM_STATE_MODAL", False);
	XChangeProperty(X.dpy, d->win, state, XA_ATOM, 32, PropModeReplace, (unsigned char *)&modal, 1);
	XSetWMProtocols(X.dpy, d->win, &X.wm_delete, 1);
	d->back = XCreatePixmap(X.dpy, d->win, d->w, d->h, X.depth);
	d->gc = XCreateGC(X.dpy, d->win, 0, NULL);
	d->pressed = -1;
	d->last_item = -1;
	if (d->focus < 0)
		cycle_focus(d, 1);
	else
		set_focus(d, d->focus);
	stack[nstack++] = d;
	XMapRaised(X.dpy, d->win);

	int focused = 0;
	while (!d->done) {
		XEvent ev;
		XNextEvent(X.dpy, &ev);
		if (ev.xany.window != d->win) {
			int other = 0;
			for (int i = 0; i < nstack - 1; i++) {
				if (stack[i]->win == ev.xany.window) {
					if (ev.type == Expose && ev.xexpose.count == 0)
						redraw(stack[i]);
					other = 1;
				}
			}
			if (!other)
				app_background_event(&ev);
			continue;
		}
		switch (ev.type) {
		case Expose:
			if (!focused)
				focused = take_focus(d->win);
			if (ev.xexpose.count == 0)
				redraw(d);
			break;
		case MapNotify:
			if (!focused)
				focused = take_focus(d->win);
			break;
		case ButtonPress:
			on_press(d, &ev.xbutton);
			redraw(d);
			break;
		case MotionNotify:
			on_motion(d, &ev.xmotion);
			redraw(d);
			break;
		case ButtonRelease:
			on_release(d, &ev.xbutton);
			if (!d->done)
				redraw(d);
			break;
		case KeyPress:
			on_key(d, &ev.xkey);
			if (!d->done)
				redraw(d);
			break;
		case ClientMessage:
			if ((Atom)ev.xclient.data.l[0] == X.wm_delete) {
				d->result = ID_CANCEL;
				d->done = 1;
			}
			break;
		}
	}
	nstack--;
	take_focus(nstack ? stack[nstack - 1]->win : owner);
	XFreePixmap(X.dpy, d->back);
	XFreeGC(X.dpy, d->gc);
	XDestroyWindow(X.dpy, d->win);
	XFlush(X.dpy);
	return d->result;
}

static void init(Dialog *d, const char *title, int w, int h)
{
	memset(d, 0, sizeof *d);
	d->title = title;
	d->w = w;
	d->h = h;
	d->focus = -1;
}

/* ---- message box ---- */

/* Copies text with line breaks added so that no line is wider than max
 * pixels, breaking after the last space or slash that fits if there is one
 * (long paths in messages), else between characters. Returns NULL if out
 * of memory. */
static char *wrap_text(const char *text, int max)
{
	size_t n = strlen(text);
	char *out = xmalloc(2 * n + 1);
	if (!out)
		return NULL;
	size_t o = 0, line = 0, brk = 0;  /* line start and last break, in out */
	for (size_t i = 0; i < n; i++) {
		out[o++] = text[i];
		if (text[i] == '\n') {
			line = brk = o;
			continue;
		}
		if (text[i] == ' ' || text[i] == '/')
			brk = o;
		if (o - line > 1 && ui_text_nwidth(X.font, out + line, o - line) > max) {
			size_t at = brk > line ? brk : o - 1;  /* break before out[at] */
			memmove(out + at + 1, out + at, o - at);
			out[at] = '\n';
			o++;
			line = brk = at + 1;
		}
	}
	out[o] = 0;
	return out;
}

int dlg_message(const char *title, const char *msg, int kind)
{
	Dialog d;
	int fh = ui_font_height();
	/* Out of memory, the message is shown as it is rather than lost. */
	char *wrapped = wrap_text(msg, DisplayWidth(X.dpy, X.screen) * 5 / 8);
	const char *text = wrapped ? wrapped : msg;
	int tw = 0, lines = 0;
	for (const char *s = text; *s;) {
		const char *e = strchr(s, '\n');
		size_t n = e ? (size_t)(e - s) : strlen(s);
		int w = ui_text_nwidth(X.font, s, n);
		if (w > tw)
			tw = w;
		lines++;
		s += n;
		if (*s)
			s++;
	}
	int nb = kind == MB_OK ? 1 : kind == MB_YESNO ? 2 : 3;
	int bw = nb * 75 + (nb - 1) * 6;
	int w = tw + 40;
	if (w < bw + 24)
		w = bw + 24;
	int th = lines * (fh + 1);
	int h = (th > 32 ? th : 32) + 16 + 16 + 23 + 12;
	init(&d, title, w, h);
	add(&d, W_LABEL, 20, 14 + (th < 32 ? (32 - th) / 2 : 0), tw, th, text);
	int bx = (w - bw) / 2, by = h - 23 - 12;
	if (kind == MB_OK) {
		add_button(&d, bx, by, "OK", ID_OK, WF_DEFAULT);
	} else {
		add_button(&d, bx, by, "&Yes", ID_YES, WF_DEFAULT);
		add_button(&d, bx + 81, by, "&No", ID_NO, 0);
		if (kind == MB_YESNOCANCEL)
			add_button(&d, bx + 162, by, "Cancel", ID_CANCEL, 0);
	}
	int r = run(&d);
	free(wrapped);
	if (r == ID_CANCEL && kind == MB_YESNO)
		r = ID_NO;
	return r;
}

/* ---- attributes ---- */

struct attr_state {
	Widget *ew, *eh, *units[3];
	int unit;
	double wpx, hpx;
};

static void fmt_units(char *buf, size_t n, double px, int unit)
{
	if (unit == 2)
		snprintf(buf, n, "%d", (int)lround(px));
	else
		snprintf(buf, n, "%.2f", unit == 0 ? px / 96.0 : px / 96.0 * 2.54);
}

static double parse_units(const char *s, int unit)
{
	double v = strtod(s, NULL);
	return unit == 2 ? v : unit == 0 ? v * 96.0 : v / 2.54 * 96.0;
}

static int attr_notify(Dialog *d, Widget *w, int ev)
{
	struct attr_state *s = d->user;
	if (ev == EV_CHANGED && w->type == W_RADIO) {
		s->wpx = parse_units(s->ew->buf, s->unit);
		s->hpx = parse_units(s->eh->buf, s->unit);
		for (int i = 0; i < 3; i++)
			if (s->units[i] == w)
				s->unit = i;
		fmt_units(s->ew->buf, sizeof s->ew->buf, s->wpx, s->unit);
		fmt_units(s->eh->buf, sizeof s->eh->buf, s->hpx, s->unit);
		int dec = s->unit == 2 ? 0 : WF_DECIMAL;
		s->ew->flags = WF_NUMERIC | dec;
		s->eh->flags = WF_NUMERIC | dec;
	} else if (ev == EV_BUTTON && w->id == 100) {
		fmt_units(s->ew->buf, sizeof s->ew->buf, 400, s->unit);
		fmt_units(s->eh->buf, sizeof s->eh->buf, 300, s->unit);
		return 1;
	} else if (ev == EV_BUTTON && w->id == ID_OK) {
		double a = parse_units(s->ew->buf, s->unit), b = parse_units(s->eh->buf, s->unit);
		if (!(a >= 1 && b >= 1 && a < IMG_MAX + 0.5 && b < IMG_MAX + 0.5)) {
			char msg[96];
			snprintf(msg, sizeof msg, "Please enter a width and height\nbetween 1 and %d pixels.", IMG_MAX);
			dlg_message("Paint", msg, MB_OK);
			return 1;
		}
		s->wpx = a;
		s->hpx = b;
	}
	return 0;
}

int dlg_attributes(int *w, int *h)
{
	Dialog d;
	struct attr_state s = { 0 };
	init(&d, "Attributes", 300, 152);
	d.notify = attr_notify;
	d.user = &s;
	s.unit = 2;
	char wb[32], hb[32];
	snprintf(wb, sizeof wb, "%d", *w);
	snprintf(hb, sizeof hb, "%d", *h);
	add(&d, W_LABEL, 12, 14, 60, 14, "&Width:");
	s.ew = add_edit(&d, 56, 10, 56, wb, WF_NUMERIC);
	add(&d, W_LABEL, 124, 14, 60, 14, "&Height:");
	s.eh = add_edit(&d, 170, 10, 56, hb, WF_NUMERIC);
	add(&d, W_GROUP, 12, 44, 214, 44, "Units");
	s.units[0] = add_radio(&d, 22, 63, 64, "&Inches", 1, 0);
	s.units[1] = add_radio(&d, 92, 63, 52, "C&m", 1, 0);
	s.units[2] = add_radio(&d, 150, 63, 60, "&Pels", 1, 1);
	add(&d, W_GROUP, 12, 96, 214, 44, "Colors");
	Widget *bw = add_radio(&d, 22, 115, 110, "&Black and white", 2, 0);
	bw->flags = WF_DISABLED;
	add_radio(&d, 150, 115, 60, "C&olors", 2, 1);
	add_button(&d, 236, 10, "OK", ID_OK, WF_DEFAULT)->w = 56;
	add_button(&d, 236, 39, "Cancel", ID_CANCEL, 0)->w = 56;
	add_button(&d, 236, 68, "&Default", 100, 0)->w = 56;
	d.focus = 1;
	if (run(&d) != ID_OK)
		return 0;
	*w = (int)lround(s.wpx);
	*h = (int)lround(s.hpx);
	return 1;
}

/* ---- flip and rotate ---- */

struct flip_state {
	Widget *ops[3], *angles[3];
};

static int flip_notify(Dialog *d, Widget *w, int ev)
{
	struct flip_state *s = d->user;
	(void)w;
	if (ev == EV_CHANGED)
		for (int i = 0; i < 3; i++)
			s->angles[i]->flags = s->ops[2]->value ? 0 : WF_DISABLED;
	return 0;
}

int dlg_flip_rotate(int *op)
{
	Dialog d;
	struct flip_state s;
	init(&d, "Flip and Rotate", 270, 168);
	d.notify = flip_notify;
	d.user = &s;
	add(&d, W_GROUP, 10, 8, 166, 150, "Flip or rotate");
	s.ops[0] = add_radio(&d, 22, 28, 140, "Flip &horizontal", 1, 1);
	s.ops[1] = add_radio(&d, 22, 50, 140, "Flip &vertical", 1, 0);
	s.ops[2] = add_radio(&d, 22, 72, 140, "&Rotate by angle", 1, 0);
	s.angles[0] = add_radio(&d, 46, 94, 80, "&90\xb0", 2, 1);
	s.angles[1] = add_radio(&d, 46, 114, 80, "&180\xb0", 2, 0);
	s.angles[2] = add_radio(&d, 46, 134, 80, "&270\xb0", 2, 0);
	for (int i = 0; i < 3; i++)
		s.angles[i]->flags = WF_DISABLED;
	add_button(&d, 186, 12, "OK", ID_OK, WF_DEFAULT);
	add_button(&d, 186, 41, "Cancel", ID_CANCEL, 0);
	if (run(&d) != ID_OK)
		return 0;
	if (s.ops[0]->value)
		*op = 0;
	else if (s.ops[1]->value)
		*op = 1;
	else
		*op = s.angles[0]->value ? 2 : s.angles[1]->value ? 3 : 4;
	return 1;
}

/* ---- stretch and skew ---- */

struct skew_state {
	Widget *e[4];
	int w, h;
};

static int skew_notify(Dialog *d, Widget *w, int ev)
{
	struct skew_state *s = d->user;
	Widget **e = s->e;
	if (ev != EV_BUTTON || w->id != ID_OK)
		return 0;
	int v[4];
	for (int i = 0; i < 4; i++)
		v[i] = (int)edit_value(e[i], -1000000, 1000000);
	for (int i = 0; i < 4; i++) {
		if (i < 2 && (v[i] < 1 || v[i] > 500)) {
			dlg_message("Paint", "Please enter a stretch between 1 and 500 percent.", MB_OK);
			return 1;
		}
		if (i >= 2 && (v[i] < -89 || v[i] > 89)) {
			dlg_message("Paint", "Please enter a skew between -89 and 89 degrees.", MB_OK);
			return 1;
		}
	}
	double nw, nh;
	img_stretch_skew_size(s->w, s->h, v[0], v[1], v[2], v[3], &nw, &nh);
	if (nw > IMG_MAX || nh > IMG_MAX) {
		char msg[160];
		snprintf(msg, sizeof msg, "The result would be %.0f x %.0f pixels.\n"
		         "A picture can be at most %d pixels wide and high.", nw, nh, IMG_MAX);
		dlg_message("Paint", msg, MB_OK);
		return 1;
	}
	return 0;
}

int dlg_stretch_skew(int w, int h, int *sh, int *sv, int *kh, int *kv)
{
	Dialog d;
	struct skew_state s = { { NULL }, w, h };
	Widget **e = s.e;
	init(&d, "Stretch and Skew", 310, 210);
	d.notify = skew_notify;
	d.user = &s;
	add(&d, W_GROUP, 10, 8, 200, 92, "Stretch");
	add(&d, W_LABEL, 24, 34, 80, 14, "&Horizontal:");
	e[0] = add_edit(&d, 104, 30, 50, "100", WF_NUMERIC);
	add(&d, W_LABEL, 160, 34, 20, 14, "%");
	add(&d, W_LABEL, 24, 66, 80, 14, "&Vertical:");
	e[1] = add_edit(&d, 104, 62, 50, "100", WF_NUMERIC);
	add(&d, W_LABEL, 160, 66, 20, 14, "%");
	add(&d, W_GROUP, 10, 106, 200, 92, "Skew");
	add(&d, W_LABEL, 24, 132, 80, 14, "H&orizontal:");
	e[2] = add_edit(&d, 104, 128, 50, "0", WF_NUMERIC | WF_SIGNED);
	add(&d, W_LABEL, 160, 132, 50, 14, "Degrees");
	add(&d, W_LABEL, 24, 164, 80, 14, "V&ertical:");
	e[3] = add_edit(&d, 104, 160, 50, "0", WF_NUMERIC | WF_SIGNED);
	add(&d, W_LABEL, 160, 164, 50, 14, "Degrees");
	add_button(&d, 222, 12, "OK", ID_OK, WF_DEFAULT);
	add_button(&d, 222, 41, "Cancel", ID_CANCEL, 0);
	d.focus = 2;
	if (run(&d) != ID_OK)
		return 0;
	*sh = (int)edit_value(e[0], 1, 500);
	*sv = (int)edit_value(e[1], 1, 500);
	*kh = (int)edit_value(e[2], -89, 89);
	*kv = (int)edit_value(e[3], -89, 89);
	return 1;
}

/* ---- custom zoom ---- */

int dlg_zoom(int *zoom)
{
	static const int levels[5] = { 1, 2, 4, 6, 8 };
	static const char *const names[5] = { "&100%", "&200%", "&400%", "&600%", "&800%" };
	Dialog d;
	char cur[64];
	snprintf(cur, sizeof cur, "Current zoom:     %d%%", *zoom * 100);
	init(&d, "Custom Zoom", 290, 130);
	add(&d, W_LABEL, 14, 12, 160, 14, cur);
	add(&d, W_GROUP, 10, 36, 186, 82, "Zoom to");
	Widget *r[5];
	for (int i = 0; i < 5; i++)
		r[i] = add_radio(&d, 24 + (i % 3) * 58, 58 + (i / 3) * 28, 56, names[i], 1, levels[i] == *zoom);
	add_button(&d, 206, 12, "OK", ID_OK, WF_DEFAULT);
	add_button(&d, 206, 41, "Cancel", ID_CANCEL, 0);
	if (run(&d) != ID_OK)
		return 0;
	for (int i = 0; i < 5; i++)
		if (r[i]->value)
			*zoom = levels[i];
	return 1;
}

/* ---- edit colours ---- */

struct color_state {
	uint32_t c;
	uint32_t basic[48];
	uint32_t *custom;
	int custom_next;
	Widget *e[3];
};

static void swatch_grid(Dialog *d, Widget *w, const uint32_t *cols, int n, int sel_from)
{
	struct color_state *s = d->user;
	for (int i = 0; i < n; i++) {
		int x = w->x + (i % 8) * 22, y = w->y + (i / 8) * 20;
		if (cols[i] == s->c && sel_from)
			ui_rect(d->back, d->gc, x - 1, y - 1, 22, 20, C_DARK);
		ui_sunken(d->back, d->gc, x + 1, y + 1, 18, 16);
		ui_fill(d->back, d->gc, x + 3, y + 3, 14, 12, cols[i]);
	}
}

static void draw_basic(Dialog *d, Widget *w)
{
	struct color_state *s = d->user;
	swatch_grid(d, w, s->basic, 48, 1);
}

static void draw_custom(Dialog *d, Widget *w)
{
	struct color_state *s = d->user;
	swatch_grid(d, w, s->custom, 16, 1);
}

static void draw_preview(Dialog *d, Widget *w)
{
	struct color_state *s = d->user;
	ui_sunken(d->back, d->gc, w->x, w->y, w->w, w->h);
	ui_fill(d->back, d->gc, w->x + 2, w->y + 2, w->w - 4, w->h - 4, s->c);
}

static void color_to_edits(struct color_state *s)
{
	for (int i = 0; i < 3; i++)
		snprintf(s->e[i]->buf, sizeof s->e[i]->buf, "%u", (unsigned)(s->c >> (16 - 8 * i) & 255));
}

static void click_swatch(Dialog *d, Widget *w, const uint32_t *cols, int n, int x, int y)
{
	struct color_state *s = d->user;
	int i = (y / 20) * 8 + x / 22;
	if (x < 0 || y < 0 || x >= 8 * 22 || i >= n)
		return;
	s->c = cols[i];
	color_to_edits(s);
	(void)w;
}

static void click_basic(Dialog *d, Widget *w, int x, int y)
{
	struct color_state *s = d->user;
	click_swatch(d, w, s->basic, 48, x, y);
}

static void click_custom(Dialog *d, Widget *w, int x, int y)
{
	struct color_state *s = d->user;
	int i = (y / 20) * 8 + x / 22;
	if (i >= 0 && i < 16)
		s->custom_next = i;
	click_swatch(d, w, s->custom, 16, x, y);
}

static int color_notify(Dialog *d, Widget *w, int ev)
{
	struct color_state *s = d->user;
	if (ev == EV_CHANGED && w->type == W_EDIT) {
		uint32_t c = 0;
		for (int i = 0; i < 3; i++) {
			int v = (int)edit_value(s->e[i], 0, 255);
			if (v == 255 && strcmp(s->e[i]->buf, "255") != 0)
				snprintf(s->e[i]->buf, sizeof s->e[i]->buf, "255");
			c |= (uint32_t)v << (16 - 8 * i);
		}
		s->c = c;
	} else if (ev == EV_BUTTON && w->id == 100) {
		s->custom[s->custom_next] = s->c;
		s->custom_next = (s->custom_next + 1) % 16;
		return 1;
	}
	return 0;
}

static uint32_t hsv(double h, double sat, double v)
{
	double c = v * sat, hp = fmod(h / 60.0, 6.0), xx = c * (1 - fabs(fmod(hp, 2.0) - 1));
	double r = 0, g = 0, b = 0;
	if (hp < 1) { r = c; g = xx; }
	else if (hp < 2) { r = xx; g = c; }
	else if (hp < 3) { g = c; b = xx; }
	else if (hp < 4) { g = xx; b = c; }
	else if (hp < 5) { r = xx; b = c; }
	else { r = c; b = xx; }
	double m = v - c;
	return (uint32_t)lround((r + m) * 255) << 16 | (uint32_t)lround((g + m) * 255) << 8 |
	       (uint32_t)lround((b + m) * 255);
}

int dlg_edit_color(uint32_t *c, uint32_t *custom)
{
	Dialog d;
	struct color_state s;
	memset(&s, 0, sizeof s);
	s.c = *c;
	s.custom = custom;
	static const double hues[8] = { 0, 30, 60, 120, 180, 210, 270, 315 };
	static const double sat[5] = { 0.35, 0.6, 1.0, 1.0, 1.0 };
	static const double val[5] = { 1.0, 1.0, 1.0, 0.65, 0.4 };
	for (int r = 0; r < 5; r++)
		for (int k = 0; k < 8; k++)
			s.basic[r * 8 + k] = hsv(hues[k], sat[r], val[r]);
	for (int k = 0; k < 8; k++) {
		int v = 255 - k * 255 / 7;
		s.basic[40 + k] = (uint32_t)v << 16 | (uint32_t)v << 8 | (uint32_t)v;
	}
	init(&d, "Edit Colors", 340, 262);
	d.notify = color_notify;
	d.user = &s;
	add(&d, W_LABEL, 10, 8, 100, 14, "&Basic colors:");
	Widget *b = add(&d, W_CUSTOM, 10, 26, 176, 120, NULL);
	b->draw = draw_basic;
	b->click = click_basic;
	add(&d, W_LABEL, 10, 152, 100, 14, "&Custom colors:");
	Widget *cu = add(&d, W_CUSTOM, 10, 170, 176, 40, NULL);
	cu->draw = draw_custom;
	cu->click = click_custom;
	add(&d, W_LABEL, 200, 8, 100, 14, "Color:");
	Widget *pv = add(&d, W_CUSTOM, 200, 26, 128, 56, NULL);
	pv->draw = draw_preview;
	static const char *const lab[3] = { "&Red:", "&Green:", "Bl&ue:" };
	for (int i = 0; i < 3; i++) {
		add(&d, W_LABEL, 200, 96 + i * 28, 40, 14, lab[i]);
		s.e[i] = add_edit(&d, 248, 92 + i * 28, 48, "", WF_NUMERIC);
	}
	color_to_edits(&s);
	add_button(&d, 200, 180, "&Add to Custom Colors", 100, 0)->w = 128;
	add_button(&d, 10, 226, "OK", ID_OK, WF_DEFAULT);
	add_button(&d, 92, 226, "Cancel", ID_CANCEL, 0);
	d.focus = d.n - 2;
	if (run(&d) != ID_OK)
		return 0;
	*c = s.c;
	return 1;
}

/* ---- file open / save ---- */

struct file_state {
	char dir[PATH_MAX];
	char **names;
	int *kinds;
	int n;
	Widget *list, *edit, *dirlabel;
	int saving;
	char *out;
	size_t outlen;
	char dirtext[PATH_MAX + 16];
};

static const char *file_title(const struct file_state *s)
{
	return s->saving == 2 ? "Copy To" : s->saving ? "Save As" : "Open";
}

/* Saving lists bitmaps only; opening also lists PNG files. */
static int has_picture_ext(const char *name, int saving)
{
	const char *dot = strrchr(name, '.');
	return dot && (!strcasecmp(dot, ".bmp") || !strcasecmp(dot, ".dib") ||
	               (!saving && !strcasecmp(dot, ".png")));
}

static int cmp_entry(const void *a, const void *b)
{
	const char *const *x = a, *const *y = b;
	int dx = (*x)[0] == 1, dy = (*y)[0] == 1;
	if (dx != dy)
		return dy - dx;
	return strcasecmp(*x + 1, *y + 1);
}

/* names[i] points one past the kind byte of its entry (see load_dir). */
static void free_entries(struct file_state *s)
{
	for (int i = 0; i < s->n; i++)
		free(s->names[i] - 1);
	free(s->names);
	free(s->kinds);
	s->names = NULL;
	s->kinds = NULL;
	s->n = 0;
}

/* Appends to *ents an entry: a kind byte (1 folder, 2 file), then name.
 * Returns 0 if out of memory. */
static int add_entry(char ***ents, int *n, int *cap, int kind, const char *name)
{
	if (*n == *cap) {
		int c = *cap ? *cap * 2 : 16;
		char **g = xrealloc(*ents, c * sizeof *g);
		if (!g)
			return 0;
		*ents = g;
		*cap = c;
	}
	size_t len = strlen(name);
	char *e = xmalloc(len + 2);
	if (!e)
		return 0;
	e[0] = (char)kind;
	memcpy(e + 1, name, len + 1);
	(*ents)[(*n)++] = e;
	return 1;
}

static void load_dir(struct file_state *s)
{
	free_entries(s);
	DIR *dp = opendir(s->dir);
	char **ents = NULL;
	int n = 0, cap = 0, ok = 1;
	if (strcmp(s->dir, "/") != 0)
		ok = add_entry(&ents, &n, &cap, 1, "..");
	if (dp) {
		struct dirent *de;
		while (ok && (de = readdir(dp))) {
			if (de->d_name[0] == '.')
				continue;
			char full[PATH_MAX];
			struct stat st;
			if (snprintf(full, sizeof full, "%s/%s", s->dir, de->d_name) >= (int)sizeof full ||
			    stat(full, &st) != 0)
				continue;
			int isdir = S_ISDIR(st.st_mode);
			if (!isdir && !has_picture_ext(de->d_name, s->saving))
				continue;
			ok = add_entry(&ents, &n, &cap, isdir ? 1 : 2, de->d_name);
		}
		closedir(dp);
	}
	int start = (n && strcmp(ents[0], "\001..") == 0) ? 1 : 0;
	if (n - start > 1)
		qsort(ents + start, n - start, sizeof *ents, cmp_entry);
	s->names = xmalloc((n + 1) * sizeof *s->names);
	s->kinds = xmalloc((n + 1) * sizeof *s->kinds);
	if (!s->names || !s->kinds) {
		ok = 0;
		for (int i = 0; i < n; i++)
			free(ents[i]);
		n = 0;
	}
	for (int i = 0; i < n; i++) {
		s->kinds[i] = ents[i][0] == 1;
		s->names[i] = ents[i] + 1;
	}
	free(ents);
	s->n = n;
	s->list->items = s->names;
	s->list->kinds = s->kinds;
	s->list->nitems = n;
	s->list->top = 0;
	s->list->value = -1;
	snprintf(s->dirtext, sizeof s->dirtext, "%s", s->dir);
	s->dirlabel->text = s->dirtext;
	if (!ok)
		dlg_message(file_title(s), "There is not enough memory to list all the files in this folder.",
		            MB_OK);
}

static void change_dir(struct file_state *s, const char *to)
{
	char buf[PATH_MAX];
	int n = to[0] == '/' ? snprintf(buf, sizeof buf, "%s", to)
	                     : snprintf(buf, sizeof buf, "%s/%s", strcmp(s->dir, "/") ? s->dir : "", to);
	char real[PATH_MAX];
	if (n < (int)sizeof buf && realpath(buf, real))
		snprintf(s->dir, sizeof s->dir, "%s", real);
	load_dir(s);
}

static int file_accept(Dialog *d, struct file_state *s)
{
	const char *name = s->edit->buf;
	if (!*name)
		return 1;
	char full[PATH_MAX];
	const char *title = file_title(s);
	int n;
	if (name[0] == '/')
		n = snprintf(full, sizeof full, "%s", name);
	else if (name[0] == '~' && name[1] == '/' && getenv("HOME"))
		n = snprintf(full, sizeof full, "%s/%s", getenv("HOME"), name + 2);
	else
		n = snprintf(full, sizeof full, "%s/%s", strcmp(s->dir, "/") ? s->dir : "", name);
	/* A cut-off path names some other file, so it is refused. */
	int add_ext = s->saving && (!strrchr(name, '.') || strrchr(name, '/') > strrchr(name, '.'));
	if (n < 0 || (size_t)n + (add_ext ? 4 : 0) >= sizeof full) {
		dlg_message(title, "The file name is too long.", MB_OK);
		return 1;
	}
	struct stat st;
	if (stat(full, &st) == 0 && S_ISDIR(st.st_mode)) {
		change_dir(s, full);
		s->edit->buf[0] = 0;
		return 1;
	}
	if (s->saving) {
		if (add_ext)
			strcat(full, ".bmp");
		if (stat(full, &st) == 0) {
			char msg[PATH_MAX + 64];
			snprintf(msg, sizeof msg, "%s already exists.\nDo you want to replace it?", full);
			if (dlg_message(title, msg, MB_YESNO) != ID_YES)
				return 1;
		}
	} else if (stat(full, &st) != 0) {
		char msg[PATH_MAX + 96];
		snprintf(msg, sizeof msg, "%s\nFile not found.\nPlease verify the correct file name was given.", full);
		dlg_message(title, msg, MB_OK);
		return 1;
	}
	snprintf(s->out, s->outlen, "%s", full);
	d->result = ID_OK;
	d->done = 1;
	return 1;
}

static int file_notify(Dialog *d, Widget *w, int ev)
{
	struct file_state *s = d->user;
	if (w == s->list && w->value >= 0 && w->value < s->n) {
		if (ev == EV_CHANGED && !s->kinds[w->value]) {
			snprintf(s->edit->buf, sizeof s->edit->buf, "%s", s->names[w->value]);
		} else if (ev == EV_ACTIVATE) {
			if (s->kinds[w->value]) {
				char name[PATH_MAX];
				snprintf(name, sizeof name, "%s", s->names[w->value]);
				change_dir(s, name);
			} else {
				snprintf(s->edit->buf, sizeof s->edit->buf, "%s", s->names[w->value]);
				file_accept(d, s);
			}
			return 1;
		}
	} else if (ev == EV_BUTTON && w->id == ID_OK) {
		return file_accept(d, s);
	} else if (ev == EV_BUTTON && w->id == 100) {
		change_dir(s, "..");
		return 1;
	}
	return 0;
}

static const char *const icon_up[16] = {
	"................",
	"................",
	"..kkkkk.........",
	".kyyyyyk........",
	"kkkkkkkkkkkkkk..",
	"kyyyyykyyyyyyk..",
	"kyyyykkkyyyyyk..",
	"kyyykkkkkyyyyk..",
	"kyyyyykyyyyyyk..",
	"kyyyyykyyyyyyk..",
	"kyyyyykkkkkyyk..",
	"kyyyyyyyyyyyyk..",
	"kkkkkkkkkkkkkk..",
	"................",
	"................",
	"................",
};

static void draw_up_icon(Dialog *d, Widget *w)
{
	ui_icon(d->back, d->gc, w->x + 4, w->y + 3, icon_up);
}

int dlg_file(const char *title, int saving, char *path, size_t pathlen)
{
	Dialog d;
	struct file_state s;
	memset(&s, 0, sizeof s);
	s.saving = saving;
	s.out = path;
	s.outlen = pathlen;
	if (path[0]) {
		char tmp[PATH_MAX];
		snprintf(tmp, sizeof tmp, "%s", path);
		char *slash = strrchr(tmp, '/');
		if (slash) {
			*slash = 0;
			snprintf(s.dir, sizeof s.dir, "%s", tmp[0] ? tmp : "/");
		}
	}
	if (!s.dir[0] && !getcwd(s.dir, sizeof s.dir))
		snprintf(s.dir, sizeof s.dir, "/");

	init(&d, title, 430, 290);
	d.notify = file_notify;
	d.user = &s;
	add(&d, W_LABEL, 10, 14, 60, 14, saving ? "Save &in:" : "Look &in:");
	Widget *box = add(&d, W_EDIT, 70, 10, 300, 21, NULL);
	box->flags = WF_DISABLED;
	s.dirlabel = add(&d, W_LABEL, 76, 14, 290, 14, "");
	Widget *up = add(&d, W_BUTTON, 378, 9, 24, 22, "");
	up->id = 100;
	Widget *upi = add(&d, W_CUSTOM, 378, 9, 24, 22, NULL);
	upi->draw = draw_up_icon;
	s.list = add(&d, W_LIST, 10, 40, 410, 160, NULL);
	add(&d, W_LABEL, 10, 216, 80, 14, "File &name:");
	s.edit = add_edit(&d, 100, 212, 230, "", 0);
	add(&d, W_LABEL, 10, 248, 90, 14, saving ? "Save as &type:" : "Files of &type:");
	Widget *t = add_edit(&d, 100, 244, 230,
	                     saving ? "Bitmap Files (*.bmp)" : "Picture Files (*.bmp;*.png)", WF_DISABLED);
	(void)t;
	add_button(&d, 345, 211, saving ? "&Save" : "&Open", ID_OK, WF_DEFAULT);
	add_button(&d, 345, 243, "Cancel", ID_CANCEL, 0);
	if (path[0]) {
		const char *base = strrchr(path, '/');
		snprintf(s.edit->buf, sizeof s.edit->buf, "%s", base ? base + 1 : path);
	}
	load_dir(&s);
	d.focus = (int)(s.edit - d.ws);
	int r = run(&d);
	free_entries(&s);
	return r == ID_OK;
}

/* ---- about ---- */

static void draw_about_icon(Dialog *d, Widget *w)
{
	ui_icon(d->back, d->gc, w->x, w->y, tool_icons[7]);
	ui_icon(d->back, d->gc, w->x + 14, w->y + 10, tool_icons[3]);
}

void dlg_about(void)
{
	Dialog d;
	init(&d, "About Paint", 360, 124);
	Widget *ic = add(&d, W_CUSTOM, 16, 16, 32, 32, NULL);
	ic->draw = draw_about_icon;
	add(&d, W_LABEL, 64, 16, 280, 80,
	    "Paint\n"
	    "A bitmap editor for the X Window System,\n"
	    "written in C99 on plain Xlib in the style of\n"
	    "the Windows 98 accessory.");
	add_button(&d, 270, 90, "OK", ID_OK, WF_DEFAULT);
	run(&d);
}
