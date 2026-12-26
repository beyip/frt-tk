## tk - windows, labels, buttons and text entries for frt, shaped like tkinter. ##
## Widgets belong to a tk.Window. w.next() draws the window, waits for one event ##
## and returns it, so a while loop takes the place of the tkinter mainloop: ##
#
#     use tk
#
#     fn main():
#         w := tk.window("Sayac", 420, 280)
#         sayi := w.label("0")
#         artir := w.button("+ 1")
#         while w.open():
#             ev := w.next()
#             if ev.kind == tk.CLOSE:
#                 break
#             if ev.kind == tk.CLICK and ev.id == artir:
#                 w.set_text(sayi, "1")
#
## frt has no closures, so a click is reported to the loop instead of calling a ##
## command function: compare ev.id with the handle the widget returned. ##
## The package draws with X11 and Xft and asks for them in frt.toml, so a ##
## project that depends on it needs nothing extra. ##
import c "../c/tk.h"

# ----- event kinds (the numbers match the enum in c/tk.h) -----
const NONE: i32 = 0
const CLICK: i32 = 1
const KEY: i32 = 2
const CLOSE: i32 = 3
const RESIZE: i32 = 4
const EXPOSE: i32 = 5

# ----- special keys (the numbers match the enum in c/tk.h) -----
const KEY_BACKSPACE: i32 = 1
const KEY_ENTER: i32 = 2
const KEY_TAB: i32 = 3
const KEY_ESCAPE: i32 = 4
const KEY_LEFT: i32 = 5
const KEY_RIGHT: i32 = 6
const KEY_UP: i32 = 7
const KEY_DOWN: i32 = 8
const KEY_HOME: i32 = 9
const KEY_END: i32 = 10
const KEY_DELETE: i32 = 11

# ----- widget kinds -----
const W_TITLE: u8 = 0
const W_LABEL: u8 = 1
const W_BUTTON: u8 = 2
const W_ENTRY: u8 = 3
const W_SEPARATOR: u8 = 4
const W_SPACE: u8 = 5
const W_PRE: u8 = 6

# ----- colours -----
const BG = 0x1e2030
const BG_INPUT = 0x11121a
const BG_BUTTON = 0x2c3049
const BORDER = 0x2f324f
const FG = 0xcad3f5
const ACCENT = 0xff8c42
const TITLE_FG = 0xeed49f

const PAD = 14
const BTN_PAD = 18
const GAP = 10
const MAX_CHARS = 200

struct Widget:
    id: i32
    kind: u8
    text: str
    x: i32
    y: i32
    w: i32
    h: i32
    inline: bool  # a button that shares its row with the one before it
    color: i32    # 0: the palette colour of the kind

struct Event:
    kind: i32
    id: i32
    text: str
    key: i32

