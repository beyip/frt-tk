/* tk.h - the X11/Xft layer of the frt 'tk' package.
 * The frt side reads this header with 'import c' and draws every frame into
 * an off-screen pixmap that tkwin_present() copies to the window. */
#ifndef FRT_TK_H
#define FRT_TK_H

/* event kinds */
enum { TK_NONE, TK_CLICK, TK_KEY, TK_CLOSE, TK_RESIZE, TK_EXPOSE };

/* special keys; typed text arrives as UTF-8 instead (tkwin_typed) */
enum {
    TK_KEY_BACKSPACE = 1,
    TK_KEY_ENTER,
    TK_KEY_TAB,
    TK_KEY_ESCAPE,
    TK_KEY_LEFT,
    TK_KEY_RIGHT,
    TK_KEY_UP,
    TK_KEY_DOWN,
    TK_KEY_HOME,
    TK_KEY_END,
    TK_KEY_DELETE
};

/* 0 on success; a message on stderr and 1 when there is no display */
int tkwin_open(const char *title, int width, int height, int font_size);
void tkwin_close(void);

int tkwin_width(void);
int tkwin_height(void);
int tkwin_line_height(void);
int tkwin_text_width(const char *s);
int tkwin_mono_line_height(void); /* the line height of the monospace face */
void tkwin_set_title(const char *title);

/* drawing (colours are 0xRRGGBB) */
void tkwin_clear(int rgb);
void tkwin_fill(int x, int y, int w, int h, int rgb);
void tkwin_frame(int x, int y, int w, int h, int rgb);
int tkwin_text(int x, int y, const char *s, int rgb); /* y: top; returns the width */
/* the same in a monospace face; "\n" starts a new line, so blocks of text line up */
void tkwin_mono_text(int x, int y, const char *s, int rgb);
void tkwin_clip(int x, int y, int w, int h);
void tkwin_unclip(void);
void tkwin_present(void);

/* waits at most timeout_ms (-1: forever) and returns the event kind */
int tkwin_wait(int timeout_ms);
int tkwin_mouse_x(void);
int tkwin_mouse_y(void);
int tkwin_key(void);         /* TK_KEY_* or 0 */
int tkwin_ctrl(void);        /* Control is held down */
const char *tkwin_typed(void); /* the typed UTF-8 text, "" when there is none */

#endif
