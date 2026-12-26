"""Diseños cover/end, render estático y miniaturas JPG."""
import ctypes
import os
import sys
import tempfile
import unittest

sys.path.append(os.path.dirname(os.path.abspath(__file__)))
from c_slides_bindings import CSlides, LineType

MARKDOWN, COVER, END = range(3)


class TestLayouts(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.cs = CSlides(os.path.abspath(
            os.path.join(os.path.dirname(__file__), "../..", "libslider.so")))

    def _load(self, content):
        with tempfile.NamedTemporaryFile("w", suffix=".md", delete=False, encoding="utf-8") as f:
            f.write(content)
        self.addCleanup(os.unlink, f.name)
        s = self.cs.load(f.name)
        self.assertTrue(bool(s))
        self.addCleanup(self.cs.free, s)
        return s

    def _jpg(self, s, i=0, w=1280, h=720, out=320):
        return self.cs.preview_jpg(s, i, w, h, out)

    def test_slide_type_is_per_slide(self):
        s = self._load("<!-- slide-type: cover -->\n# A\n---\n# B\n---\n"
                       "<!-- slide-type: end -->\n# C\n---\n<!-- slide-type: raro -->\n# D\n")
        self.assertEqual([self.cs.test_get_layout(s, i) for i in range(4)],
                         [COVER, MARKDOWN, END, MARKDOWN])

    def test_directive_inside_inline_code_is_text(self):
        s = self._load("# A\n- `<!-- slide-type: cover -->` es la portada\n\n---\n# B\n")
        self.assertEqual(self.cs.test_get_layout(s, 0), MARKDOWN)
        self.assertEqual(self.cs.test_get_line_type(s, 0, 1), LineType.BULLET1)

    def test_fields_are_not_content(self):
        s = self._load("<!-- slide-type: cover -->\n# A\n## B\ncategoria: X\nhandle: @y\nraro: z\n---\n# C\n")
        self.assertEqual(self.cs.test_get_nlines(s, 0), 2)

    def test_fields_change_the_result(self):
        base = "<!-- slide-type: {} -->\n# Uno / Dos\n{}\n---\n# B\n"
        for tipo, campo in (("cover", "categoria: Taller"), ("cover", "icono: Z"),
                            ("cover", "handle: @y"), ("end", "descripcion: Texto"),
                            ("end", "botones: A, B")):
            with self.subTest(campo=campo):
                sin = self._jpg(self._load(base.format(tipo, "")))
                con = self._jpg(self._load(base.format(tipo, campo)))
                self.assertNotEqual(sin, con)

    def test_extreme_content_does_not_crash(self):
        s = self._load("---\nscale: 5\n---\n<!-- slide-type: cover -->\n# " + "palabra " * 100 +
                       "\nicono: no_existe.png\n---\n<!-- slide-type: end -->\n"
                       "botones: " + ",".join("abcdefghij") + ", ,\n---\n<!-- slide-type: end -->\n")
        for i in range(3):
            self.assertTrue(self._jpg(s, i))
            self.assertTrue(self._jpg(s, i, 100, 100, 80))

    def test_preview_keeps_aspect_ratio(self):
        s = self._load("# A\n---\n# B\n")
        jpg = self._jpg(s, 0, 1600, 1000, 400)
        self.assertEqual(jpg[:2], b"\xff\xd8")
        sof = jpg.index(b"\xff\xc0")
        h, w = (int.from_bytes(jpg[sof + o:sof + o + 2], "big") for o in (5, 7))
        self.assertEqual((w, h), (400, 250))

    def test_preview_ignores_transition(self):
        # Con transición, el primer fotograma sería la diapositiva anterior
        s = self._load("# A\n---\n<!-- transition: fade -->\n# B\n")
        t = self._load("# A\n---\n# B\n")
        self.assertEqual(self._jpg(s, 1), self._jpg(t, 1))

    def test_preview_out_of_range(self):
        s = self._load("# A\n---\n# B\n")
        self.assertIsNone(self._jpg(s, 2))
        self.assertIsNone(self._jpg(s, -1))
        self.assertIsNone(self._jpg(s, 0, 0, 0))


if __name__ == "__main__":
    unittest.main()
