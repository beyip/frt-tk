/* tk.c - a small X11/Xft layer: one window, rectangles, text and the few
 * events a toolkit needs. Written for the frt 'tk' package; it talks to Xlib
 * and Xft directly and keeps no state on the window server beyond the window
 * itself and the off-screen pixmap used for flicker-free drawing. */
#include "tk.h"

#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>
#include <X11/Xft/Xft.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <unistd.h>

#define MAX_COLOURS 64

static Display *dpy;
static Window win;
static int scr;
static Visual *vis;
static Colormap cmap;
static GC gc;
static Pixmap back;
static XftDraw *xdraw;
static XftFont *font;
static int win_w, win_h, win_size;
static int line_h;
static Atom wm_delete;
static XIM xim;
static XIC xic;
static char typed[256];
static int ev_key, ev_x, ev_y, ev_ctrl;
static int clip_on;
static XRectangle clip_rect;

typedef struct {
    int rgb;
    XftColor c;
} Slot;

static Slot colours[MAX_COLOURS];

static void drop_colours(void) {
    for (int i = 0; i < MAX_COLOURS; i++) {
        if (!colours[i].rgb) continue;
        XftColorFree(dpy, vis, cmap, &colours[i].c);
        colours[i].rgb = 0;
    }
}

static XftColor *colour(int rgb) {
    int free_slot = -1;
    for (int i = 0; i < MAX_COLOURS; i++) {
        if (colours[i].rgb == rgb) return &colours[i].c;
        if (!colours[i].rgb && free_slot < 0) free_slot = i;
    }
    if (free_slot < 0) { /* the table is full: start again */
        drop_colours();
        free_slot = 0;
    }
    XRenderColor rc;
    rc.red = (unsigned short)(((rgb >> 16) & 0xff) * 257);
    rc.green = (unsigned short)(((rgb >> 8) & 0xff) * 257);
    rc.blue = (unsigned short)((rgb & 0xff) * 257);
    rc.alpha = 0xffff;
    if (!XftColorAllocValue(dpy, vis, cmap, &rc, &colours[free_slot].c)) {
        static XftColor dummy;
        dummy.pixel = BlackPixel(dpy, scr);
        dummy.color.red = dummy.color.green = dummy.color.blue = 0;
        dummy.color.alpha = 0xffff;
        return &dummy;
    }
    colours[free_slot].rgb = rgb;
    return &colours[free_slot].c;
}

static int make_font(int size) {
    if (font) {
        XftFontClose(dpy, font);
        font = NULL;
    }
    char name[64];
    snprintf(name, sizeof name, "DejaVu Sans:size=%d", size);
    font = XftFontOpenName(dpy, scr, name);
    if (!font) {
        snprintf(name, sizeof name, "sans-%d", size);
        font = XftFontOpenName(dpy, scr, name);
    }
    if (!font) return 0;
    line_h = font->ascent + font->descent;
    return 1;
}

static void make_back(int w, int h) {
    if (back != None) {
        if (xdraw) XftDrawDestroy(xdraw);
        XFreePixmap(dpy, back);
        xdraw = NULL;
        back = None;
    }
    if (w < 1 || h < 1) return;
    back = XCreatePixmap(dpy, win, (unsigned)w, (unsigned)h, (unsigned)DefaultDepth(dpy, scr));
    xdraw = XftDrawCreate(dpy, back, vis, cmap);
    clip_on = 0;
}

