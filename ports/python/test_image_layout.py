"""Tamaño y posición de las imágenes: width+height, float= y logo fijo."""
import ctypes
import ctypes.util
import os
import sys
import tempfile
import unittest

sys.path.append(os.path.dirname(os.path.abspath(__file__)))
from c_slides_bindings import CSlides, ImgFloat
from cairo_helpers import (create_context, create_image_surface,
                           destroy_context, destroy_surface)

W, H = 1280, 720
MARGIN_X, RIGHT = 80, 1200      # zona útil horizontal
ROJO, VERDE = (255, 0, 0), (0, 255, 0)


class TestImageLayout(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.cs = CSlides(os.path.abspath(
            os.path.join(os.path.dirname(__file__), "../..", "libslider.so")))
        cls.cairo = ctypes.CDLL(ctypes.util.find_library("cairo"))
        cls.cairo.cairo_image_surface_get_data.argtypes = [ctypes.c_void_p]
        cls.cairo.cairo_image_surface_get_data.restype = ctypes.c_void_p

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.rojo = self._ppm("rojo.ppm", 200, 100, ROJO)
        self.verde = self._ppm("verde.ppm", 100, 50, VERDE)

    def _ppm(self, name, w, h, rgb):
        path = os.path.join(self.tmp.name, name)
        with open(path, "wb") as f:
            f.write(b"P6 %d %d 255\n" % (w, h) + bytes(rgb) * (w * h))
        return path

    def _load(self, content):
        path = os.path.join(self.tmp.name, "a.md")
        with open(path, "w", encoding="utf-8") as f:
            f.write(content)
        s = self.cs.load(path)
        self.assertTrue(bool(s))
        self.addCleanup(self.cs.free, s)
        return s

    def _render(self, slider, idx=0):
        sf = create_image_surface(W, H)
        cr = create_context(sf)
        self.cs.render_slide(slider, idx, cr, W, H, 1e6)
        data = ctypes.string_at(self.cairo.cairo_image_surface_get_data(sf), W * H * 4)
        destroy_context(cr)
        destroy_surface(sf)
        return data

    @staticmethod
    def _bbox(data, match):
        """(x0, y0, x1, y1) inclusive de los píxeles que cumplen match(r, g, b)."""
        xs, ys = [], []
        for y in range(H):
            row = data[y * W * 4:(y + 1) * W * 4]
            hit = [x for x in range(W) if match(row[x*4+2], row[x*4+1], row[x*4])]
            if hit:
                ys.append(y)
                xs += (hit[0], hit[-1])
        return (min(xs), ys[0], max(xs), ys[-1]) if ys else None

    def _color(self, data, rgb):
        return self._bbox(data, lambda *p: p == rgb)

    def _near(self, got, want):
        """Iguales salvo 1 px por lado: el borde de una imagen escalada se suaviza."""
        for g, w in zip(got, want, strict=True):
            self.assertAlmostEqual(g, w, delta=2, msg=f"{got} != {want}")

    def _size(self, box):
        return box[2] - box[0] + 1, box[3] - box[1] + 1

    def test_width_and_height_resize(self):
        s = self._load(f"<!-- img: width=400, height=60 -->\n!{self.rojo}\n")
        self._near(self._size(self._color(self._render(s), ROJO)), (400, 60))

    def test_float_parsed(self):
        s = self._load(f"<!-- img: float=right -->\n!{self.rojo}\n"
                       f"<!-- img: float=left -->\n!{self.rojo}\n"
                       f"<!-- img: radius=3 -->\n!{self.rojo}\n")
        got = [self.cs.test_get_img_cfg_float(s, 0, i) for i in range(3)]
        self.assertEqual(got, [ImgFloat.RIGHT, ImgFloat.LEFT, ImgFloat.NONE])

    def test_float_right_leaves_text_beside(self):
        s = self._load(f"<!-- img: float=right, width=400 -->\n!{self.rojo}\n"
                       + "palabra " * 60 + "\n")
        data = self._render(s)
        img = self._color(data, ROJO)
        self._near(self._size(img), (400, 200))
        self._near(img[2:3], (RIGHT - 1,))
        # En las filas de la imagen, el texto no la alcanza
        rows = data[img[1] * W * 4:(img[3] + 1) * W * 4]
        texto = [i // 4 % W for i in range(0, len(rows), 4)
                 if min(rows[i:i+3]) > 128]
        self.assertTrue(texto)
        self.assertLess(max(texto), img[0])

    def test_float_left_shifts_content(self):
        s = self._load(f"<!-- img: float=left, width=400 -->\n!{self.rojo}\n!{self.verde}\n")
        data = self._render(s)
        img, sig = self._color(data, ROJO), self._color(data, VERDE)
        self._near(img[:1], (MARGIN_X,))
        self.assertGreater(sig[0], img[2])
        self._near(sig[1:2], img[1:2])     # empieza a la misma altura

    def test_full_width_after_float(self):
        ancha = self._ppm("ancha.ppm", RIGHT - MARGIN_X, 30, VERDE)
        s = self._load(f"---\nautosplit: false\n---\n<!-- img: float=right, height=40 -->\n!{self.rojo}\n"
                       f"# Título\n\n!{ancha}\n")
        box = self._color(self._render(s), VERDE)
        self._near((box[0], box[2]), (MARGIN_X, RIGHT - 1))

    def test_float_width_is_limited(self):
        s = self._load(f"<!-- img: float=right, width=100% -->\n!{self.rojo}\ntexto\n")
        w, _ = self._size(self._color(self._render(s), ROJO))
        self.assertLessEqual(w, (RIGHT - MARGIN_X) * 0.7 + 1)

    def test_logo_on_every_slide(self):
        s = self._load(f'---\nlogo: "{self.rojo}"\nlogo-height: 50\n---\n'
                       "# Uno\n\n---\n\n# Dos\n")
        for i in range(2):
            box = self._color(self._render(s, i), ROJO)
            self._near(box, (RIGHT - 100, 60, RIGHT - 1, 109))

    def test_missing_logo_is_ignored(self):
        s = self._load("---\nlogo: no_existe.png\n---\n# Uno\n")
        self._render(s)
        self.assertEqual(self.cs.test_get_logo(s), "")

    def test_keys_after_colors_block(self):
        s = self._load('---\ncolors:\n  bg: "#ff0000"\n\n  title: "#00ff00"\n'
                       "scale: 1.7\nfont: Liberation Sans\nlogo: a.png\n---\n# Uno\n")
        self.assertAlmostEqual(self.cs.get_font_scale(s), 1.7)
        self.assertEqual(self.cs.test_get_logo(s), "a.png")

    def test_unindented_colors_still_work(self):
        a = self._load('---\ncolors:\nbg: "#112233"\n---\n# Uno\n')
        b = self._load('---\ncolors:\n  bg: "#112233"\n---\n# Uno\n')
        self.assertEqual(self._render(a), self._render(b))


if __name__ == "__main__":
    unittest.main()
