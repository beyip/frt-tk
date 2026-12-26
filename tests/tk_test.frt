use std.test
use std.sys
use lib

fn test_drop_last_ascii():
    test.assert_eq(lib.drop_last("abc"), "ab")

fn test_drop_last_utf8():
    # one byte, two bytes and three bytes at the end
    test.assert_eq(lib.drop_last("a"), "")
    test.assert_eq(lib.drop_last("ça"), "ç")
    test.assert_eq(lib.drop_last("şğ"), "ş")
    test.assert_eq(lib.drop_last("日本"), "日")

fn test_drop_last_empty():
    test.assert_eq(lib.drop_last(""), "")

fn test_colours_are_opaque():
    # the palette of the package: dark background, light text
    test.assert_ne(lib.BG, lib.FG)

fn test_window_without_display():
    # in a place without a display the window stays closed instead of failing
    d := sys.env("DISPLAY")
    if d == none:
        w := lib.window("test", 100, 100)
        test.assert_eq(w.open(), false)

fn test_if_color():
    test.assert_eq(lib.if_color(0, 7), 7)
    test.assert_eq(lib.if_color(0xff0000, 7), 0xff0000)

fn test_clicked_helper():
    var w := lib.window("test", 100, 100)
    id := w.label("x")
    ev := lib.Event(kind: lib.CLICK, id: id, text: "", key: 0)
    test.assert_eq(w.clicked(ev, id), true)
    test.assert_eq(w.clicked(ev, id + 1), false)

fn test_key_helpers():
    var w := lib.window("test", 100, 100)
    ev := lib.Event(kind: lib.KEY, id: -1, text: "a", key: lib.KEY_ENTER)
    test.assert_eq(w.key_pressed(ev, lib.KEY_ENTER), true)
    test.assert_eq(w.key_pressed(ev, lib.KEY_ESCAPE), false)
    test.assert_eq(w.typed(ev), "a")
    bos := lib.Event(kind: lib.CLICK, id: 0, text: "", key: 0)
    test.assert_eq(w.typed(bos), "")

fn test_new_widgets_have_ids():
    var w := lib.window("test", 100, 100)
    s := w.separator()
    sp := w.space(10)
    a := w.button_inline("a")
    b := w.button_inline("b")
    l := w.label("x")
    w.set_color(l, 0xff0000)
    test.assert_ne(s, sp)
    test.assert_ne(a, b)
    test.assert_ne(s, a)

fn test_text_lines():
    test.assert_eq(lib.text_lines(""), 1)
    test.assert_eq(lib.text_lines("a"), 1)
    test.assert_eq(lib.text_lines("a\nb"), 2)
    test.assert_eq(lib.text_lines("a\nb\nc"), 3)

fn test_mono_widget():
    var w := lib.window("test", 100, 100)
    m := w.mono("+-+\n| |\n+-+")
    test.assert_eq(w.text(m), "+-+\n| |\n+-+")
    w.set_color(m, 0x00ff00)
    test.assert_ne(m, -1)
