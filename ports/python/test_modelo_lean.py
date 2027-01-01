"""Cruza libslider.so con el modelo en Lean (formal/): mismas diapositivas y misma navegación.

Necesita el ejecutable del modelo (`make lean`); sin él, los tests se omiten.
CASOS_LEAN=20000 cambia el número de documentos aleatorios y SEMILLA_LEAN la semilla.
"""
import contextlib
import ctypes
import glob
import os
import random
import subprocess
import tempfile
import unittest

RAIZ = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
MODELO = os.path.join(RAIZ, "formal", ".lake", "build", "bin", "slides-modelo")
CASOS = int(os.environ.get("CASOS_LEAN", "2000"))
SEMILLA = int(os.environ.get("SEMILLA_LEAN", "314"))
IMAGEN = 10

LINEAS = [
    b"", b"", b"", b"   ", b"\t", b"texto", b"  texto con sangr\xc3\xada  ",
    b"# T\xc3\xadtulo", b"# Otro", b"## Sub", b"## Sub dos", b"### H3", b"#### H4", b"##### H5",
    b"###### H6", b"####### siete", b"#sin espacio", b"# ", b"#",
    b"- uno", b"  - dos", b"    - cuatro", b"   - tres", b"\t- tab", b"-", b"- ", b"  - ",
    b"- [ ] no", b"- [x] si", b"- [X] si", b"- [y] raro", b"  - [ ] anidada",
    b"1. uno", b"12) doce", b"a) letra", b"iv.\tromano", b"Sr. Nadie", b"XII) doce",
    b"ivx1. no", b"1a. no", b"Fin. no", b"\t- [x] tab", b" - uno", b" \t- mixta", b"- a) letra", b"S. letra",
    b"1234. largo", b"1.pegado",
    b"> cita", b">pegada", b"!img.png", b"!", b"![alt](a.png)", b"![a](b(c).png)", b"![a](b(c.png)",
    b'![a]( x.png "t\xc3\xadtulo")', b"![]()", b"![a] (b)", b"| a | b |", b"| a | | c", b"|---|:-:|",
    b"|", b"||", b"| " + b"x" * 300 + b" | y |", b"|" + b"c|" * 20,
    b"```", b"```", b"```c", b"  ```py", b"````", b"int x = 1;  ",
    b"<!-- pause -->", b"<!--pause-->", b"<!-- pause", b"<!-- transition: fade -->",
    b"<!-- img: width=50% -->", b"<!-- notes: hola -->", b"<!-- note: abierta", b"fin -->",
    b"<!-- NOTES:", b"<!-- comentario -->", b"texto <!-- pause -->", b"texto <!-- notes: x --> y",
    b"<!-- slide-type: cover -->", b"<!-- slide-type: end -->", b"<!-- slide-type: markdown -->",
    b"<!-- slide-type:", b"categoria: X", b"----", b" --- ", b"-- -",
    b"z" * 1022, b"z" * 1023, b"z" * 1024, b"# " + b"\xc3\xb1" * 700, b" " * 1023 + b"# x",
]
FRONTMATTER = [
    b"theme: nord", b"autosplit: false", b"autosplit: off", b"autosplit: auto", b"autosplit:no",
    b"colors:", b"  bg: #112233", b"  autosplit: false", b"raro: 1", b"sin dos puntos", b"", b"colors: x",
]


def documento(rnd):
    """Documento aleatorio; algunos rozan los límites de líneas y de diapositivas."""
    res = []
    if rnd.random() < 0.2:
        res += [b"---"] + rnd.choices(FRONTMATTER, k=rnd.randrange(5)) + [b"---"]
    dialecto = rnd.sample(LINEAS, rnd.randint(2, 12))
    separa = rnd.random() < 0.5
    for _ in range(rnd.randrange(1, 40)):
        azar = rnd.random()
        if separa and azar < 0.15:
            res.append(b"---")
        elif azar < 0.18:
            res += [rnd.choice(dialecto)] * rnd.randint(8, 20)
        elif azar < 0.20:
            # Alrededor de AUTOSPLIT_HARD_LINES y MAX_LINES
            res += [b"```c"] + [b"x"] * rnd.randint(115, 130) + [b"```"]
        else:
            res.append(rnd.choice(dialecto))
    if rnd.random() < 0.02:
        # Alrededor de MAX_SLIDES
        res += rnd.choice([[b"---", b"a"], [b"# a", b"b"]]) * rnd.randint(250, 260)
    fin = rnd.choice([b"\n", b"\n", b"\r\n"])
    return fin.join(res) + rnd.choice([fin, b""]) or b"\n"


@contextlib.contextmanager
def sin_avisos():
    """Calla los avisos del C, que escribe directamente en el descriptor 2."""
    copia = os.dup(2)
    nulo = os.open(os.devnull, os.O_WRONLY)
    os.dup2(nulo, 2)
    try:
        yield
    finally:
        os.dup2(copia, 2)
        os.close(copia)
        os.close(nulo)


