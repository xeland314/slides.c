"""<!-- pause -->: carga, navegación por partes y dibujo."""

import ctypes
import os
import tempfile
import unittest

from c_slides_bindings import CSlides

W, H = 640, 360


class TestPause(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.cs = CSlides(os.path.abspath(
            os.path.join(os.path.dirname(__file__), "../..", "libslider.so")))
        lib = cls.lib = cls.cs.lib
        ptr, i, pi = ctypes.c_void_p, ctypes.c_int, ctypes.POINTER(ctypes.c_int)
        for name, args, res in (
            ("slider_step", [ptr, i], i), ("slider_steps", [ptr, i], i),
            ("slider_goto", [ptr, pi, i], None),
            ("slider_advance", [ptr, pi], i), ("slider_retreat", [ptr, pi], i),
            ("slider_preview_step_jpg",
             [ptr, i, i, i, i, i, i, ctypes.POINTER(ctypes.c_void_p)], ctypes.c_size_t),
        ):
            fn = getattr(lib, name)
            fn.argtypes, fn.restype = args, res
        cls.libc = ctypes.CDLL(None)
        cls.libc.free.argtypes = [ptr]

    def load(self, text):
        with tempfile.NamedTemporaryFile("w", suffix=".md", delete=False, encoding="utf-8") as f:
            f.write(text)
        self.addCleanup(os.unlink, f.name)
        s = self.cs.load(f.name)
        self.assertTrue(s)
        self.addCleanup(self.cs.free, s)
        return ctypes.cast(s, ctypes.c_void_p)

    def shot(self, s, slide, step):
        out = ctypes.c_void_p()
        n = self.lib.slider_preview_step_jpg(s, slide, step, W, H, W, 90, ctypes.byref(out))
        self.assertGreater(n, 0)
        data = ctypes.string_at(out, n)
        self.libc.free(out)
        return data

    def test_steps(self):
        s = self.load("# A\n<!-- pause -->\n- uno\n\n<!--pause-->\n- dos\n---\n# B\n")
        self.assertEqual(self.lib.slider_steps(s, 0), 2)
        self.assertEqual(self.lib.slider_step(s, 0), 2)  # completa hasta que se navega
        self.assertEqual(self.lib.slider_steps(s, 1), 0)

    def test_useless_pauses_are_dropped(self):
        for md, want in (
            ("# A\n<!-- pause -->\n", 0),                          # nada detrás
            ("# A\n<!-- pause -->\n\n<!-- pause -->\n- x\n", 1),   # nada entre dos
            ("<!-- pause -->\n# A\n", 1),                          # empieza en blanco
            ("```\n<!-- pause -->\n```\n", 0),                     # es código
            ("# A\n<!-- pausar -->\n- x\n", 0),
            ("# A\n<!-- pause -->\n<!-- img: fit=background -->\n!f.png\n", 0),
            ("<!-- slide-type: cover -->\n# A\n<!-- pause -->\n## B\n", 0),
            ("# A\n" + "<!-- pause -->\n- x\n" * 40, 32),
        ):
            with self.subTest(md=md[:40]):
                s = self.load("---\nautosplit: false\n---\n" + md)
                self.assertEqual(self.lib.slider_steps(s, 0), want)

    def test_navigation(self):
        s = self.load("# A\n<!-- pause -->\n- a\n---\n# B\n---\n"
                      "<!-- transition: fade -->\n# C\n<!-- pause -->\n- c\n")
        cur = ctypes.c_int(0)
        where = lambda: (cur.value, self.lib.slider_step(s, cur.value))
        go = lambda fn: (fn(s, ctypes.byref(cur)), where())
        self.lib.slider_goto(s, ctypes.byref(cur), 0)
        self.assertEqual(where(), (0, 0))
        adv, ret = self.lib.slider_advance, self.lib.slider_retreat
        for want in ((0, 1), (1, 0), (2, 0)):
            self.assertEqual(go(adv), (1, want))
        self.assertEqual(self.cs.lib.slider_test_get_transition_type(s), 1)  # fade al entrar
        self.assertEqual(go(adv), (1, (2, 1)))
        self.assertEqual(self.cs.lib.slider_test_get_transition_type(s), 0)  # y no entre partes
        self.assertEqual(go(adv), (0, (2, 1)))
        for want in ((2, 0), (1, 0), (0, 1), (0, 0)):  # hacia atrás, A llega completa
            self.assertEqual(go(ret), (1, want))
        self.assertEqual(go(ret), (0, (0, 0)))
        self.lib.slider_goto(s, ctypes.byref(cur), 99)
        self.assertEqual(where(), (2, 0))

    def test_render(self):
        s = self.load("---\nautosplit: false\n---\n# A\n- uno\n<!-- pause -->\n- dos\n")
        only = self.load("---\nautosplit: false\n---\n# A\n- uno\n")
        full = self.load("---\nautosplit: false\n---\n# A\n- uno\n- dos\n")
        self.assertEqual(self.shot(s, 0, 0), self.shot(only, 0, -1))
        self.assertEqual(self.shot(s, 0, 1), self.shot(full, 0, -1))
        self.assertEqual(self.shot(s, 0, -1), self.shot(full, 0, -1))
        cur = ctypes.c_int(0)
        self.lib.slider_goto(s, ctypes.byref(cur), 0)
        self.assertEqual(self.shot(s, 0, -1), self.shot(full, 0, -1))  # la miniatura no depende
        self.assertEqual(self.lib.slider_step(s, 0), 0)                # ni cambia lo que se ve

    def test_table_by_rows_keeps_widths(self):
        head = "---\nautosplit: false\n---\n| a | b |\n|---|---|\n| 1 | 2 |\n"
        s = self.load(head + "<!-- pause -->\n| una celda mucho más larga | 3 |\n")
        self.assertEqual(self.lib.slider_steps(s, 0), 1)
        # Con los anchos definitivos: distinta de la tabla corta por sí sola
        self.assertNotEqual(self.shot(s, 0, 0), self.shot(self.load(head), 0, -1))
        self.assertNotEqual(self.shot(s, 0, 0), self.shot(s, 0, 1))


if __name__ == "__main__":
    unittest.main()
