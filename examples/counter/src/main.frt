use tk

fn main():
    var w := tk.window("frt tk - counter", 480, 340)
    if not w.open():
        print("cannot open the window (is DISPLAY set?)")
        return

    w.heading("tkinter-like, with frt")
    sayi := w.label("0")
    artir := w.button("+ 1")
    sifirla := w.button("reset")
    w.separator()
    w.label("what is your name? (type and press Enter)")
    ad := w.entry("")
    mesaj := w.label("")

    var n := 0
    while w.open():
        ev := w.next()
        if ev.kind == tk.CLOSE:
            stop
        if w.clicked(ev, artir):
            n += 1
            w.set_text(sayi, "{n}")
        elif w.clicked(ev, sifirla):
            n = 0
            w.set_text(sayi, "0")
        elif w.key_pressed(ev, tk.KEY_ESCAPE):
            stop
        elif w.key_pressed(ev, tk.KEY_ENTER):
            kim := w.text(ad)
            if kim.len == 0:
                w.set_text(mesaj, "hello!")
            else:
                w.set_text(mesaj, "hello, {kim}!")
    w.close()
