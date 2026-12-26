"""Control remoto (--remote): parser de comandos, validación de rutas y socket."""

import ctypes
import json
import os
import socket
import sys
import tempfile
import threading
import unittest

PATH_MAX = 4096

RC_INVALID, RC_STATUS, RC_NEXT, RC_PREV, RC_FIRST, RC_LAST, RC_GOTO, RC_OPEN, RC_PREVIEW = range(9)


class RemoteCmd(ctypes.Structure):
    _fields_ = [
        ("kind", ctypes.c_int),
        ("arg", ctypes.c_int),
        ("width", ctypes.c_int),
        ("step", ctypes.c_int),
        ("path", ctypes.c_char * PATH_MAX),
        ("error", ctypes.c_char_p),
    ]


class Remote(ctypes.Structure):
    _fields_ = [
        ("fd", ctypes.c_int),
        ("sock_path", ctypes.c_char * 108),
        ("root", ctypes.c_char * PATH_MAX),
    ]


@unittest.skipIf(sys.platform == "win32", "el control remoto solo existe en POSIX")
class TestRemote(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        lib_path = os.path.abspath(
            os.path.join(os.path.dirname(__file__), "../..", "libslider.so")
        )
        lib = ctypes.CDLL(lib_path)
        lib.remote_parse.argtypes = [ctypes.c_char_p, ctypes.c_char_p, ctypes.POINTER(RemoteCmd)]
        lib.remote_parse.restype = ctypes.c_int
        lib.remote_json_str.argtypes = [ctypes.c_char_p, ctypes.c_size_t, ctypes.c_char_p]
        lib.remote_json_str.restype = ctypes.c_size_t
        lib.remote_open.argtypes = [ctypes.POINTER(Remote), ctypes.c_char_p, ctypes.c_char_p]
        lib.remote_open.restype = ctypes.c_int
        lib.remote_close.argtypes = [ctypes.POINTER(Remote)]
        lib.remote_accept.argtypes = [ctypes.POINTER(Remote), ctypes.POINTER(RemoteCmd)]
        lib.remote_accept.restype = ctypes.c_int
        lib.remote_reply.argtypes = [ctypes.c_int, ctypes.c_char_p]
        cls.lib = lib

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = os.path.realpath(self.tmp.name)
        os.makedirs(os.path.join(self.root, "sub", "deep"))
        for rel in ("a.md", "sub/b.markdown", "sub/deep/c.MD", "notes.txt"):
            with open(os.path.join(self.root, rel), "w") as f:
                f.write("# hola\n")
        # Un .md fuera de la raíz y un enlace simbólico que apunta a él
        self.outside = tempfile.NamedTemporaryFile(suffix=".md", delete=False)
        self.outside.close()
        os.symlink(self.outside.name, os.path.join(self.root, "link.md"))

    def tearDown(self):
        os.unlink(self.outside.name)
        self.tmp.cleanup()

    def parse(self, line, root=None):
        cmd = RemoteCmd()
        root = self.root if root is None else root
        kind = self.lib.remote_parse(line.encode(), root.encode(), ctypes.byref(cmd))
        self.assertEqual(kind, cmd.kind)
        return cmd

    # ── Comandos simples ────────────────────────────────────────────────────

    def test_simple_verbs(self):
        for verb, kind in (("status", RC_STATUS), ("next", RC_NEXT), ("prev", RC_PREV),
                           ("first", RC_FIRST), ("last", RC_LAST)):
            with self.subTest(verb=verb):
                cmd = self.parse(verb + "\n")
                self.assertEqual(cmd.kind, kind)
                self.assertIsNone(cmd.error)

    def test_unknown_and_empty(self):
        for line in ("", "nxt", "NEXT", "rm -rf /"):
            with self.subTest(line=line):
                cmd = self.parse(line)
                self.assertEqual(cmd.kind, RC_INVALID)
                self.assertTrue(cmd.error)

    def test_goto(self):
        self.assertEqual(self.parse("goto 0").arg, 0)
        cmd = self.parse("goto   12 \r\n")
        self.assertEqual((cmd.kind, cmd.arg), (RC_GOTO, 12))
        for bad in ("goto", "goto -1", "goto 3x", "goto abc"):
            with self.subTest(line=bad):
                self.assertEqual(self.parse(bad).kind, RC_INVALID)

    def test_preview(self):
        cmd = self.parse("preview 3 640\n")
        self.assertEqual((cmd.kind, cmd.arg, cmd.width, cmd.step), (RC_PREVIEW, 3, 640, -1))
        self.assertEqual(self.parse("preview 3 640 2\n").step, 2)
        self.assertEqual(self.parse("preview 0 1").width, 80)          # mínimo
        self.assertEqual(self.parse("preview 0 999999").width, 1280)   # máximo
        for bad in ("preview", "preview 1", "preview -1 300", "preview 1 0",
                    "preview 1 300x", "preview 1 300 5x", "preview 1 300 -1", "preview 1 300 5 6", "preview a b"):
            with self.subTest(line=bad):
                self.assertEqual(self.parse(bad).kind, RC_INVALID)

    # ── open: solo .md dentro de la carpeta raíz ────────────────────────────

    def test_open_inside_root(self):
        for rel in ("a.md", "sub/b.markdown", "sub/deep/c.MD"):
            with self.subTest(rel=rel):
                cmd = self.parse("open " + os.path.join(self.root, rel))
                self.assertEqual(cmd.kind, RC_OPEN)
                self.assertEqual(cmd.path.decode(), os.path.join(self.root, rel))

    def test_open_path_with_spaces(self):
        p = os.path.join(self.root, "con espacios.md")
        open(p, "w").close()
        cmd = self.parse("open " + p + "\n")
        self.assertEqual(cmd.kind, RC_OPEN)
        self.assertEqual(cmd.path.decode(), p)

    def test_open_rejects_outside_root(self):
        for p in (self.outside.name,
                  os.path.join(self.root, "sub", "..", "..", os.path.basename(self.outside.name)),
                  os.path.join(self.root, "link.md")):
            with self.subTest(path=p):
                cmd = self.parse("open " + p)
                self.assertEqual(cmd.kind, RC_INVALID)

    def test_open_rejects_sibling_prefix(self):
        # /tmp/raiz-otra no está dentro de /tmp/raiz
        sibling = self.root + "-otra"
        os.makedirs(sibling)
        try:
            p = os.path.join(sibling, "x.md")
            open(p, "w").close()
            self.assertEqual(self.parse("open " + p).kind, RC_INVALID)
        finally:
            os.unlink(p)
            os.rmdir(sibling)

    def test_open_rejects_non_markdown_and_missing(self):
        for p in (os.path.join(self.root, "notes.txt"), os.path.join(self.root, "sub"),
                  os.path.join(self.root, "nope.md"), ""):
            with self.subTest(path=p):
                self.assertEqual(self.parse("open " + p).kind, RC_INVALID)

    # ── JSON ────────────────────────────────────────────────────────────────

    def test_json_str_escapes(self):
        buf = ctypes.create_string_buffer(256)
        s = 'a "b" \\ c\nd\te\x01 ñ'
        self.lib.remote_json_str(buf, 256, s.encode())
        self.assertEqual(json.loads(buf.value.decode()), s)

    def test_json_str_truncates_safely(self):
        buf = ctypes.create_string_buffer(8)
        self.lib.remote_json_str(buf, 8, b"abcdefghijk")
        self.assertEqual(json.loads(buf.value.decode()), "abcde")

    # ── Socket ──────────────────────────────────────────────────────────────

    def test_socket_roundtrip(self):
        sock_path = os.path.join(self.root, "s.sock")
        r = Remote()
        self.assertEqual(self.lib.remote_open(ctypes.byref(r), sock_path.encode(), self.root.encode()), 0)
        try:
            self.assertEqual(os.stat(sock_path).st_mode & 0o777, 0o600)
            # Nada pendiente: no bloquea
            cmd = RemoteCmd()
            self.assertEqual(self.lib.remote_accept(ctypes.byref(r), ctypes.byref(cmd)), -1)

            result = {}

            def client():
                with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as c:
                    c.connect(sock_path)
                    c.sendall(b"goto 7\n")
                    result["reply"] = c.makefile().readline()

            th = threading.Thread(target=client)
            th.start()
            fd = -1
            for _ in range(200):
                fd = self.lib.remote_accept(ctypes.byref(r), ctypes.byref(cmd))
                if fd >= 0:
                    break
                threading.Event().wait(0.01)
            self.assertGreaterEqual(fd, 0)
            self.assertEqual((cmd.kind, cmd.arg), (RC_GOTO, 7))
            self.lib.remote_reply(fd, b'{"ok":true}')
            th.join(2)
            self.assertEqual(json.loads(result["reply"]), {"ok": True})

            # Una segunda instancia no pisa el socket en uso
            r2 = Remote()
            self.assertEqual(self.lib.remote_open(ctypes.byref(r2), sock_path.encode(), self.root.encode()), -1)
        finally:
            self.lib.remote_close(ctypes.byref(r))
        self.assertFalse(os.path.exists(sock_path))

    def test_stale_socket_is_replaced(self):
        sock_path = os.path.join(self.root, "stale.sock")
        s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        s.bind(sock_path)
        s.close()  # queda el archivo, sin nadie escuchando
        r = Remote()
        self.assertEqual(self.lib.remote_open(ctypes.byref(r), sock_path.encode(), self.root.encode()), 0)
        self.lib.remote_close(ctypes.byref(r))

    def test_refuses_regular_file(self):
        p = os.path.join(self.root, "a.md")
        r = Remote()
        self.assertEqual(self.lib.remote_open(ctypes.byref(r), p.encode(), self.root.encode()), -1)
        self.assertTrue(os.path.exists(p))


if __name__ == "__main__":
    unittest.main()
