"""Rutas en Windows: validación de `open` (remote_parse) y nombres con tildes en slides.exe."""

import ctypes
import os
import shutil
import subprocess
import sys
import tempfile
import unittest

REPO = os.path.abspath(os.path.join(os.path.dirname(__file__), "../.."))
PATH_MAX = 260   # el de MinGW
RC_INVALID, RC_OPEN = 0, 7


class RemoteCmd(ctypes.Structure):
    _fields_ = [
        ("kind", ctypes.c_int),
        ("arg", ctypes.c_int),
        ("width", ctypes.c_int),
        ("step", ctypes.c_int),
        ("path", ctypes.c_char * PATH_MAX),
        ("error", ctypes.c_char_p),
    ]


def junction(link, target):
    # mklink no acepta '/', que es lo que da el Python de MSYS2
    args = [p.replace("/", "\\") for p in (link, target)]
    subprocess.run(["cmd", "/c", "mklink", "/J", *args], check=True, capture_output=True)


@unittest.skipUnless(sys.platform == "win32", "solo Windows")
class TestRemotePathsWin32(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = ctypes.CDLL(os.path.join(REPO, "slider.dll"))
        cls.lib.remote_parse.argtypes = [ctypes.c_char_p, ctypes.c_char_p, ctypes.POINTER(RemoteCmd)]
        cls.lib.remote_parse.restype = ctypes.c_int
        cls.lib.path_real.argtypes = [ctypes.c_char_p, ctypes.c_char_p]
        cls.lib.path_real.restype = ctypes.c_char_p

    def setUp(self):
        base = tempfile.mkdtemp()
        self.addCleanup(shutil.rmtree, base, True)
        self.dir = os.path.join(base, "Raiz")
        self.outside = os.path.join(base, "fuera")
        for d in (os.path.join(self.dir, "sub"), self.outside, self.dir + "-otra"):
            os.makedirs(d)
        for p in ("Raiz/a.md", "Raiz/sub/Charla ñ.md", "Raiz/notas.txt", "fuera/o.md", "Raiz-otra/x.md"):
            with open(os.path.join(base, p), "w") as f:
                f.write("# hola\n")
        with open(os.path.join(self.dir, "notas.txt:oculto.md"), "w") as f:
            f.write("# oculto\n")
        junction(os.path.join(self.dir, "union"), self.outside)
        junction(os.path.join(self.dir, "interna"), os.path.join(self.dir, "sub"))
        self.root = self.real(self.dir)

    def real(self, path):
        r = self.lib.path_real(path.encode("mbcs"), ctypes.create_string_buffer(PATH_MAX))
        return r.decode("mbcs") if r else None

    def open(self, path):
        cmd = RemoteCmd()
        kind = self.lib.remote_parse(("open " + path).encode("mbcs"), self.root.encode("mbcs"),
                                     ctypes.byref(cmd))
        return kind, cmd.path.decode("mbcs")

    def test_path_real(self):
        self.assertTrue(self.root.endswith("/Raiz"), self.root)
        self.assertNotIn("\\", self.root)
        self.assertNotIn("~", self.root)   # sin nombres cortos 8.3
        self.assertEqual(self.real(self.dir.upper()), self.root)
        self.assertEqual(self.real(os.path.join(self.dir, "interna")), self.root + "/sub")
        self.assertIsNone(self.real(os.path.join(self.dir, "nope")))

    def test_open_inside(self):
        for p, want in ((r"a.md", "a.md"), ("A.MD", "a.md"), (r"sub\Charla ñ.md", "sub/Charla ñ.md"),
                        (r"sub\..\a.md", "a.md"), (r"interna\Charla ñ.md", "sub/Charla ñ.md")):
            with self.subTest(path=p):
                self.assertEqual(self.open(os.path.join(self.dir, p)), (RC_OPEN, self.root + "/" + want))

    def test_open_rejects(self):
        for p in (r"union\o.md", r"..\fuera\o.md", r"..\Raiz-otra\x.md", "notas.txt",
                  "notas.txt:oculto.md", "sub", "nope.md", "NUL"):
            with self.subTest(path=p):
                self.assertEqual(self.open(os.path.join(self.dir, p))[0], RC_INVALID)
        self.assertEqual(self.open("NUL")[0], RC_INVALID)


@unittest.skipUnless(sys.platform == "win32", "solo Windows")
class TestUnicodeNames(unittest.TestCase):
    """El manifiesto de slides.exe pide UTF-8: valen nombres de cualquier alfabeto."""

    def run_slides(self, *args):
        return subprocess.run([os.path.join(REPO, "slides.exe"), *args], cwd=self.dir,
                              capture_output=True, timeout=30)

    def setUp(self):
        self.dir = tempfile.mkdtemp(prefix="Presentación 日本 ")
        self.addCleanup(shutil.rmtree, self.dir, True)
        shutil.copy(os.path.join(REPO, "examples", "gato.jpg"), os.path.join(self.dir, "imágen Ω.jpg"))
        for name, img in (("charla ñ 日本.md", "imágen Ω.jpg"), ("sin imagen.md", "no existe.jpg")):
            with open(os.path.join(self.dir, name), "w", encoding="utf-8") as f:
                f.write(f"# Hola\n\n![x]({img})\n")

    def test_export(self):
        sizes = []
        for name in ("charla ñ 日本", "sin imagen"):
            r = self.run_slides(os.path.join(self.dir, name + ".md"), "--export", "pdf")
            self.assertEqual(r.returncode, 0, r.stderr.decode("utf-8", "replace"))
            pdf = os.path.join(self.dir, name + ".pdf")
            self.assertTrue(os.path.exists(pdf), os.listdir(self.dir))
            sizes.append(os.path.getsize(pdf))
        self.assertGreater(sizes[0], sizes[1] + 10000, "la imagen con tilde no salió")


if __name__ == "__main__":
    unittest.main()
