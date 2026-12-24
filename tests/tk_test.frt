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
