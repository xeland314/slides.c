import ctypes
import os
import re
import tempfile
import unittest
import zlib

from c_slides_bindings import CSlides
from cairo_helpers import (create_context, create_image_surface,
                           destroy_context, destroy_surface)

W, H = 1280, 720


class TestLinks(unittest.TestCase):
    """Zonas clicables y enlaces del PDF para [texto](url)."""

    @classmethod
    def setUpClass(cls):
        lib_path = os.path.abspath(
            os.path.join(os.path.dirname(__file__), "../..", "libslider.so")
        )
        cls.cs = CSlides(lib_path)
        cls.lib = cls.cs.lib
        cls.lib.links_hit.argtypes = [ctypes.c_double, ctypes.c_double]
        cls.lib.links_hit.restype = ctypes.c_char_p
        cls.lib.links_record.argtypes = [ctypes.c_int]

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()

    def tearDown(self):
        self.tmp.cleanup()

    def _load(self, md):
        path = os.path.join(self.tmp.name, "t.md")
        with open(path, "w", encoding="utf-8") as f:
            f.write(md)
        return self.cs.load(path)

    def _zones(self, md, record=True):
        """Renderiza la primera slide y devuelve {url: [puntos que la activan]}"""
        s = self._load(md)
        sfc = create_image_surface(W, H)
        cr = create_context(sfc)
        self.lib.links_clear()
        self.lib.links_record(1 if record else 0)
        self.lib.slider_render.argtypes = [
            ctypes.c_void_p, ctypes.c_int, ctypes.c_void_p,
            ctypes.c_int, ctypes.c_int, ctypes.c_double]
        self.lib.slider_render(s, 0, cr, W, H, 0.0)
        self.lib.links_record(0)
        zones = {}
        for y in range(0, H, 4):
            for x in range(0, W, 4):
                u = self.lib.links_hit(x, y)
                if u:
                    zones.setdefault(u.decode(), []).append((x, y))
        self.lib.links_clear()
        destroy_context(cr)
        destroy_surface(sfc)
        self.cs.free(s)
        return zones

    def test_every_line_type(self):
        md = (
            "# [a](https://x.y/titulo)\n## [a](https://x.y/sub)\n"
            "### [a](https://x.y/h3)\n[a](https://x.y/cuerpo)\n"
            "> [a](https://x.y/cita)\n- [a](https://x.y/b1)\n"
            "  - [a](https://x.y/b2)\n1. [a](https://x.y/num)\n"
            "- [ ] [a](https://x.y/tarea)\n\n"
            "| A | B |\n| --- | --- |\n| x | [a](https://x.y/tabla) |\n"
        )
        esperado = {"titulo", "sub", "h3", "cuerpo", "cita", "b1", "b2",
                    "num", "tarea", "tabla"}
        self.assertEqual({u.rsplit("/", 1)[1] for u in self._zones(md)}, esperado)

    def test_zone_is_only_the_link_text(self):
        z = self._zones("palabras antes [enlace](https://x.y) palabras después\n")
        xs = [x for x, _ in z["https://x.y"]]
        self.assertGreater(min(xs), 150)
        self.assertLess(max(xs) - min(xs), 150)

    def test_wrapped_link_covers_several_lines(self):
        z = self._zones("[" + "palabra " * 40 + "fin](https://x.y)\n")
        ys = [y for _, y in z["https://x.y"]]
        self.assertGreater(max(ys) - min(ys), 40)

    def test_only_web_and_mail_are_clickable(self):
        z = self._zones(
            "[a](javascript:alert) [b](file:///etc/passwd) [c](otro.md) "
            "[d](#ancla) [e](mailto:a@b.c) [f](HTTPS://x.y)\n")
        self.assertEqual(set(z), {"mailto:a@b.c", "HTTPS://x.y"})

    def test_url_is_escaped(self):
        z = self._zones("[a](https://x.y/ñ'$(id)`z)\n")
        self.assertEqual(set(z), {"https://x.y/%C3%B1%27$(id)%60z"})

    def test_not_recorded_by_default(self):
        self.assertEqual(self._zones("[a](https://x.y)\n", record=False), {})

    def test_pdf_contains_links(self):
        s = self._load("# T\n\n[uno](https://x.y/a'ñ)\n\n---\n\n- [dos](https://x.y/b)\n"
                       "- [local](otro.md)\n")
        out = os.path.join(self.tmp.name, "t.pdf")
        self.assertEqual(self.cs.export_pdf(s, out, 800, 600), 0)
        self.cs.free(s)
        with open(out, "rb") as f:
            raw = f.read()
        data = raw
        for m in re.finditer(rb"stream\r?\n(.*?)endstream", raw, re.S):
            try:
                data += zlib.decompress(m.group(1))
            except zlib.error:
                pass
        uris = set(re.findall(rb"/URI\s*\((.*?)\)", data))
        self.assertEqual(uris, {b"https://x.y/a%27%C3%B1", b"https://x.y/b"})


if __name__ == "__main__":
    unittest.main()