int tkwin_open(const char *title, int width, int height, int font_size) {
    dpy = XOpenDisplay(NULL);
    if (!dpy) {
        fprintf(stderr, "tk: no display (is DISPLAY set?)\n");
        return 1;
    }
    scr = DefaultScreen(dpy);
    vis = DefaultVisual(dpy, scr);
    cmap = DefaultColormap(dpy, scr);
    win_w = width > 0 ? width : 480;
    win_h = height > 0 ? height : 320;
    win_size = font_size > 0 ? font_size : 11;
    win = XCreateSimpleWindow(dpy, RootWindow(dpy, scr), 0, 0, (unsigned)win_w, (unsigned)win_h, 0,
                              BlackPixel(dpy, scr), BlackPixel(dpy, scr));
    if (!win) {
        fprintf(stderr, "tk: cannot create a window\n");
        return 1;
    }
    XStoreName(dpy, win, title && *title ? title : "tk");
    wm_delete = XInternAtom(dpy, "WM_DELETE_WINDOW", False);
    XSetWMProtocols(dpy, win, &wm_delete, 1);
    XSelectInput(dpy, win, ExposureMask | KeyPressMask | ButtonPressMask | StructureNotifyMask |
                               FocusChangeMask | PointerMotionMask);
    if (!make_font(win_size)) {
        fprintf(stderr, "tk: cannot open a font (are the Xft fonts installed?)\n");
        XDestroyWindow(dpy, win);
        win = None;
        return 1;
    }
    gc = XCreateGC(dpy, win, 0, NULL);
    xim = XOpenIM(dpy, NULL, NULL, NULL);
    if (xim)
        xic = XCreateIC(xim, XNInputStyle, XIMPreeditNothing | XIMStatusNothing, XNClientWindow, win,
                        XNFocusWindow, win, NULL);
    XMapWindow(dpy, win);
    XSync(dpy, False);
    make_back(win_w, win_h);
    typed[0] = 0;
    return 0;
}

void tkwin_close(void) {
    if (!dpy) return;
    drop_colours();
    if (xic) XDestroyIC(xic);
    if (xim) XCloseIM(xim);
    if (xdraw) XftDrawDestroy(xdraw);
    if (back != None) XFreePixmap(dpy, back);
    if (font) XftFontClose(dpy, font);
    if (gc) XFreeGC(dpy, gc);
    if (win != None) XDestroyWindow(dpy, win);
    XCloseDisplay(dpy);
    dpy = NULL;
    win = None;
    back = None;
    xdraw = NULL;
    font = NULL;
    xic = NULL;
    xim = NULL;
}

int tkwin_width(void) { return win_w; }
int tkwin_height(void) { return win_h; }
int tkwin_line_height(void) { return line_h; }

int tkwin_text_width(const char *s) {
    if (!font || !s) return 0;
    XGlyphInfo info;
    XftTextExtentsUtf8(dpy, font, (const FcChar8 *)s, (int)strlen(s), &info);
    return (int)info.xOff;
}

void tkwin_set_title(const char *title) {
    if (dpy && win != None) XStoreName(dpy, win, title && *title ? title : "tk");
}

void tkwin_clear(int rgb) { tkwin_fill(0, 0, win_w, win_h, rgb); }

void tkwin_fill(int x, int y, int w, int h, int rgb) {
    if (!xdraw || w <= 0 || h <= 0) return;
    XSetForeground(dpy, gc, colour(rgb)->pixel);
    XFillRectangle(dpy, back, gc, x, y, (unsigned)w, (unsigned)h);
}

void tkwin_frame(int x, int y, int w, int h, int rgb) {
    if (!xdraw || w <= 0 || h <= 0) return;
    XSetForeground(dpy, gc, colour(rgb)->pixel);
    XDrawRectangle(dpy, back, gc, x, y, (unsigned)(w - 1), (unsigned)(h - 1));
}

int tkwin_text(int x, int y, const char *s, int rgb) {
    if (!xdraw || !font || !s || !*s) return 0;
    XftColor *c = colour(rgb);
    XftDrawStringUtf8(xdraw, c, font, x, y + font->ascent, (const FcChar8 *)s, (int)strlen(s));
    XGlyphInfo info;
    XftTextExtentsUtf8(dpy, font, (const FcChar8 *)s, (int)strlen(s), &info);
    return (int)info.xOff;
}

void tkwin_clip(int x, int y, int w, int h) {
    if (!xdraw) return;
    clip_rect.x = (short)x;
    clip_rect.y = (short)y;
    clip_rect.width = (unsigned short)(w > 0 ? w : 0);
    clip_rect.height = (unsigned short)(h > 0 ? h : 0);
    clip_on = 1;
    XftDrawSetClipRectangles(xdraw, 0, 0, &clip_rect, 1);
    XSetClipRectangles(dpy, gc, 0, 0, &clip_rect, 1, Unsorted);
}

void tkwin_unclip(void) {
    if (!xdraw) return;
    clip_on = 0;
    XftDrawSetClip(xdraw, NULL);
    XSetClipMask(dpy, gc, None);
}

