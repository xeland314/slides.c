"""Conversor de PowerPoint (tools/pptx2slides.py) con un .pptx mínimo hecho aquí."""

import contextlib
import importlib.util
import io
import os
import struct
import tempfile
import unittest
import zipfile
import zlib

from c_slides_bindings import CSlides

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "../.."))
spec = importlib.util.spec_from_file_location("pptx2slides", os.path.join(ROOT, "tools", "pptx2slides.py"))
p2s = importlib.util.module_from_spec(spec)
spec.loader.exec_module(p2s)

NS = ('xmlns:p="http://schemas.openxmlformats.org/presentationml/2006/main" '
      'xmlns:a="http://schemas.openxmlformats.org/drawingml/2006/main" '
      'xmlns:r="http://schemas.openxmlformats.org/officeDocument/2006/relationships"')
REL = "http://schemas.openxmlformats.org/officeDocument/2006/relationships/"


def png(w=40, h=20):
    def chunk(kind, data):
        body = kind + data
        return struct.pack(">I", len(data)) + body + struct.pack(">I", zlib.crc32(body))
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)) +
            chunk(b"IDAT", zlib.compress((b"\0" + b"\x40\x80\xc0" * w) * h)) + chunk(b"IEND", b""))


def run(text, props=""):
    return f"<a:r><a:rPr {props}/><a:t>{text}</a:t></a:r>"


def par(content, props=""):
    return f"<a:p>{props}{content if content.startswith('<') else run(content)}</a:p>"


def xfrm(x, y, w, h):
    return f'<a:xfrm><a:off x="{x}" y="{y}"/><a:ext cx="{w}" cy="{h}"/></a:xfrm>'


def shape(sid, pars, ph="", box=(5, 30, 90, 60)):
    return (f'<p:sp><p:nvSpPr><p:cNvPr id="{sid}" name="s"/><p:cNvSpPr/><p:nvPr>{ph}</p:nvPr></p:nvSpPr>'
            f'<p:spPr>{xfrm(*box)}</p:spPr><p:txBody><a:bodyPr/>{"".join(pars)}</p:txBody></p:sp>')


def picture(sid, rid="rImg", box=(10, 40, 30, 30), descr=""):
    return (f'<p:pic><p:nvPicPr><p:cNvPr id="{sid}" name="i" descr="{descr}"/><p:cNvPicPr/><p:nvPr/></p:nvPicPr>'
            f'<p:blipFill><a:blip r:embed="{rid}"/></p:blipFill><p:spPr>{xfrm(*box)}</p:spPr></p:pic>')


def title(text):
    return shape(2, [par(text)], '<p:ph type="title"/>', (5, 5, 90, 15))


def clicks(*ids):
    groups = "".join(
        f'<p:par><p:cTn><p:childTnLst><p:par><p:cTn presetClass="entr" presetID="1" nodeType="clickEffect">'
        f'<p:childTnLst><p:set><p:cBhvr><p:tgtEl><p:spTgt spid="{i}"/></p:tgtEl></p:cBhvr></p:set>'
        f'</p:childTnLst></p:cTn></p:par></p:childTnLst></p:cTn></p:par>' for i in ids)
    return (f'<p:timing><p:tnLst><p:par><p:cTn nodeType="tmRoot"><p:childTnLst><p:seq><p:cTn nodeType="mainSeq">'
            f'<p:childTnLst>{groups}</p:childTnLst></p:cTn></p:seq></p:childTnLst></p:cTn></p:par></p:tnLst></p:timing>')


BU = '<a:pPr{}><a:buChar char="•"/></a:pPr>'


