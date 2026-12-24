use tk

fn main():
    var w := tk.window("frt tk — sayaç", 480, 340)
    if not w.open():
        print("pencere açılamadı (DISPLAY yok mu?)")
        return

    baslik := w.heading("tkinter gibi, frt ile — şğüıöç")
    sayi := w.label("0")
    artir := w.button("+ 1")
    sifirla := w.button("sıfırla")
    ipucu := w.label("adın nedir? (yazıp Enter’a bas)")
    ad := w.entry("")
    mesaj := w.label("")

    var n := 0
    while w.open():
        ev := w.next()
        if ev.kind == tk.CLOSE:
            stop
        if ev.kind == tk.CLICK:
            if ev.id == artir:
                n += 1
                w.set_text(sayi, "{n}")
            elif ev.id == sifirla:
                n = 0
                w.set_text(sayi, "0")
        elif ev.kind == tk.KEY and ev.key == tk.KEY_ENTER:
            if ev.id == ad:
                w.set_text(mesaj, "merhaba, {w.text(ad)}!")
            elif ev.id >= 0:
                w.set_text(mesaj, "{w.text(ev.id)}")

    w.close()
