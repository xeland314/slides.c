"""Arranca ./slides de verdad en X11 (Xvfb) y Wayland (weston sin pantalla) y lo
maneja por el socket del control remoto. Sin esos programas se omite, salvo en CI."""
import json
import os
import shutil
import signal
import socket
import subprocess
import sys
import tempfile
import time
import unittest

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "../.."))
SLIDES = os.path.join(ROOT, "slides")
MD = "# Uno\n\n---\n\n# Dos\n\n---\n\n# Tres\n"


def wait_for(cond, seconds=10):
    end = time.monotonic() + seconds
    while time.monotonic() < end:
        if cond():
            return True
        time.sleep(0.05)
    return False


@unittest.skipIf(sys.platform == "win32", "el control remoto solo existe en POSIX")
class TestBackends(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.dir = tmp.name
        self.sock = os.path.join(self.dir, "s.sock")
        self.md = os.path.join(self.dir, "a.md")
        with open(self.md, "w", encoding="utf-8") as f:
            f.write(MD)
        self.env = {k: v for k, v in os.environ.items()
                    if k not in ("DISPLAY", "WAYLAND_DISPLAY", "WAYLAND_SOCKET")}
        self.env["XDG_RUNTIME_DIR"] = self.dir

    def _need(self, program, define):
        if not os.path.exists(SLIDES):
            self.skipTest("falta compilar slides")
        with open(SLIDES, "rb") as f:
            built = define in f.read()
        if shutil.which(program) and built:
            return
        if os.environ.get("CI"):
            self.fail(f"en CI hacen falta {program} y slides con ese soporte")
        self.skipTest(f"sin {program} o sin ese soporte en slides")

    def _spawn(self, args, **kw):
        p = subprocess.Popen(args, env=self.env, stdout=subprocess.DEVNULL,
                             stderr=subprocess.DEVNULL, **kw)
        self.addCleanup(p.wait)
        self.addCleanup(p.kill)
        return p

    def _cmd(self, line):
        with socket.socket(socket.AF_UNIX) as s:
            s.settimeout(5)
            s.connect(self.sock)
            s.sendall(line.encode() + b"\n")
            data = b""
            while not data.endswith(b"\n"):
                chunk = s.recv(65536)
                if not chunk:
                    break
                data += chunk
        return json.loads(data)

    def _drive(self, backend):
        p = self._spawn([SLIDES, self.md, "--backend", backend, "--presenter",
                         "--remote", "--remote-socket", self.sock])
        self.assertTrue(wait_for(lambda: os.path.exists(self.sock) or p.poll() is not None))
        self.assertIsNone(p.poll(), "slides terminó al arrancar")
        self.assertEqual(self._cmd("status")["count"], 3)
        self.assertEqual(self._cmd("next")["slide"], 1)
        time.sleep(0.5)     # la transición se dibuja entera
        self.assertEqual(self._cmd("last")["slide"], 2)
        self.assertTrue(self._cmd("preview 0 320")["jpg"])
        p.send_signal(signal.SIGTERM)
        self.assertEqual(p.wait(10), 0)
        self.assertFalse(os.path.exists(self.sock))

    def test_x11(self):
        self._need("Xvfb", b"_NET_WM_STATE_FULLSCREEN")
        r, w = os.pipe()    # Xvfb elige un número libre y lo escribe al estar listo
        self._spawn(["Xvfb", "-displayfd", str(w), "-screen", "0", "1600x1000x24"], pass_fds=[w])
        os.close(w)
        with os.fdopen(r) as f:
            num = f.readline().strip()
        self.assertTrue(num, "Xvfb no arrancó")
        self.env["DISPLAY"] = ":" + num
        self._drive("x11")

    def test_wayland(self):
        self._need("weston", b"zxdg_decoration_manager_v1")
        self._spawn(["weston", "--backend=headless", "--renderer=pixman", "--idle-time=0",
                     "--socket=wl-test"])
        self.assertTrue(wait_for(lambda: os.path.exists(os.path.join(self.dir, "wl-test"))),
                        "weston no arrancó")
        self.env["WAYLAND_DISPLAY"] = "wl-test"
        self._drive("wayland")

    def test_no_display(self):
        self._need("true", b"--backend")
        p = subprocess.run([SLIDES, self.md], env=self.env, capture_output=True, timeout=10)
        self.assertEqual(p.returncode, 1)

    def test_unknown_backend(self):
        self._need("true", b"--backend")
        p = subprocess.run([SLIDES, self.md, "--backend", "raro"], env=self.env,
                           capture_output=True, timeout=10)
        self.assertEqual(p.returncode, 1)
        self.assertIn(b"raro", p.stderr)


if __name__ == "__main__":
    unittest.main()
