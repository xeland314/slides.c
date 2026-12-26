"""Control remoto en Windows de extremo a extremo: slides.exe --remote y slides-remote.exe.

Abre una ventana: necesita un escritorio. Compila antes los dos programas."""

import ctypes
import json
import os
import re
import shutil
import socket
import subprocess
import sys
import tempfile
import time
import unittest
import urllib.error
import urllib.request

REPO = os.path.abspath(os.path.join(os.path.dirname(__file__), "../..")).replace("/", "\\")
SLIDES = os.path.join(REPO, "slides.exe")
BRIDGE = os.path.join(REPO, "remote", "server", "slides-remote.exe")
WM_CLOSE = 0x0010


def wait_for(cond, what, seconds=15):
    end = time.monotonic() + seconds
    while time.monotonic() < end:
        value = cond()
        if value:
            return value
        time.sleep(0.1)
    raise AssertionError(f"no llegó a tiempo: {what}")


@unittest.skipUnless(sys.platform == "win32", "solo Windows")
class TestRemoteWin32(unittest.TestCase):
    def setUp(self):
        self.procs = []
        base = tempfile.mkdtemp().replace("/", "\\")
        self.addCleanup(shutil.rmtree, base, True)
        self.addCleanup(self.stop)
        self.dir = os.path.join(base, "Charlas ñ")
        os.makedirs(os.path.join(self.dir, "sub"))
        self.write("intro.md", "# Uno\n\n- a\n\n<!-- pause -->\n\n- b\n\n<!-- notes: Hola ñ -->\n\n---\n\n# Dos\n")
        self.write("sub/Otra 日本.md", "# Otra\n\n---\n\n# Fin\n")
        self.write("../fuera.md", "# Fuera\n")
        # Carpeta de datos propia, con tilde: el socket y la base de datos van dentro
        self.env = dict(os.environ, LOCALAPPDATA=os.path.join(base, "Datos ñ"))
        os.makedirs(self.env["LOCALAPPDATA"])
        self.sock = os.path.join(self.env["LOCALAPPDATA"], "c-slides", "c-slides.sock")
        self.log = os.path.join(base, "slides.log")
        self.token = None

    def write(self, rel, text):
        with open(os.path.join(self.dir, rel), "w", encoding="utf-8") as f:
            f.write(text)

    def stop(self):
        for p in self.procs:
            if p.poll() is None:
                p.kill()
            p.wait()
            if p.stdout:
                p.stdout.close()

    def start_slides(self):
        with open(self.log, "ab") as log:
            p = subprocess.Popen([SLIDES, "--remote", os.path.join(self.dir, "intro.md")],
                                 env=self.env, stdout=log, stderr=log)
        self.procs.append(p)
        return p

    def slides_log(self):
        with open(self.log, encoding="utf-8", errors="replace") as f:
            return f.read()

    def start_bridge(self):
        with socket.socket() as s:
            s.bind(("127.0.0.1", 0))
            port = s.getsockname()[1]
        p = subprocess.Popen([BRIDGE, "-addr", f"127.0.0.1:{port}", "-discover", ""],
                             env=self.env, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
        self.procs.append(p)
        self.url = f"http://127.0.0.1:{port}"
        for line in p.stdout:
            m = re.search(r"PIN[^\d]*\x1b\[1m(\d+)", line.decode("utf-8", "replace"))
            if m:
                return m.group(1)
        raise AssertionError("slides-remote no mostró el PIN")

    def http(self, path, body=None):
        """(código, respuesta): JSON ya leído, o los bytes si es otra cosa."""
        req = urllib.request.Request(self.url + path)
        if self.token:
            req.add_header("Authorization", "Bearer " + self.token)
        if body is not None:
            req.data = json.dumps(body).encode()
            req.add_header("Content-Type", "application/json")
        try:
            with urllib.request.urlopen(req, timeout=10) as r:
                data, code, kind = r.read(), r.status, r.headers["Content-Type"]
        except urllib.error.HTTPError as e:
            with e:
                data, code, kind = e.read(), e.code, e.headers["Content-Type"]
        return code, json.loads(data) if kind.startswith("application/json") else data

    def command(self, action, **kw):
        code, st = self.http("/api/command", {"action": action, **kw})
        self.assertEqual(code, 200, st)
        return st["slide"], st["step"]

    def test_end_to_end(self):
        slides = self.start_slides()
        wait_for(lambda: "Escuchando" in self.slides_log() or slides.poll() is not None, "el socket")
        self.assertIsNone(slides.poll(), self.slides_log())
        pin = self.start_bridge()

        self.assertEqual(self.http("/api/status")[0], 401)
        code, r = self.http("/api/pair", {"pin": pin, "device": "Prueba"})
        self.assertEqual(code, 200, r)
        self.token = r["token"]

        code, st = self.http("/api/status")
        self.assertEqual(code, 200, st)
        self.assertTrue(st["running"], self.slides_log())
        self.assertEqual((st["root"], st["file"], st["name"]), ("Charlas ñ", "intro.md", "intro.md"))
        self.assertEqual((st["slide"], st["count"], st["step"], st["steps"]), (0, 2, 0, 1))
        self.assertEqual((st["title"], st["notes"].strip(), st["mode"]), ("Uno", "Hola ñ", "presenter"))
        self.assertEqual(st["tabs"], ["intro.md"])

        # Navegar, también por partes y contra los topes
        self.assertEqual(self.command("next"), (0, 1))
        self.assertEqual(self.command("next"), (1, 0))
        self.assertEqual(self.command("next"), (1, 0))
        self.assertEqual(self.command("first"), (0, 0))
        self.assertEqual(self.command("last"), (1, 0))
        self.assertEqual(self.command("goto", slide=0), (0, 0))

        code, jpg = self.http("/api/preview?slide=1&width=320")
        self.assertEqual((code, jpg[:3]), (200, b"\xff\xd8\xff"))
        self.assertGreater(len(jpg), 1000)

        # Abrir: solo dentro de la carpeta. Sustituye a la que estaba
        code, lst = self.http("/api/presentations")
        self.assertEqual([i["path"] for i in lst["items"]], ["intro.md", "sub/Otra 日本.md"])
        code, st = self.http("/api/open", {"path": "sub/Otra 日本.md"})
        self.assertEqual((code, st.get("file"), st.get("title")), (200, "sub/Otra 日本.md", "Otra"), st)
        self.assertEqual(st["tabs"], ["sub/Otra 日本.md"])
        for bad in ("../fuera.md", os.path.join(os.path.dirname(self.dir), "fuera.md"), "nope.md"):
            with self.subTest(open=bad):
                self.assertEqual(self.http("/api/open", {"path": bad})[0], 400)
        self.assertEqual(self.http("/api/status")[1]["file"], "sub/Otra 日本.md")
        # Volver a abrir la misma no la reinicia
        self.assertEqual(self.command("next"), (1, 0))
        self.assertEqual(self.http("/api/open", {"path": "sub/Otra 日本.md"})[1]["slide"], 1)

        # Otra instancia no pisa el socket en uso
        second = self.start_slides()
        wait_for(lambda: "Ya hay otra instancia" in self.slides_log(), "el aviso de la segunda instancia")
        second.kill()
        second.wait()
        self.assertTrue(self.http("/api/status")[1]["running"])

        # Si slides muere, el puente lo dice; el socket abandonado se reemplaza
        slides.kill()
        slides.wait()
        self.assertTrue(os.path.lexists(self.sock))
        self.assertFalse(self.http("/api/status")[1]["running"])
        slides = self.start_slides()
        wait_for(lambda: self.http("/api/status")[1]["running"], "slides de nuevo")

        # Al cerrar la ventana no queda el socket
        find = ctypes.windll.user32.FindWindowW
        find.restype = ctypes.c_void_p
        hwnd = wait_for(lambda: find("CSlidesWinClass", None), "la ventana")
        ctypes.windll.user32.PostMessageW(ctypes.c_void_p(hwnd), WM_CLOSE, None, None)
        self.assertEqual(slides.wait(10), 0)
        self.assertFalse(os.path.lexists(self.sock))

    def test_refuses_regular_file(self):
        os.makedirs(os.path.dirname(self.sock))
        with open(self.sock, "w") as f:
            f.write("importante")
        self.start_slides()
        wait_for(lambda: "no es un socket" in self.slides_log(), "el aviso")
        with open(self.sock) as f:
            self.assertEqual(f.read(), "importante")


if __name__ == "__main__":
    unittest.main()
