"""Modelo compacto, GIF fotograma a fotograma y cache de transición."""
import ctypes
import os
import platform
import struct
import tempfile
import unittest

import cairo_helpers as ch
from c_slides_bindings import CSlides, TransitionType

W, H = 640, 360
ROJO, VERDE, AZUL = (255, 0, 0), (0, 255, 0), (0, 0, 255)


def _frame(x, w, color, disposal, size=8):
    """Fotograma de un color. LZW sin comprimir: un 'clear' cada dos píxeles."""
    bits = []
    for i in range(w * size):
        for code in ([4] if i % 2 == 0 else []) + [color]:
            bits += [(code >> b) & 1 for b in range(3)]
    bits += [1, 0, 1]  # fin
    bits += [0] * (-len(bits) % 8)
    data = bytes(sum(bits[i + b] << b for b in range(8)) for i in range(0, len(bits), 8))
    return (b"\x21\xf9\x04" + struct.pack("<BHBB", disposal << 2, 10, 0, 0) +
            b"\x2c" + struct.pack("<HHHHB", x, 0, w, size, 0) +
            b"\x02" + bytes([len(data)]) + data + b"\x00")


def make_gif(frames):
    pal = bytes(ROJO + VERDE + AZUL + (0, 0, 0))
    return (b"GIF89a" + struct.pack("<HHBBB", 8, 8, 0x81, 0, 0) + pal +
            b"".join(_frame(*f) for f in frames) + b"\x3b")


