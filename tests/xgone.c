/* xgone TARGET: asks the CLIPBOARD owner for TARGET on behalf of a window
 * that is destroyed straight after, as when the asking program quits before
 * the answer comes. The owner's answer then fails with BadWindow. */
#include <stdio.h>

#include <X11/Xlib.h>

int main(int argc, char **argv)
{
	if (argc != 2)
		return 2;
	Display *dpy = XOpenDisplay(NULL);
	if (!dpy)
		return 1;
	Window w = XCreateSimpleWindow(dpy, DefaultRootWindow(dpy), 0, 0, 1, 1, 0, 0, 0);
	Atom clip = XInternAtom(dpy, "CLIPBOARD", False);
	if (XGetSelectionOwner(dpy, clip) == None) {
		fprintf(stderr, "xgone: nobody owns CLIPBOARD\n");
		return 1;
	}
	XConvertSelection(dpy, clip, XInternAtom(dpy, argv[1], False),
	                  XInternAtom(dpy, "XGONE", False), w, CurrentTime);
	XDestroyWindow(dpy, w);
	XCloseDisplay(dpy);
	return 0;
}