void tkwin_present(void) {
    if (!dpy || !xdraw) return;
    XCopyArea(dpy, back, win, gc, 0, 0, (unsigned)win_w, (unsigned)win_h, 0, 0);
    XFlush(dpy);
}

/* ------------------------------------------------------------------ events */

static int map_key(KeySym ks) {
    switch (ks) {
    case XK_BackSpace: return TK_KEY_BACKSPACE;
    case XK_Return:
    case XK_KP_Enter: return TK_KEY_ENTER;
    case XK_Tab: return TK_KEY_TAB;
    case XK_Escape: return TK_KEY_ESCAPE;
    case XK_Left: return TK_KEY_LEFT;
    case XK_Right: return TK_KEY_RIGHT;
    case XK_Up: return TK_KEY_UP;
    case XK_Down: return TK_KEY_DOWN;
    case XK_Home: return TK_KEY_HOME;
    case XK_End: return TK_KEY_END;
    case XK_Delete: return TK_KEY_DELETE;
    default: return 0;
    }
}

/* handles one X event; returns the kind the package sees (TK_NONE: ignore) */
static int handle(XEvent *e) {
    switch (e->type) {
    case ClientMessage:
        if ((Atom)e->xclient.data.l[0] == wm_delete) return TK_CLOSE;
        return TK_NONE;
    case ConfigureNotify:
        if (e->xconfigure.width == win_w && e->xconfigure.height == win_h) return TK_NONE;
        win_w = e->xconfigure.width;
        win_h = e->xconfigure.height;
        make_back(win_w, win_h);
        return TK_RESIZE;
    case ButtonPress:
        ev_x = e->xbutton.x;
        ev_y = e->xbutton.y;
        return TK_CLICK;
    case FocusIn:
        if (xic) XSetICFocus(xic);
        return TK_NONE;
    case KeyPress: {
        char buf[128];
        KeySym ks = NoSymbol;
        int n = 0;
        typed[0] = 0;
        ev_key = 0;
        ev_ctrl = (e->xkey.state & ControlMask) ? 1 : 0;
        if (xic) {
            Status st = 0;
            n = Xutf8LookupString(xic, &e->xkey, buf, (int)sizeof buf - 1, &ks, &st);
            if (st == XBufferOverflow) n = 0;
        } else {
            n = XLookupString(&e->xkey, buf, (int)sizeof buf - 1, &ks, NULL);
        }
        ev_key = map_key(ks);
        if (ev_key) return TK_KEY; /* Return, Tab, BackSpace and the arrows */
        if (ev_ctrl) return TK_NONE; /* Ctrl+A and the like are not text yet */
        if (n > 0 && (unsigned char)buf[0] >= 0x20) {
            buf[n] = 0;
            snprintf(typed, sizeof typed, "%s", buf);
            return TK_KEY;
        }
        return TK_NONE;
    }
    default: return TK_NONE;
    }
}

int tkwin_wait(int timeout_ms) {
    if (!dpy) return TK_NONE;
    XFlush(dpy);
    int fd = ConnectionNumber(dpy);
    for (;;) {
        while (XPending(dpy)) {
            XEvent e;
            XNextEvent(dpy, &e);
            if (e.type == KeyPress && xic) {
                /* keep the input method in step with the focus */
                XSetICFocus(xic);
            }
            int k = handle(&e);
            if (k != TK_NONE) return k;
        }
        if (timeout_ms == 0) return TK_NONE;
        fd_set set;
        FD_ZERO(&set);
        FD_SET(fd, &set);
        struct timeval tv, *tvp = NULL;
        if (timeout_ms > 0) {
            tv.tv_sec = timeout_ms / 1000;
            tv.tv_usec = (timeout_ms % 1000) * 1000;
            tvp = &tv;
        }
        int rc = select(fd + 1, &set, NULL, NULL, tvp);
        if (rc <= 0) return TK_NONE; /* timeout (or the display went away) */
    }
}

int tkwin_mouse_x(void) { return ev_x; }
int tkwin_mouse_y(void) { return ev_y; }
int tkwin_key(void) { return ev_key; }
int tkwin_ctrl(void) { return ev_ctrl; }
const char *tkwin_typed(void) { return typed; }
