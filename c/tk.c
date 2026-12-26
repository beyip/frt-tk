/* tk.c - the platform layer of the frt 'tk' package: one window, rectangles,
 * text and the few events a toolkit needs.
 *
 *   Linux/BSD (and macOS with XQuartz): Xlib + Xft, drawn into a pixmap
 *   Windows: Win32 + GDI, drawn into a memory bitmap
 *
 * Both keep the same small interface (see tk.h); everything is double buffered
 * and tkwin_present() copies the frame to the window. */
#include "tk.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32

#include <windows.h>

#define MAX_COLOURS 64

static HWND hwnd;
static HDC memdc;
static HBITMAP membmp;
static HFONT font;
static HFONT mono_font;
static int win_w, win_h, win_size, line_h, mono_h, dpi;
static char typed[256];
static int ev_key, ev_x, ev_y, ev_ctrl;
static int pending;
static int quit_seen;

static COLORREF colours[MAX_COLOURS];
static int colour_keys[MAX_COLOURS];

static COLORREF colour(int rgb) {
    int free_slot = -1;
    for (int i = 0; i < MAX_COLOURS; i++) {
        if (colour_keys[i] == rgb && rgb) return colours[i];
        if (free_slot < 0 && !colour_keys[i]) free_slot = i;
    }
    if (free_slot < 0) {
        memset(colour_keys, 0, sizeof colour_keys);
        free_slot = 0;
    }
    colours[free_slot] = RGB((rgb >> 16) & 0xff, (rgb >> 8) & 0xff, rgb & 0xff);
    colour_keys[free_slot] = rgb ? rgb : 1;
    return colours[free_slot];
}

static void make_font(int size) {
    if (font) DeleteObject(font);
    int h = -MulDiv(size > 0 ? size : 11, dpi, 72);
    font = CreateFontW(h, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_TT_PRECIS,
                       CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    if (!font) font = (HFONT)GetStockObject(DEFAULT_GUI_FONT);
    if (mono_font) DeleteObject(mono_font);
    mono_font = CreateFontW(h, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_TT_PRECIS,
                            CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, FIXED_PITCH, L"Consolas");
    if (!mono_font) mono_font = CreateFontW(h, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                            OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                            FIXED_PITCH, L"Courier New");
    if (!mono_font) mono_font = font;
    HDC dc = memdc ? memdc : GetDC(hwnd);
    HGDIOBJ old = SelectObject(dc, font);
    TEXTMETRICW tm;
    line_h = GetTextMetricsW(dc, &tm) ? (int)tm.tmHeight : 16;
    mono_h = line_h;
    if (mono_font && mono_font != font) {
        SelectObject(dc, mono_font);
        mono_h = GetTextMetricsW(dc, &tm) ? (int)tm.tmHeight : line_h;
    }
    SelectObject(dc, old);
    if (!memdc) ReleaseDC(hwnd, dc);
}

static void make_back(int w, int h) {
    if (memdc) {
        DeleteDC(memdc);
        DeleteObject(membmp);
        memdc = NULL;
        membmp = NULL;
    }
    if (w < 1 || h < 1) return;
    HDC win = GetDC(hwnd);
    memdc = CreateCompatibleDC(win);
    membmp = CreateCompatibleBitmap(win, w, h);
    ReleaseDC(hwnd, win);
    if (!memdc || !membmp) return;
    SelectObject(memdc, membmp);
    SetBkMode(memdc, TRANSPARENT);
}

static int utf8_to_wide(const char *s, wchar_t *out, int cap) {
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, out, cap - 1);
    if (n <= 0) {
        out[0] = 0;
        return 0;
    }
    out[n] = 0;
    return n;
}

static void add_typed(WPARAM ch) {
    wchar_t w[3] = {(wchar_t)ch, 0, 0};
    char utf8[8] = {0};
    WideCharToMultiByte(CP_UTF8, 0, w, 1, utf8, (int)sizeof utf8 - 1, NULL, NULL);
    size_t have = strlen(typed);
    if (have + strlen(utf8) < sizeof typed) snprintf(typed + have, sizeof typed - have, "%s", utf8);
}