struct Window:
    title: str
    width: i32
    height: i32
    font_size: i32
    widgets: List[Widget]
    focus: i32
    opened: bool
    next_id: i32

    # ----- widgets -----
    fn heading(edit self, text: str) -> i32:
        return self.add(W_TITLE, text)

    fn label(edit self, text: str) -> i32:
        return self.add(W_LABEL, text)

    fn button(edit self, text: str) -> i32:
        return self.add(W_BUTTON, text)

    fn entry(edit self, text: str) -> i32:
        return self.add(W_ENTRY, text)

    fn add(edit self, kind: u8, text: str) -> i32:
        id := self.next_id
        self.next_id += 1
        self.widgets.push(Widget(id: id, kind: kind, text: text, x: 0, y: 0, w: 0, h: 0, inline: false,
            color: 0))
        return id

    # A button that sits next to the previous inline button instead of in its
    # own row; rows wrap when they are full.
    fn button_inline(edit self, text: str) -> i32:
        id := self.add(W_BUTTON, text)
        i := self.find(id)
        if i >= 0:
            self.widgets[i as usize].inline = true
        return id

    # A horizontal line.
    fn separator(edit self) -> i32:
        return self.add(W_SEPARATOR, "")

    # Empty vertical space of the given height.
    fn space(edit self, pixels: i32) -> i32:
        id := self.add(W_SPACE, "")
        i := self.find(id)
        if i >= 0:
            self.widgets[i as usize].h = pixels
        return id

    # A block of text in a monospace face, drawn line by line. Rows line up with
    # each other, so ASCII art, tables and progress bars keep their shape. A
    # "\n" starts a new line.
    fn mono(edit self, text: str) -> i32:
        return self.add(W_PRE, text)

    # Another colour for one widget (a red error label, a highlighted score ...).
    fn set_color(edit self, id: i32, rgb: i32):
        i := self.find(id)
        if i < 0:
            return
        self.widgets[i as usize].color = rgb

    # ----- small helpers for the event loop -----
    fn clicked(view self, ev: Event, id: i32) -> bool:
        return ev.kind == CLICK and ev.id == id

    fn key_pressed(view self, ev: Event, key: i32) -> bool:
        return ev.kind == KEY and ev.key == key

    # the typed text of a key event ("" for other events)
    fn typed(view self, ev: Event) -> str:
        if ev.kind != KEY:
            return ""
        return ev.text

    # The index of a widget in this window, -1 when there is none.
    fn find(view self, id: i32) -> i32:
        if id < 0:
            return -1
        for i in 0..self.widgets.len:
            if self.widgets[i].id == id:
                return i as i32
        return -1

    fn set_text(edit self, id: i32, text: str):
        i := self.find(id)
        if i < 0:
            return
        self.widgets[i as usize].text = text

    fn text(view self, id: i32) -> str:
        i := self.find(id)
        if i < 0:
            return ""
        return self.widgets[i as usize].text

    fn focus_on(edit self, id: i32):
        self.focus = id

    # ----- the loop -----
    fn open(view self) -> bool:
        return self.opened

    # Draws the window, waits for an event (forever) and returns it.
    fn next(edit self) -> Event:
        return self.poll(-1)

    # The same, but waiting at most timeout_ms milliseconds (a frame tick).
    # When the window is uncovered it is drawn again at once, so it never stays black.
    fn poll(edit self, timeout_ms: i32) -> Event:
        self.draw()
        tkwin_present()
        var k := tkwin_wait(timeout_ms)
        while k == TK_EXPOSE:
            self.draw()
            tkwin_present()
            k = tkwin_wait(timeout_ms)
        return self.handle(k)

    fn handle(edit self, kind: i32) -> Event:
        if kind == TK_CLOSE:
            self.opened = false
            return Event(kind: TK_CLOSE, id: -1, text: "", key: 0)
        if kind == TK_RESIZE:
            return Event(kind: TK_RESIZE, id: -1, text: "", key: 0)
        if kind == TK_CLICK:
            hit := self.hit(tkwin_mouse_x(), tkwin_mouse_y())
            if hit < 0:
                self.focus = -1
                return Event(kind: TK_CLICK, id: -1, text: "", key: 0)
            w := self.widgets[hit as usize]
            if w.kind == W_ENTRY:
                self.focus = w.id
            return Event(kind: TK_CLICK, id: w.id, text: "", key: 0)
        if kind == TK_KEY:
            var typed := ""
            raw:
                typed = str_from_c(tkwin_typed())
            key := tkwin_key()
            i := self.find(self.focus)
            if i >= 0 and self.widgets[i as usize].kind == W_ENTRY:
                if key == 0:
                    self.type_into(i, typed)
                elif key == TK_KEY_BACKSPACE:
                    self.widgets[i as usize].text = drop_last(self.widgets[i as usize].text)
            return Event(kind: TK_KEY, id: self.focus, text: typed, key: key)
        return Event(kind: TK_NONE, id: -1, text: "", key: 0)

    fn type_into(edit self, i: i32, text: str):
        if text.len == 0:
            return
        if self.widgets[i as usize].text.char_count() >= MAX_CHARS:
            return
        self.widgets[i as usize].text = self.widgets[i as usize].text + text

    fn hit(view self, x: i32, y: i32) -> i32:
        var found := -1
        for i in 0..self.widgets.len:
            w := self.widgets[i]
            if found < 0 and w.h > 0:
                if x >= w.x and x < w.x + w.w and y >= w.y and y < w.y + w.h:
                    found = i as i32
        return found

    # ----- drawing -----
    fn layout(edit self):
        w := tkwin_width()
        self.height = tkwin_height()
        self.width = w
        lh := tkwin_line_height()
        var y := PAD
        var x := PAD
        var row_h := 0
        for i in 0..self.widgets.len:
            var wh := lh + 4
            k := self.widgets[i].kind
            if k == W_BUTTON:
                wh = lh + 16
            elif k == W_ENTRY:
                wh = lh + 12
            elif k == W_TITLE:
                wh = lh + 12
            elif k == W_SEPARATOR:
                wh = 1
            elif k == W_SPACE:
                wh = self.widgets[i].h
            elif k == W_PRE:
                wh = text_lines(self.widgets[i].text) * tkwin_mono_line_height() + 8
            var ww := w - PAD * 2
            if k == W_BUTTON and self.widgets[i].inline:
                ww = tkwin_text_width(self.widgets[i].text) + BTN_PAD * 2
                if x + ww > w - PAD:
                    y += row_h + GAP
                    x = PAD
                    row_h = 0
                self.widgets[i].x = x
                self.widgets[i].y = y
                self.widgets[i].w = ww
                self.widgets[i].h = wh
                if wh > row_h:
                    row_h = wh
                x += ww + GAP
            else:
                if row_h > 0:
                    y += row_h + GAP
                    x = PAD
                    row_h = 0
                self.widgets[i].x = PAD
                self.widgets[i].y = y
                self.widgets[i].w = ww
                self.widgets[i].h = wh
                y += wh + GAP

    fn draw(edit self):
        self.layout()
        tkwin_clear(BG)
        for i in 0..self.widgets.len:
            w := self.widgets[i]
            if w.kind != W_SPACE:
                if w.kind == W_SEPARATOR:
                    tkwin_fill(w.x, w.y, w.w, 1, BORDER)
                elif w.kind == W_TITLE:
                    tkwin_fill(w.x, w.y + w.h - 8, w.w, 2, ACCENT)
                    tkwin_text(w.x, w.y, w.text, if_color(w.color, TITLE_FG))
                elif w.kind == W_LABEL:
                    tkwin_text(w.x, w.y, w.text, if_color(w.color, FG))
                elif w.kind == W_PRE:
                    tkwin_fill(w.x, w.y, w.w, w.h, BG_INPUT)
                    tkwin_frame(w.x, w.y, w.w, w.h, BORDER)
                    tkwin_mono_text(w.x + 8, w.y + 4, w.text, if_color(w.color, FG))
                elif w.kind == W_BUTTON:
                    tkwin_fill(w.x, w.y, w.w, w.h, BG_BUTTON)
                    tkwin_frame(w.x, w.y, w.w, w.h, BORDER)
                    tw := tkwin_text_width(w.text)
                    tkwin_text(w.x + (w.w - tw) / 2, w.y + (w.h - tkwin_line_height()) / 2, w.text,
                        if_color(w.color, FG))
                elif w.kind == W_ENTRY:
                    tkwin_fill(w.x, w.y, w.w, w.h, BG_INPUT)
                    if self.focus == w.id:
                        tkwin_frame(w.x, w.y, w.w, w.h, ACCENT)
                    else:
                        tkwin_frame(w.x, w.y, w.w, w.h, BORDER)
                    ty := w.y + (w.h - tkwin_line_height()) / 2
                    tkwin_clip(w.x + 4, w.y + 1, w.w - 8, w.h - 2)
                    tkwin_text(w.x + 8, ty, w.text, if_color(w.color, FG))
                    if self.focus == w.id:
                        cx := w.x + 9 + tkwin_text_width(w.text)
                        tkwin_fill(cx, ty + 1, 1, tkwin_line_height() - 2, ACCENT)
                    tkwin_unclip()
        tkwin_unclip()

    fn close(view self):
        tkwin_close()

## The widget's own colour, or the kind's colour when it has none. ##
fn if_color(own: i32, fallback: i32) -> i32:
    if own == 0:
        return fallback
    return own

## A new window with the default font size. Check open() before the loop. ##
fn window(title: str, width: i32, height: i32) -> Window:
    return window_size(title, width, height, 11)

## The same, with another font size in points. ##
fn window_size(title: str, width: i32, height: i32, size: i32) -> Window:
    var w := Window(title: title, width: width, height: height, font_size: size, widgets: List[Widget](),
        focus: -1, opened: false, next_id: 0)
    if tkwin_open(title, width, height, size) == 0:
        w.opened = true
    return w

## The text without its last character, UTF-8 safe (an entry uses it too). ##
fn drop_last(s: str) -> str:
    if s.len == 0:
        return s
    var i: usize = 0
    var last: usize = 0
    while i < s.len:
        last = i
        i = s.next_char(i)
    return s[0..last]

## How many lines a text has ("a\nb" is 2). Used for the height of w.mono. ##
fn text_lines(s: str) -> i32:
    var n := 1
    var i: usize = 0
    while i < s.len:
        if s.byte_at(i) == '\n':
            n += 1
        i += 1
    return n