@unittest.skipUnless(os.path.exists(MODELO), "modelo de Lean sin compilar (make lean)")
class TestModeloLean(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = ctypes.CDLL(os.path.join(RAIZ, "libslider.so"))
        p, i, s = ctypes.c_void_p, ctypes.c_int, ctypes.c_char_p
        pi = ctypes.POINTER(i)
        for nombre, args, res in [
            ("slider_load", [s], p), ("slider_free", [p], None), ("slider_get_count", [p], i),
            ("slider_step", [p, i], i), ("slider_steps", [p, i], i),
            ("slider_goto", [p, pi, i], None),
            ("slider_advance", [p, pi], i), ("slider_retreat", [p, pi], i),
            ("slider_test_get_auto_split", [p], i), ("slider_test_get_layout", [p, i], i),
            ("slider_test_get_nlines", [p, i], i), ("slider_test_get_line_type", [p, i, i], i),
            ("slider_test_get_line_text", [p, i, i], s),
            ("slider_test_get_line_marker", [p, i, i], s),
            ("slider_test_get_line_ncols", [p, i, i], i),
            ("slider_test_get_line_col", [p, i, i, i], s),
        ]:
            f = getattr(cls.lib, nombre)
            f.argtypes, f.restype = args, res

    def _carga(self, ruta):
        with sin_avisos():
            s = self.lib.slider_load(os.fsencode(ruta))
        self.assertTrue(s, ruta)
        return s

    def _vuelca_c(self, ruta):
        """Mismo formato que slides-modelo."""
        lib, s = self.lib, self._carga(ruta)
        n = lib.slider_get_count(s)
        res = [f"A {lib.slider_test_get_auto_split(s)} {n}"]
        for d in range(n):
            res.append(f"D {lib.slider_test_get_layout(s, d)} {lib.slider_steps(s, d)}")
            for k in range(lib.slider_test_get_nlines(s, d)):
                cols = ",".join(lib.slider_test_get_line_col(s, d, k, c).hex()
                                for c in range(lib.slider_test_get_line_ncols(s, d, k)))
                res.append("L %d [%s] [%s] [%s]" % (
                    lib.slider_test_get_line_type(s, d, k),
                    lib.slider_test_get_line_text(s, d, k).hex(),
                    lib.slider_test_get_line_marker(s, d, k).hex(), cols))
        lib.slider_free(s)
        return res

    def _vuelca_modelo(self, rutas):
        """Un volcado por archivo."""
        res = []
        for i in range(0, len(rutas), 200):
            salida = subprocess.run([MODELO, *rutas[i:i + 200]], check=True,
                                    capture_output=True, text=True).stdout
            for linea in salida.splitlines():
                if linea.startswith("A "):
                    res.append([])
                res[-1].append(linea)
        return res

    @staticmethod
    def _igual(c, modelo):
        if c == modelo:
            return True
        # El C antepone la carpeta del .md a las imágenes que existen
        tipo = f"L {IMAGEN} ["
        barra = b"/".hex()
        return len(c) == len(modelo) and all(
            x == y or (x.startswith(tipo) and y.startswith(tipo) and
                       x.endswith(barra + y[len(tipo):]))
            for x, y in zip(c, modelo))

    def _compara(self, rutas):
        modelos = self._vuelca_modelo(rutas)
        self.assertEqual(len(modelos), len(rutas))
        for ruta, modelo in zip(rutas, modelos):
            c = self._vuelca_c(ruta)
            if self._igual(c, modelo):
                continue
            k = next((k for k, (x, y) in enumerate(zip(c, modelo)) if x != y),
                     min(len(c), len(modelo)))
            with open(ruta, "rb") as f:
                doc = f.read()
            self.fail(f"{ruta}: el C y el modelo difieren en la línea {k} del volcado\n"
                      f"  C:      {c[k:k + 1]}\n  modelo: {modelo[k:k + 1]}\n"
                      f"  documento: {doc[:3000]!r}")

    def test_archivos_del_repositorio(self):
        rutas = [r for patron in ("*.md", "examples/*.md", "docs/**/*.md", "remote/*.md", "skills/**/*.md")
                 for r in glob.glob(os.path.join(RAIZ, patron), recursive=True)]
        self.assertGreater(len(rutas), 10)
        self._compara(rutas)

    def test_documentos_aleatorios(self):
        rnd = random.Random(SEMILLA)
        with tempfile.TemporaryDirectory() as tmp:
            rutas = []
            for i in range(CASOS):
                rutas.append(os.path.join(tmp, f"{i}.md"))
                with open(rutas[-1], "wb") as f:
                    f.write(documento(rnd))
            self._compara(rutas)

    def test_navegacion(self):
        rnd = random.Random(SEMILLA)
        lib = self.lib
        for _ in range(40):
            pausas = [rnd.randrange(4) for _ in range(rnd.randint(1, 6))]
            ordenes = [rnd.choice(["a", "a", "a", "r", "r", f"g{rnd.randint(-2, 8)}"])
                       for _ in range(80)]
            doc = "\n---\n".join("x\n" + "<!-- pause -->\ny\n" * p for p in pausas)
            with tempfile.NamedTemporaryFile("w", suffix=".md") as f:
                f.write(doc)
                f.flush()
                s = self._carga(f.name)
            cur = ctypes.c_int(0)
            lib.slider_goto(s, ctypes.byref(cur), 0)
            res = []
            for o in ordenes:
                if o == "a":
                    ok = lib.slider_advance(s, ctypes.byref(cur))
                elif o == "r":
                    ok = lib.slider_retreat(s, ctypes.byref(cur))
                else:
                    lib.slider_goto(s, ctypes.byref(cur), int(o[1:]))
                    ok = 1
                res.append(f"{ok} {cur.value} {lib.slider_step(s, cur.value)}")
            lib.slider_free(s)
            modelo = subprocess.run([MODELO, "--nav", ",".join(map(str, pausas)), ",".join(ordenes)],
                                    check=True, capture_output=True, text=True).stdout.splitlines()
            self.assertEqual(res, modelo, (pausas, ordenes))


if __name__ == "__main__":
    unittest.main()