static LRESULT CALLBACK wndproc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CLOSE: quit_seen = 1; pending = TK_CLOSE; return 0;
    case WM_DESTROY: return 0;
    case WM_ERASEBKGND: return 1; /* painted from the memory bitmap */
    case WM_PAINT: {
        PAINTSTRUCT ps;
        BeginPaint(h, &ps);
        if (memdc) BitBlt(ps.hdc, 0, 0, win_w, win_h, memdc, 0, 0, SRCCOPY);
        EndPaint(h, &ps);
        return 0;
    }
    case WM_LBUTTONDOWN:
        ev_x = (int)(short)LOWORD(lp);
        ev_y = (int)(short)HIWORD(lp);
        pending = TK_CLICK;
        return 0;
    case WM_SIZE:
        if (LOWORD(lp) != win_w || HIWORD(lp) != win_h) {
            win_w = LOWORD(lp);
            win_h = HIWORD(lp);
            make_back(win_w, win_h);
            pending = TK_RESIZE;
        }
        return 0;
    case WM_CHAR: {
        typed[0] = 0;
        ev_key = 0;
        ev_ctrl = (GetKeyState(VK_CONTROL) & 0x8000) ? 1 : 0;
        switch (wp) {
        case '\r':
        case '\n': ev_key = TK_KEY_ENTER; return 0;
        case '\b': ev_key = TK_KEY_BACKSPACE; return 0;
        case '\t': ev_key = TK_KEY_TAB; return 0;
        case 27: ev_key = TK_KEY_ESCAPE; return 0;
        default: break;
        }
        if (wp >= 32 && !ev_ctrl) add_typed(wp);
        pending = TK_KEY;
        return 0;
    }
    case WM_KEYDOWN: {
        int key = 0;
        switch (wp) {
        case VK_LEFT: key = TK_KEY_LEFT; break;
        case VK_RIGHT: key = TK_KEY_RIGHT; break;
        case VK_UP: key = TK_KEY_UP; break;
        case VK_DOWN: key = TK_KEY_DOWN; break;
        case VK_HOME: key = TK_KEY_HOME; break;
        case VK_END: key = TK_KEY_END; break;
        case VK_DELETE: key = TK_KEY_DELETE; break;
        default: break;
        }
        if (key) {
            typed[0] = 0;
            ev_key = key;
            ev_ctrl = (GetKeyState(VK_CONTROL) & 0x8000) ? 1 : 0;
            pending = TK_KEY;
        }
        return 0;
    }
    default: break;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

int tkwin_open(const char *title, int width, int height, int font_size) {
    HINSTANCE inst = GetModuleHandleW(NULL);
    WNDCLASSW wc = {0};
    wc.lpfnWndProc = wndproc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    wc.lpszClassName = L"frtTkWindow";
    if (!RegisterClassW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        fprintf(stderr, "tk: cannot register the window class\n");
        return 1;
    }
    win_w = width > 0 ? width : 480;
    win_h = height > 0 ? height : 320;
    win_size = font_size > 0 ? font_size : 11;
    wchar_t wtitle[256];
    utf8_to_wide(title && *title ? title : "tk", wtitle, 256);
    RECT box = {0, 0, win_w, win_h};
    AdjustWindowRectEx(&box, WS_OVERLAPPEDWINDOW, FALSE, 0);
    hwnd = CreateWindowExW(0, L"frtTkWindow", wtitle, WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT,
                           box.right - box.left, box.bottom - box.top, NULL, NULL, inst, NULL);
    if (!hwnd) {
        fprintf(stderr, "tk: cannot create a window\n");
        return 1;
    }
    dpi = 96;
    HDC screen = GetDC(hwnd);
    if (screen) {
        int d = GetDeviceCaps(screen, LOGPIXELSY);
        if (d > 0) dpi = d;
        ReleaseDC(hwnd, screen);
    }
    make_back(win_w, win_h);
    make_font(win_size);
    typed[0] = 0;
    pending = TK_NONE;
    quit_seen = 0;
    ShowWindow(hwnd, SW_SHOW);
    UpdateWindow(hwnd);
    return 0;
}

void tkwin_close(void) {
    if (memdc) DeleteDC(memdc);
    if (membmp) DeleteObject(membmp);
    if (mono_font && mono_font != font) DeleteObject(mono_font);
    if (font) DeleteObject(font);
    memdc = NULL;
    membmp = NULL;
    font = NULL;
    mono_font = NULL;
    if (hwnd) DestroyWindow(hwnd);
    hwnd = NULL;
}

int tkwin_width(void) { return win_w; }
int tkwin_height(void) { return win_h; }
int tkwin_line_height(void) { return line_h; }