class TestMemory(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.cs = CSlides(os.path.abspath(
            os.path.join(os.path.dirname(__file__), "../..", "libslider.so")))

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)

    def _load(self, content):
        path = os.path.join(self.tmp.name, "t.md")
        with open(path, "w", encoding="utf-8") as f:
            f.write(content)
        s = self.cs.load(path)
        self.assertTrue(bool(s))
        self.addCleanup(self.cs.free, s)
        return s

    def _render(self, s, index, t):
        """Devuelve los bytes BGRA de la diapositiva en el instante t (ms)."""
        cairo = ch._load_cairo()
        cairo.cairo_image_surface_get_data.argtypes = [ctypes.c_void_p]
        cairo.cairo_image_surface_get_data.restype = ctypes.c_void_p
        cairo.cairo_surface_flush.argtypes = [ctypes.c_void_p]
        sf = ch.create_image_surface(W, H)
        cr = ch.create_context(sf)
        self.cs.lib.slider_render(s, index, cr, W, H, ctypes.c_double(t))
        cairo.cairo_surface_flush(sf)
        data = ctypes.string_at(cairo.cairo_image_surface_get_data(sf), W * H * 4)
        ch.destroy_context(cr)
        ch.destroy_surface(sf)
        return data

    def _gif_colors(self, s, t):
        """Color de la mitad izquierda y derecha de un GIF de 8x8 centrado."""
        data = self._render(s, 0, t)
        out = []
        for x in (W // 2 - 2, W // 2 + 2):
            b, g, r = data[(64 * W + x) * 4:][:3]
            out.append((r, g, b))
        return out

    def _gif_deck(self, data):
        gif = os.path.join(self.tmp.name, "a.gif")
        with open(gif, "wb") as f:
            f.write(data)
        return self._load(f"!{gif}\n")

    def test_gif_frames_any_order(self):
        s = self._gif_deck(make_gif([(0, 8, 0, 1), (0, 8, 1, 1), (0, 8, 2, 1)]))
        esperado = {0: ROJO, 99: ROJO, 100: VERDE, 250: AZUL, 300: ROJO, 450: VERDE}
        for t in (0, 100, 250, 99, 450, 300, 0):   # adelante, atrás y en bucle
            self.assertEqual(self._gif_colors(s, t), [esperado[t]] * 2, t)
        self.assertEqual(self.cs.lib.slider_test_get_line_has_anim(s, 0), 1)

    def test_gif_disposal_previous(self):
        """Disposal 3: cada fotograma se borra y vuelve el anterior"""
        s = self._gif_deck(make_gif([(0, 8, 0, 1), (0, 4, 1, 3), (4, 4, 2, 3)]))
        self.assertEqual(self._gif_colors(s, 0), [ROJO, ROJO])
        self.assertEqual(self._gif_colors(s, 150), [VERDE, ROJO])
        self.assertEqual(self._gif_colors(s, 250), [ROJO, AZUL])

    def test_gif_damaged_keeps_good_frames(self):
        ok = make_gif([(0, 8, 0, 1), (0, 8, 1, 1)])[:-1]
        malo = _frame(0, 8, 2, 1).replace(b"\x2c\x00\x00", b"\x2c\xff\x00")
        s = self._gif_deck(ok + malo + b"\x3b")
        self._render(s, 0, 250)    # descubre el fotograma dañado y recorta
        self.assertEqual(self._gif_colors(s, 0), [ROJO, ROJO])
        self.assertEqual(self._gif_colors(s, 150), [VERDE, VERDE])
        self.assertEqual(self._gif_colors(s, 250), [ROJO, ROJO])  # bucle de 200 ms

    def test_gif_not_a_gif(self):
        s = self._gif_deck(b"esto no es un gif")
        self._render(s, 0, 0)      # aviso en pantalla, sin fallar

    def test_image_survives_other_slider(self):
        """Liberar una presentación no descarga las imágenes de las demás"""
        gif = os.path.join(self.tmp.name, "a.gif")
        a = self._gif_deck(make_gif([(0, 8, 0, 1)]))
        self.assertEqual(self._gif_colors(a, 0), [ROJO, ROJO])
        md = os.path.join(self.tmp.name, "t.md")
        b = self.cs.load(md)
        self.assertEqual(self._gif_colors(b, 0), [ROJO, ROJO])
        os.remove(gif)               # ya no se puede volver a leer
        self.cs.free(b)
        self.assertEqual(self._gif_colors(a, 0), [ROJO, ROJO])

    def test_reload_picks_up_changed_image(self):
        gif = os.path.join(self.tmp.name, "a.gif")
        a = self._gif_deck(make_gif([(0, 8, 0, 1)]))
        self.assertEqual(self._gif_colors(a, 0), [ROJO, ROJO])
        with open(gif, "wb") as f:
            f.write(make_gif([(0, 8, 1, 1)]))
        os.utime(gif, (1, 1))
        b = self._load(f"!{gif}\n")  # otra presentación con la misma imagen
        self.assertEqual(self._gif_colors(b, 0), [VERDE, VERDE])

    def test_more_than_max_slides(self):
        s = self._load("\n---\n".join(f"# {i}" for i in range(300)))
        self.assertEqual(self.cs.get_count(s), 256)
        self.assertEqual(self.cs.lib.slider_test_get_nlines(s, 255), 1)

    def test_line_lengths(self):
        """Los textos se guardan enteros alrededor del límite de 1023 bytes"""
        for n in (1, 500, 1021, 1022):
            s = self._load("x" * n + "\n# fin\n")
            self.cs.lib.slider_test_get_line_text.restype = ctypes.c_char_p
            self.assertEqual(self.cs.lib.slider_test_get_line_text(s, 0, 0), b"x" * n)

    def test_transition_follows_theme_and_slides(self):
        """Lo dibujado en cache no se reutiliza si cambia algo visible"""
        s = self._load("# A\n\n---\n# B\n\n---\n# C\n")

        def mitad(frm, to):
            self.cs.lib.slider_test_set_transition_type(s, TransitionType.FADE)
            self.cs.lib.slider_test_set_transition_from(s, frm)
            return self._render(s, to, 150)

        base = mitad(0, 1)
        self.assertEqual(base, mitad(0, 1))
        self.assertNotEqual(base, mitad(0, 2))
        self.cs.set_theme(s, "light")
        claro = mitad(0, 1)
        self.assertNotEqual(base, claro)
        self.cs.set_font_scale(s, 1.5)
        self.assertNotEqual(claro, mitad(0, 1))

    @unittest.skipUnless(platform.libc_ver()[0] == "glibc", "usa mallinfo2")
    def test_small_deck_uses_little_heap(self):
        class Info(ctypes.Structure):
            _fields_ = [(n, ctypes.c_size_t) for n in
                        ("arena", "ordblks", "smblks", "hblks", "hblkhd",
                         "usmblks", "fsmblks", "uordblks", "fordblks", "keepcost")]
        libc = ctypes.CDLL(None)
        if not hasattr(libc, "mallinfo2"):
            self.skipTest("glibc sin mallinfo2")
        libc.mallinfo2.restype = Info
        usado = lambda: (lambda i: i.uordblks + i.hblkhd)(libc.mallinfo2())
        antes = usado()
        self._load("\n---\n".join(f"# {i}\n- a\n- b" for i in range(10)))
        self.assertLess(usado() - antes, 256 * 1024)


if __name__ == "__main__":
    unittest.main()