class TestPptx2Slides(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.dir = tmp.name

    def build(self, *slides, extra=None):
        """slides: (formas, resto del XML, atributos) o solo las formas."""
        path = os.path.join(self.dir, "charla (1).pptx")
        ids, rels = "", ""
        with zipfile.ZipFile(path, "w") as z:
            for n, s in enumerate(slides, 1):
                shapes, rest, attrs = s if isinstance(s, tuple) else (s, "", "")
                z.writestr(f"ppt/slides/slide{n}.xml",
                           f"<p:sld {NS} {attrs}><p:cSld><p:spTree>{shapes}</p:spTree></p:cSld>{rest}</p:sld>")
                z.writestr(f"ppt/slides/_rels/slide{n}.xml.rels",
                           f'<Relationships><Relationship Id="rImg" Type="{REL}image" Target="../media/foto.png"/>'
                           f'<Relationship Id="rWdp" Type="{REL}image" Target="../media/rara.wdp"/>'
                           f'<Relationship Id="rWeb" Type="{REL}hyperlink" Target="https://e.org/a_(b)" TargetMode="External"/>'
                           f'<Relationship Id="rBad" Type="{REL}hyperlink" Target="file:///etc/passwd" TargetMode="External"/>'
                           f'<Relationship Id="rNotes" Type="{REL}notesSlide" Target="../notesSlides/n{n}.xml"/></Relationships>'
                           if f"ppt/notesSlides/n{n}.xml" in (extra or {}) else
                           f'<Relationships><Relationship Id="rImg" Type="{REL}image" Target="../media/foto.png"/>'
                           f'<Relationship Id="rWdp" Type="{REL}image" Target="../media/rara.wdp"/>'
                           f'<Relationship Id="rWeb" Type="{REL}hyperlink" Target="https://e.org/a_(b)" TargetMode="External"/>'
                           f'<Relationship Id="rBad" Type="{REL}hyperlink" Target="file:///etc/passwd" TargetMode="External"/>'
                           f'</Relationships>')
                ids += f'<p:sldId id="{n}" r:id="r{n}"/>'
                rels += f'<Relationship Id="r{n}" Type="{REL}slide" Target="slides/slide{n}.xml"/>'
            z.writestr("ppt/presentation.xml", f'<p:presentation {NS}><p:sldIdLst>{ids}</p:sldIdLst>'
                                               '<p:sldSz cx="100" cy="100"/></p:presentation>')
            z.writestr("ppt/_rels/presentation.xml.rels", f"<Relationships>{rels}</Relationships>")
            z.writestr("ppt/media/foto.png", png())
            z.writestr("ppt/media/rara.wdp", b"??")
            for name, data in (extra or {}).items():
                z.writestr(name, data)
        return path

    def run_tool(self, *args):
        out, err = io.StringIO(), io.StringIO()
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
            code = p2s.main(list(args))
        return code, out.getvalue(), err.getvalue()

    def convert(self, *slides, extra=None):
        path = self.build(*slides, extra=extra)
        code, out, err = self.run_tool(path, "-f")
        self.assertEqual((code, err), (0, ""))
        with open(path[:-5] + ".md", encoding="utf-8") as f:
            text = f.read()
        self.report = out
        return text.split("\n---\n", 1)[1].strip().split("\n\n---\n\n")

    def test_text(self):
        page, = self.convert(title("Hola") + shape(3, [
            par("normal"),
            par("uno", BU.format("")), par("dos", BU.format(' lvl="1"')), par("tres", BU.format(' lvl="4"')),
            par(run("una ") + run("palabra ", 'b="1"') + run("y otra", 'i="1"')),
            par("a", '<a:pPr><a:buAutoNum type="arabicPeriod"/></a:pPr>'),
            par("b", '<a:pPr><a:buAutoNum type="arabicPeriod"/></a:pPr>'),
            par(""),
        ]))
        self.assertEqual(page.split("\n"), [
            "# Hola", "normal", "- uno", "  - dos", "  - tres", "una **palabra** *y otra*", "1. a", "2. b"])

    def test_special_characters_are_not_markup(self):
        page, = self.convert(title("a_b") + shape(3, [
            par("# no es título"), par("- ni lista"), par("--- "), par("mi_var * 2 `x`"),
            par("ver https://e.org/a_b."),
        ]))
        lines = page.split("\n")
        self.assertEqual(lines[0], "# a\u02cdb")
        for line in lines[1:4]:
            self.assertTrue(line.startswith("\u200b"), line)
        self.assertEqual(lines[4], "mi\u02cdvar \u2217 2 \u02cbx\u02cb")
        self.assertEqual(lines[5], "ver [https://e.org/a\u02cdb](https://e.org/a_b).")

    def test_links(self):
        link = '<a:r><a:rPr><a:hlinkClick r:id="{}"/></a:rPr><a:t>aquí</a:t></a:r>'
        page, = self.convert(title("T") + shape(3, [par(link.format("rWeb")), par(link.format("rBad"))]))
        self.assertEqual(page.split("\n")[1:], ["[aquí](https://e.org/a_%28b%29)", "aquí"])

    def test_table(self):
        def tc(t):
            return f"<a:tc><a:txBody>{par(t)}</a:txBody></a:tc>"
        table = (f'<p:graphicFrame><p:nvGraphicFramePr><p:cNvPr id="4" name="t"/></p:nvGraphicFramePr>'
                 f'<a:graphic><a:graphicData uri="x/table"><a:tbl><a:tblPr firstRow="1"/>'
                 f'<a:tr>{tc("A")}{tc("B|C")}</a:tr><a:tr>{tc("1")}{tc("2")}</a:tr>'
                 f'</a:tbl></a:graphicData></a:graphic></p:graphicFrame>')
        page, = self.convert(title("T") + table)
        self.assertEqual(page.split("\n")[1:], ["| A | B¦C |", "| --- | --- |", "| 1 | 2 |"])

    def test_images_captions_and_unsupported(self):
        page, = self.convert(title("T") + picture(4, box=(5, 40, 40, 30)) + picture(5, box=(55, 40, 40, 30)) +
                             picture(6, "rWdp") + shape(7, [par("Un pie")], box=(5, 71, 40, 5)))
        self.assertEqual(page.count("](charla_1_img/foto.png)"), 2)
        self.assertIn("caption=true -->\n![Un pie](", page)
        self.assertIn("float=left", page)
        self.assertIn("imagen .wdp", self.report)
        self.assertEqual(os.listdir(os.path.join(self.dir, "charla_1_img")), ["foto.png"])

    def test_full_picture_behind_is_background(self):
        page, = self.convert(picture(4, box=(0, 0, 100, 100)) + title("T") + shape(3, [par("x", BU.format(""))]))
        self.assertTrue(page.startswith("<!-- img: fit=background, opacity=0.25 -->\n![](charla_1_img/foto.png)\n# T"))

    def test_clicks_become_pauses(self):
        page, = self.convert((title("T") + shape(3, [par("texto")], box=(5, 20, 90, 9)) +
                              picture(4, box=(5, 40, 40, 30)) + picture(5, box=(55, 40, 40, 30)),
                              clicks(5, 4), ""))
        self.assertEqual(page.count("<!-- pause -->"), 2)
        self.assertLess(page.index("texto"), page.index("<!-- pause -->"))

    def test_lonely_sentence_is_centered(self):
        pages = self.convert(title("¿Por qué?"), shape(3, [par("Una idea", BU.format(""))]))
        self.assertEqual(pages, [f"<!-- slide-type: cover -->\n# {t}" for t in ("¿Por qué?", "Una idea")])

    def test_transitions_notes_and_hidden(self):
        def trans(kind):
            return f"<p:transition>{kind}</p:transition>"
        notes = (f'<p:notes {NS}><p:cSld><p:spTree>' + shape(2, [par("Di hola"), par("---"), par("a --&gt; b")],
                                                             '<p:ph type="body" idx="1"/>') +
                 '</p:spTree></p:cSld></p:notes>')
        body = shape(3, [par("x", BU.format(""))])
        pages = self.convert(
            (title("A") + body, "", ""), (title("B") + body, trans("<p:fade/>"), ""),
            (title("Oculta") + body, "", 'show="0"'), (title("C") + body, trans('<p:push dir="u"/>'), ""),
            (title("D") + body, trans("<p:wheel/>"), ""),
            extra={"ppt/notesSlides/n1.xml": notes})
        self.assertEqual(len(pages), 4)
        self.assertIn("<!-- notes:\nDi hola\n—\na → b\n-->", pages[0])
        self.assertTrue(pages[1].startswith("<!-- transition: fade -->"))
        self.assertTrue(pages[2].startswith("<!-- transition: slide-up -->"))
        self.assertNotIn("transition", pages[3])
        self.assertIn("«wheel»", self.report)
        self.assertIn("Ocultas, no convertidas: 3", self.report)

    def test_long_text_is_split_and_loads(self):
        words = "palabra " * 300
        pages = self.convert(title("Larga") + shape(3, [par(words), par(words)]))
        self.assertGreater(len(pages), 1)
        self.assertTrue(pages[1].startswith("# Larga (cont.)"))
        self.assertEqual(sum(p.count("palabra") for p in pages), 600)
        for page in pages:
            self.assertLess(max(len(line.encode()) for line in page.split("\n")), 1000)
        cs = CSlides(os.path.join(ROOT, "libslider.so"))
        s = cs.load(os.path.join(self.dir, "charla (1).md"))
        self.assertEqual(cs.get_count(s), len(pages))
        cs.free(s)

    def test_errors(self):
        bad = os.path.join(self.dir, "vieja.pptx")
        with open(bad, "wb") as f:
            f.write(b"\xd0\xcf\x11\xe0")
        code, _, err = self.run_tool(bad)
        self.assertEqual(code, 1)
        self.assertIn("no es un .pptx", err)
        self.assertFalse(os.path.exists(bad[:-5] + ".md"))
        path = self.build(title("T"))
        self.assertEqual(self.run_tool(path)[0], 0)
        code, _, err = self.run_tool(path)   # no se pisa sin --force
        self.assertEqual(code, 1)
        self.assertIn("ya existe", err)
        self.assertEqual(self.run_tool(path, "-f", "--as-image", "9")[0], 1)


if __name__ == "__main__":
    unittest.main()