static int measure(HDC dc, const wchar_t *w) {
    SIZE s;
    if (!GetTextExtentPoint32W(dc, w, (int)wcslen(w), &s)) return 0;
    return (int)s.cx;
}

int tkwin_text_width(const char *s) {
    if (!memdc || !s || !*s) return 0;
    wchar_t w[1024];
    utf8_to_wide(s, w, 1024);
    HGDIOBJ old = SelectObject(memdc, font);
    int width = measure(memdc, w);
    SelectObject(memdc, old);
    return width;
}

void tkwin_set_title(const char *title) {
    if (!hwnd) return;
    wchar_t w[256];
    utf8_to_wide(title && *title ? title : "tk", w, 256);
    SetWindowTextW(hwnd, w);
}

void tkwin_clear(int rgb) { tkwin_fill(0, 0, win_w, win_h, rgb); }

void tkwin_fill(int x, int y, int w, int h, int rgb) {
    if (!memdc || w <= 0 || h <= 0) return;
    RECT r = {x, y, x + w, y + h};
    HBRUSH b = CreateSolidBrush(colour(rgb));
    FillRect(memdc, &r, b);
    DeleteObject(b);
}

void tkwin_frame(int x, int y, int w, int h, int rgb) {
    if (!memdc || w <= 0 || h <= 0) return;
    HPEN pen = CreatePen(PS_SOLID, 1, colour(rgb));
    HGDIOBJ old_pen = SelectObject(memdc, pen);
    HGDIOBJ old_brush = SelectObject(memdc, GetStockObject(NULL_BRUSH));
    Rectangle(memdc, x, y, x + w, y + h);
    SelectObject(memdc, old_pen);
    SelectObject(memdc, old_brush);
    DeleteObject(pen);
}

int tkwin_text(int x, int y, const char *s, int rgb) {
    if (!memdc || !s || !*s) return 0;
    wchar_t w[1024];
    utf8_to_wide(s, w, 1024);
    HGDIOBJ old = SelectObject(memdc, font);
    SetTextColor(memdc, colour(rgb));
    TextOutW(memdc, x, y, w, (int)wcslen(w));
    int width = measure(memdc, w);
    SelectObject(memdc, old);
    return width;
}

int tkwin_mono_line_height(void) { return mono_h > 0 ? mono_h : 16; }

void tkwin_mono_text(int x, int y, const char *s, int rgb) {
    if (!memdc || !s || !*s) return;
    HFONT use = mono_font ? mono_font : font;
    HGDIOBJ old_font = SelectObject(memdc, use);
    SetTextColor(memdc, colour(rgb));
    int lh = tkwin_mono_line_height();
    int line = 0;
    const char *p = s;
    while (*p) {
        const char *nl = strchr(p, '\n');
        size_t n = nl ? (size_t)(nl - p) : strlen(p);
        if (n > 0) {
            char buf[2048];
            wchar_t w[2048];
            if (n < sizeof buf) {
                memcpy(buf, p, n);
                buf[n] = 0;
                utf8_to_wide(buf, w, 2048);
                TextOutW(memdc, x, y + line * lh, w, (int)wcslen(w));
            }
        }
        line++;
        if (!nl) break;
        p = nl + 1;
    }
    SelectObject(memdc, old_font);
}

void tkwin_clip(int x, int y, int w, int h) {
    if (!memdc) return;
    HRGN r = CreateRectRgn(x, y, x + (w > 0 ? w : 0), y + (h > 0 ? h : 0));
    SelectClipRgn(memdc, r);
    DeleteObject(r);
}

void tkwin_unclip(void) {
    if (!memdc) return;
    SelectClipRgn(memdc, NULL);
}

void tkwin_present(void) {
    if (!hwnd || !memdc) return;
    HDC win = GetDC(hwnd);
    if (win) {
        BitBlt(win, 0, 0, win_w, win_h, memdc, 0, 0, SRCCOPY);
        ReleaseDC(hwnd, win);
    }
}

int tkwin_wait(int timeout_ms) {
    if (!hwnd) return TK_NONE;
    DWORD start = GetTickCount();
    for (;;) {
        MSG m;
        while (PeekMessageW(&m, NULL, 0, 0, PM_REMOVE)) {
            TranslateMessage(&m);
            DispatchMessageW(&m);
            if (pending != TK_NONE || quit_seen == 2) break;
            if (m.message == WM_QUIT) return TK_CLOSE;
        }
        if (pending != TK_NONE) {
            int k = pending;
            pending = TK_NONE;
            if (k == TK_CLOSE) quit_seen = 2;
            return k;
        }
        if (timeout_ms == 0) return TK_NONE;
        if (timeout_ms > 0 && (int)(GetTickCount() - start) >= timeout_ms) return TK_NONE;
        MsgWaitForMultipleObjects(0, NULL, FALSE, 10, QS_ALLINPUT);
    }
}

int tkwin_mouse_x(void) { return ev_x; }
int tkwin_mouse_y(void) { return ev_y; }
int tkwin_key(void) { return ev_key; }
int tkwin_ctrl(void) { return ev_ctrl; }
const char *tkwin_typed(void) { return typed; }

#else /* ------------------------------------------------------------------ X11 */

#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>
#include <X11/Xft/Xft.h>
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
static XftFont *mono;
static int win_w, win_h, win_size;
static int line_h;
static Atom wm_delete;
static XIM xim;
static XIC xic;
static char typed[256];
static int ev_key, ev_x, ev_y, ev_ctrl;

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
    if (mono) {
        XftFontClose(dpy, mono);
        mono = NULL;
    }
    snprintf(name, sizeof name, "DejaVu Sans Mono:size=%d", size);
    mono = XftFontOpenName(dpy, scr, name);
    if (!mono) {
        snprintf(name, sizeof name, "monospace-%d", size);
        mono = XftFontOpenName(dpy, scr, name);
    }
    if (!mono) mono = font;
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
    if (mono && mono != font) XftFontClose(dpy, mono);
    if (font) XftFontClose(dpy, font);
    if (gc) XFreeGC(dpy, gc);
    if (win != None) XDestroyWindow(dpy, win);
    XCloseDisplay(dpy);
    dpy = NULL;
    win = None;
    back = None;
    xdraw = NULL;
    font = NULL;
    mono = NULL;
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

int tkwin_mono_line_height(void) {
    XftFont *f = mono ? mono : font;
    if (!f) return 16;
    return f->ascent + f->descent;
}

void tkwin_mono_text(int x, int y, const char *s, int rgb) {
    if (!xdraw || !s || !*s) return;
    XftFont *f = mono ? mono : font;
    if (!f) return;
    XftColor *c = colour(rgb);
    int lh = f->ascent + f->descent;
    int line = 0;
    const char *p = s;
    while (*p) {
        const char *nl = strchr(p, '\n');
        size_t n = nl ? (size_t)(nl - p) : strlen(p);
        if (n > 0) XftDrawStringUtf8(xdraw, c, f, x, y + line * lh + f->ascent, (const FcChar8 *)p, (int)n);
        line++;
        if (!nl) break;
        p = nl + 1;
    }
}

void tkwin_clip(int x, int y, int w, int h) {
    if (!xdraw) return;
    XRectangle r;
    r.x = (short)x;
    r.y = (short)y;
    r.width = (unsigned short)(w > 0 ? w : 0);
    r.height = (unsigned short)(h > 0 ? h : 0);
    XftDrawSetClipRectangles(xdraw, 0, 0, &r, 1);
    XSetClipRectangles(dpy, gc, 0, 0, &r, 1, Unsorted);
}

void tkwin_unclip(void) {
    if (!xdraw) return;
    XftDrawSetClip(xdraw, NULL);
    XSetClipMask(dpy, gc, None);
}

void tkwin_present(void) {
    if (!dpy || !xdraw) return;
    XCopyArea(dpy, back, win, gc, 0, 0, (unsigned)win_w, (unsigned)win_h, 0, 0);
    XFlush(dpy);
}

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

static int handle(XEvent *e) {
    switch (e->type) {
    case ClientMessage:
        if ((Atom)e->xclient.data.l[0] == wm_delete) return TK_CLOSE;
        return TK_NONE;
    case Expose:
        /* the window was uncovered (or mapped for the first time): the frame has
           to be copied to the window again, otherwise it stays black */
        if (e->xexpose.count == 0) return TK_EXPOSE;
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
        if (ev_ctrl) return TK_NONE;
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
            if (e.type == KeyPress && xic) XSetICFocus(xic);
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
        if (rc <= 0) return TK_NONE;
    }
}

int tkwin_mouse_x(void) { return ev_x; }
int tkwin_mouse_y(void) { return ev_y; }
int tkwin_key(void) { return ev_key; }
int tkwin_ctrl(void) { return ev_ctrl; }
const char *tkwin_typed(void) { return typed; }

#endif
