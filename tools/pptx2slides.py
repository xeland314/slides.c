#!/usr/bin/env python3
"""Convierte una presentación de PowerPoint (.pptx) a Markdown para C-Slides.

Solo usa la biblioteca estándar: un .pptx es un ZIP con XML. Google Slides vale
descargando la presentación como .pptx (Archivo > Descargar).

    python3 tools/pptx2slides.py charla.pptx        # charla.md y charla_img/
    slides charla.md

C-Slides coloca el contenido en vertical, así que el resultado es una versión
simplificada, no una copia: al terminar se avisa de lo perdido en cada diapositiva.
"""

import argparse
import math
import os
import posixpath
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import unicodedata
import xml.etree.ElementTree as ET
import zipfile
from dataclasses import dataclass, field

P = "{http://schemas.openxmlformats.org/presentationml/2006/main}"
A = "{http://schemas.openxmlformats.org/drawingml/2006/main}"
R = "{http://schemas.openxmlformats.org/officeDocument/2006/relationships}"
MC = "{http://schemas.openxmlformats.org/markup-compatibility/2006}"

MAX_PART = 200 * 1024 * 1024  # un archivo interno mayor es sospechoso
MAX_TEXT = 900                # bytes por línea; C-Slides corta en 1024
MAX_CELL = 250                # bytes por celda de tabla
MAX_COLS = 16                 # columnas por tabla
MAX_NOTES = 4000              # bytes de notas por diapositiva
IMAGES_PER_SLIDE = 4
FORMATS = {".png", ".jpg", ".jpeg", ".gif", ".bmp"}

# Medidas de C-Slides en su ventana de 1280x720, para repartir el texto
WIDTH, HEIGHT = 1120, 580


class PptxError(Exception):
    """El archivo no se puede convertir; el mensaje es para el usuario."""


# ── Modelo ───────────────────────────────────────────────────────────────────


@dataclass
class Box:
    """Zona que ocupa algo, en fracciones de la diapositiva."""
    x: float = 0.0
    y: float = 0.0
    w: float = 1.0
    h: float = 1.0

    def overlap_x(self, o):
        return min(self.x + self.w, o.x + o.w) - max(self.x, o.x)

    def overlap_y(self, o):
        return min(self.y + self.h, o.y + o.h) - max(self.y, o.y)


@dataclass
class Line:
    text: str          # Markdown ya listo
    plain: str         # lo mismo sin marcas
    kind: str = "body"  # body, bullet, sub, num, row, sep
    step: int = 0      # clic en el que aparece; 0 = desde el principio


@dataclass
class Item:
    """Caja de texto, tabla o imagen."""
    box: Box
    lines: list = field(default_factory=list)
    image: str = ""    # ruta dentro del .pptx
    alt: str = ""
    caption: str = ""
    step: int = 0
    role: str = ""     # title, subtitle, body o ""


@dataclass
class Slide:
    number: int
    title: str = ""
    items: list = field(default_factory=list)
    background: str = ""
    notes: str = ""
    transition: str = ""
    cover: bool = False
    full_image: str = ""   # archivo ya creado con --as-image
    needs_image: bool = False
    lost: list = field(default_factory=list)


# ── Texto a Markdown ─────────────────────────────────────────────────────────

# C-Slides no tiene escapes: estos caracteres se cambian por otros casi iguales
LOOKALIKE = str.maketrans({"*": "\u2217", "_": "\u02cd", "`": "\u02cb"})
BARE_URL = re.compile(r"https?://[^\s()\[\]<>\"]+[^\s()\[\]<>\".,;:]")
SPECIAL = re.compile(r"(#|-|\*|\+|>|\||!|```|<!--|\w{1,4}[.)]\s)")


def clean(text):
    text = unicodedata.normalize("NFC", text)
    text = re.sub(r"[\u200b\ufeff\x00-\x08\x0e-\x1f]", "", text)
    return re.sub(r"\s+", " ", text)


def protect(line):
    """Evita que un texto normal se lea como título, lista, tabla..."""
    return "\u200b" + line if SPECIAL.match(line) else line


def split_long(text, limit=MAX_TEXT):
    """Parte un párrafo en trozos de hasta `limit` bytes, mejor tras una frase."""
    out = []
    while len(text.encode()) > limit:
        head = text.encode()[:limit].decode(errors="ignore")
        cut = max(head.rfind(". "), head.rfind("; "))
        if cut < limit // 3:
            cut = head.rfind(" ")
        if cut <= 0:
            cut = len(head) - 1
        out.append(text[:cut + 1].strip())
        text = text[cut + 1:].strip()
    return out + [text]


def shorten(text, limit):
    raw = text.encode()
    return text if len(raw) <= limit else raw[:limit - 3].decode(errors="ignore").rstrip() + "…"


# ── Lectura del .pptx ────────────────────────────────────────────────────────


class Part:
    """Un XML del paquete con sus relaciones."""

    def __init__(self, zf, name):
        self.name = name
        self.root = ET.fromstring(read_part(zf, name))
        self.rels = {}
        folder, base = posixpath.split(name)
        rels = f"{folder}/_rels/{base}.rels"
        if rels in zf.NameToInfo:
            for rel in ET.fromstring(read_part(zf, rels)):
                target = rel.get("Target", "")
                if rel.get("TargetMode") != "External":
                    target = posixpath.normpath(posixpath.join(folder, target)).lstrip("/") \
                        if not target.startswith("/") else target.lstrip("/")
                self.rels[rel.get("Id")] = (rel.get("Type", "").rsplit("/", 1)[-1], target,
                                            rel.get("TargetMode") == "External")

    def target(self, rid):
        return self.rels.get(rid, ("", "", False))[1]

    def by_type(self, kind):
        return next((t for k, t, ext in self.rels.values() if k == kind and not ext), "")


def read_part(zf, name):
    try:
        info = zf.getinfo(name)
    except KeyError:
        raise PptxError(f"falta {name} dentro del archivo") from None
    if info.file_size > MAX_PART:
        raise PptxError(f"{name} es demasiado grande")
    return zf.read(info)


def ph_of(shape):
    return shape.find(f"./*/{P}nvPr/{P}ph")


def shape_children(tree):
    """Formas de un árbol; de las alternativas elige la que se puede leer."""
    for el in tree:
        if el.tag == MC + "AlternateContent":
            choice, fallback = el.find(MC + "Choice"), el.find(MC + "Fallback")
            if fallback is not None and (choice is None or fallback.find(f".//{P}pic") is not None):
                choice = fallback
            if choice is not None:
                yield from shape_children(choice)
        else:
            yield el


BODY_LIKE = {None, "obj", "body", "subTitle", "tbl", "chart", "dgm", "pic", "clipArt", "media"}


def find_ph(part, ph):
    """Marcador equivalente en el diseño o en el patrón."""
    if part is None:
        return None
    kind, idx = ph.get("type"), ph.get("idx")
    found = None
    for shape in part.root.iter(P + "sp"):
        other = ph_of(shape)
        if other is None:
            continue
        if idx is not None and other.get("idx") == idx:
            return shape
        ok = other.get("type")
        same = ok == kind or {ok, kind} <= {"title", "ctrTitle"} or (ok == "body" and kind in BODY_LIKE)
        if same and found is None:
            found = shape
    return found


class Reader:
    def __init__(self, zf):
        self.zf = zf
        self.pres = Part(zf, "ppt/presentation.xml")
        size = self.pres.root.find(P + "sldSz")
        self.w = int(size.get("cx")) if size is not None else 9144000
        self.h = int(size.get("cy")) if size is not None else 6858000
        self.cache = {}
        self.hidden = []
        self.votes = {True: 0, False: 0}   # caracteres de texto claro y oscuro

    def part(self, name):
        if not name:
            return None
        if name not in self.cache:
            self.cache[name] = Part(self.zf, name)
        return self.cache[name]

    def slides(self):
        ids = self.pres.root.find(P + "sldIdLst")
        for number, el in enumerate(ids if ids is not None else [], 1):
            part = Part(self.zf, self.pres.target(el.get(R + "id")))
            if part.root.get("show") == "0":
                self.hidden.append(number)
                continue
            yield self.slide(part, number)

    # ── Color del texto: decide si toca un tema claro u oscuro ──

    def color(self, props):
        """Luminosidad (0-255) del color de unas propiedades de texto, o None."""
        fill = props.find(A + "solidFill") if props is not None else None
        if fill is None or not len(fill):
            return None
        rgb = fill[0].get("val") if fill[0].tag == A + "srgbClr" else fill[0].get("lastClr")
        if fill[0].tag == A + "schemeClr" and self.master is not None:
            cmap, theme = self.master.root.find(P + "clrMap"), self.part(self.master.by_type("theme"))
            name = fill[0].get("val")
            name = cmap.get(name, name) if cmap is not None else name
            node = theme.root.find(f".//{A}clrScheme/{A}{name}") if theme is not None else None
            rgb = (node[0].get("lastClr") or node[0].get("val")) if node is not None and len(node) else None
        if not rgb or not re.fullmatch(r"[0-9A-Fa-f]{6}", rgb):
            return None
        red, green, blue = (int(rgb[i:i + 2], 16) for i in (0, 2, 4))
        return 0.3 * red + 0.59 * green + 0.11 * blue

    def count_colors(self, body, ph):
        style = "bodyStyle" if ph is not None else "otherStyle"
        if ph is not None and ph.get("type") in ("title", "ctrTitle"):
            style = "titleStyle"
        default = self.master.root.find(f"{P}txStyles/{P}{style}/{A}lvl1pPr/{A}defRPr") \
            if self.master is not None else None
        for run in body.iter(A + "r"):
            light = self.color(run.find(A + "rPr"))
            light = self.color(default) if light is None else light
            if light is not None:
                self.votes[light > 140] += len(run.findtext(A + "t") or "")

    def dark(self):
        """¿Predomina el texto claro? Vale también si el fondo es una foto."""
        return self.votes[True] > self.votes[False]

    # ── Diapositiva ──

    def slide(self, part, number):
        self.layout = self.part(part.by_type("slideLayout"))
        self.master = self.part(self.layout.by_type("slideMaster")) if self.layout else None
        self.cur = part
        out = self.out = Slide(number)
        self.steps, self.par_steps = self.animations(part.root)
        tree = part.root.find(f"{P}cSld/{P}spTree")
        self.connectors = 0
        if tree is not None:
            self.shapes(tree, (0, 0, 1, 1))
        if self.connectors:
            out.lost.append(f"{self.connectors} línea(s) o flecha(s)")
        self.background(part)
        self.transition(part.root)
        self.notes(part)
        if part.root.find(f".//{A}audioFile") is not None or part.root.find(f".//{A}videoFile") is not None:
            out.lost.append("audio o vídeo")
        self.pick_title()
        return out

    def animations(self, root):
        """Clic en el que entra cada forma y cada párrafo."""
        shapes, pars, other = {}, {}, 0
        seq = next((c for c in root.iter(P + "cTn") if c.get("nodeType") == "mainSeq"), None)
        kids = seq.find(P + "childTnLst") if seq is not None else None
        click = 0
        for group in kids if kids is not None else []:
            effects = [c for c in group.iter(P + "cTn") if c.get("presetClass")]
            entries = [c for c in effects if c.get("presetClass") == "entr"]
            other += len(effects) - len(entries)
            if entries and any(c.get("nodeType") == "clickEffect" for c in effects):
                click += 1
            for c in entries:
                target = c.find(f".//{P}spTgt")
                if target is None:
                    continue
                sid, rng = target.get("spid"), target.find(f"{P}txEl/{P}pRg")
                if rng is not None:
                    for i in range(int(rng.get("st")), min(int(rng.get("end")), 999) + 1):
                        pars.setdefault((sid, i), click)
                else:
                    shapes.setdefault(sid, click)
        if other:
            self.out.lost.append(f"{other} animación(es) que no son de entrada")
        return shapes, pars

    def shapes(self, tree, frame):
        for el in shape_children(tree):
            tag = el.tag.replace(P, "")
            if tag == "grpSp":
                self.group(el, frame)
            elif tag == "cxnSp":
                self.connectors += 1
            elif tag in ("sp", "pic", "graphicFrame"):
                props = el.find(f"./*/{P}cNvPr")
                if props is not None and props.get("hidden") == "1":
                    continue
                box = self.box(el, frame)
                sid = props.get("id") if props is not None else ""
                {"sp": self.sp, "pic": self.pic, "graphicFrame": self.frame}[tag](el, box, sid)

    def group(self, el, frame):
        x = el.find(f"{P}grpSpPr/{A}xfrm")
        ox, oy, sx, sy = frame
        if x is not None and x.find(A + "chExt") is not None:
            off, ext, cho, che = (x.find(A + t) for t in ("off", "ext", "chOff", "chExt"))
            kx = int(ext.get("cx")) / max(int(che.get("cx")), 1)
            ky = int(ext.get("cy")) / max(int(che.get("cy")), 1)
            ox += (int(off.get("x")) - int(cho.get("x")) * kx) * sx
            oy += (int(off.get("y")) - int(cho.get("y")) * ky) * sy
            sx, sy = sx * kx, sy * ky
        self.shapes(el, (ox, oy, sx, sy))

    def box(self, el, frame):
        x, ph = el.find(f"{P}spPr/{A}xfrm"), ph_of(el)
        if x is None:
            x = el.find(P + "xfrm")
        for part in (self.layout, self.master):
            if (x is None or x.find(A + "off") is None) and ph is not None:
                other = find_ph(part, ph)
                x = other.find(f"{P}spPr/{A}xfrm") if other is not None else None
        if x is None or x.find(A + "off") is None or x.find(A + "ext") is None:
            return Box(0.05, 0.3, 0.9, 0.6)
        off, ext = x.find(A + "off"), x.find(A + "ext")
        ox, oy, sx, sy = frame
        return Box((ox + int(off.get("x")) * sx) / self.w, (oy + int(off.get("y")) * sy) / self.h,
                   int(ext.get("cx")) * sx / self.w, int(ext.get("cy")) * sy / self.h)

    def sp(self, el, box, sid):
        ph = ph_of(el)
        kind = ph.get("type") if ph is not None else ""
        if kind in ("sldNum", "dt", "ftr", "hdr"):
            return
        blip = el.find(f"{P}spPr/{A}blipFill/{A}blip")
        if blip is not None:
            self.add_image(el, blip, box, sid)
        body = el.find(P + "txBody")
        if body is None:
            return
        self.count_colors(body, ph)
        lines = self.paragraphs(body, el, ph, sid)
        if lines:
            role = {"title": "title", "ctrTitle": "title", "subTitle": "subtitle"}.get(
                kind, "body" if ph is not None else "")
            self.out.cover |= kind == "ctrTitle" and self.out.number == 1
            self.out.items.append(Item(box, lines, role=role))

    def pic(self, el, box, sid):
        blip = el.find(f"{P}blipFill/{A}blip")
        if blip is not None:
            self.add_image(el, blip, box, sid)

    def add_image(self, el, blip, box, sid):
        name = self.cur.target(blip.get(R + "embed"))
        if name not in self.zf.NameToInfo:
            self.out.lost.append("una imagen que no está dentro del archivo")
            return
        crop = el.find(f"*/{A}srcRect")
        if crop is not None and any(int(crop.get(s, 0)) > 5000 for s in "ltrb"):
            self.out.lost.append("el recorte de una imagen (sale entera)")
        props = el.find(f"./*/{P}cNvPr")
        alt = clean(props.get("descr") or "") if props is not None else ""
        # Los nombres de archivo que PowerPoint pone como descripción no dicen nada
        if re.search(r"\.(png|jpe?g|gif|bmp|wmf|emf)$|^https?:|^(Image|Resultado)", alt, re.I):
            alt = ""
        self.out.items.append(Item(box, image=name, alt=alt, step=self.steps.get(sid, 0)))

    def frame(self, el, box, sid):
        table = el.find(f".//{A}tbl")
        if table is not None:
            self.table(table, box, sid)
            return
        data = el.find(f".//{A}graphicData")
        kind = data.get("uri", "").rsplit("/", 1)[-1] if data is not None else ""
        self.out.needs_image = True
        if kind == "diagram":
            ids = next((c for c in data if c.tag.endswith("relIds")), None)
            name = self.cur.target(ids.get(R + "dm")) if ids is not None else ""
            lines = []
            if name in self.zf.NameToInfo:
                for par in ET.fromstring(read_part(self.zf, name)).iter(A + "p"):
                    text = clean("".join(t.text or "" for t in par.iter(A + "t"))).strip()
                    if text:
                        lines += self.line(text, text, "bullet", self.steps.get(sid, 0))
            if lines:
                self.out.items.append(Item(box, lines))
            self.out.lost.append("el dibujo de un SmartArt (queda su texto)")
        else:
            blip = el.find(f".//{A}blip")  # vista previa de un objeto incrustado
            if blip is not None:
                self.add_image(el, blip, box, sid)
            else:
                self.out.lost.append("un gráfico" if kind == "chart" else "un objeto incrustado")

    def table(self, table, box, sid):
        step, lines, cut = self.steps.get(sid, 0), [], False
        props = table.find(A + "tblPr")
        for i, row in enumerate(table.findall(A + "tr")):
            cells = []
            for tc in row.findall(A + "tc"):
                pars = [self.runs(p, False, False)[0] for p in tc.iter(A + "p")]
                full = " ".join(p for p in pars if p).replace("|", "¦")
                cells.append(shorten(full, MAX_CELL))
                cut |= cells[-1] != full
            cut |= len(cells) > MAX_COLS
            cells = cells[:MAX_COLS]
            text = "| " + " | ".join(cells) + " |"
            cut |= len(text.encode()) > 1000
            while len(text.encode()) > 1000:
                cells = [shorten(c, len(c.encode()) * 2 // 3) for c in cells]
                text = "| " + " | ".join(cells) + " |"
            lines.append(Line(text, " ".join(cells), "row", step))
            if i == 0 and props is not None and props.get("firstRow") == "1":
                lines.append(Line("|" + " --- |" * len(cells), "", "sep", step))
        if cut:
            self.out.lost.append("parte del texto de una tabla")
        if lines:
            self.out.items.append(Item(box, lines))

    # ── Párrafos ──

    def level_props(self, body, shape, ph, level):
        """pPr heredados, del más cercano al más lejano."""
        tag = f"{A}lvl{level + 1}pPr"
        yield body.find(f"{A}lstStyle/{tag}")
        if ph is None:
            return
        for part in (self.layout, self.master):
            other = find_ph(part, ph)
            if other is not None:
                yield other.find(f"{P}txBody/{A}lstStyle/{tag}")
        if self.master is not None and ph.get("type") not in ("title", "ctrTitle"):
            yield self.master.root.find(f"{P}txStyles/{P}bodyStyle/{tag}")

    def bullet(self, par, body, shape, ph, level):
        for props in (par.find(A + "pPr"), *self.level_props(body, shape, ph, level)):
            if props is None:
                continue
            if props.find(A + "buNone") is not None:
                return "body"
            if props.find(A + "buAutoNum") is not None:
                return "num"
            if props.find(A + "buChar") is not None or props.find(A + "buBlip") is not None:
                return "bullet"
        return "body"

    def paragraphs(self, body, shape, ph, sid):
        runs = [r for r in body.iter(A + "r") if (r.findtext(A + "t") or "").strip()]
        def every(attr):
            return all(r.find(A + "rPr") is not None and r.find(A + "rPr").get(attr) == "1" for r in runs)
        bold, italic = not every("b"), not every("i")   # si todo lo es, no destaca nada
        is_title = ph is not None and ph.get("type") in ("title", "ctrTitle")
        lines, count = [], 0
        for index, par in enumerate(body.findall(A + "p")):
            props = par.find(A + "pPr")
            level = min(int(props.get("lvl", 0)) if props is not None else 0, 8)
            kind = "body" if is_title else self.bullet(par, body, shape, ph, level)
            # Un salto de línea solo separa si no es una viñeta ni el título
            pieces = [par]
            if kind == "body" and not is_title:
                pieces = split_breaks(par)
            for piece in pieces:
                text, plain = self.runs(piece, bold and not is_title, italic and not is_title)
                if not plain:
                    continue
                step = self.par_steps.get((sid, index), self.steps.get(sid, 0))
                if kind == "num" and level == 0:
                    count += 1
                    lines += self.line(text, plain, "num", step, count)
                else:
                    sub = level > 0 and kind != "body"
                    lines += self.line(text, plain, "sub" if sub else kind, step)
        return lines

    @staticmethod
    def line(text, plain, kind, step, count=0):
        pieces = split_long(text)
        if len(pieces) > 1:   # las marcas quedarían partidas
            pieces = split_long(plain.translate(LOOKALIKE))
        mark = {"bullet": "- ", "sub": "  - ", "num": f"{count}. "}.get(kind, "")
        out = []
        for i, piece in enumerate(pieces):
            shown = mark + piece if mark and i == 0 else protect(piece)
            out.append(Line(shown, plain if len(pieces) == 1 else piece, kind if i == 0 else "body", step))
        return out

    def runs(self, par, bold, italic):
        """(Markdown, texto) de un párrafo."""
        parts = []   # [texto, negrita, cursiva, enlace]
        for el in par:
            if el.tag == A + "br":
                parts.append([" ", False, False, ""])
            if el.tag not in (A + "r", A + "fld"):
                continue
            props = el.find(A + "rPr")
            text = clean((el.findtext(A + "t") or "").replace("\v", " "))
            b = bold and props is not None and props.get("b") == "1"
            i = italic and props is not None and props.get("i") == "1"
            link = props.find(A + "hlinkClick") if props is not None else None
            url = ""
            if link is not None:
                _, target, external = self.cur.rels.get(link.get(R + "id"), ("", "", False))
                if external and re.match(r"(https?://|mailto:)[^\s\"<>]+$", target):
                    url = target.replace("(", "%28").replace(")", "%29")
            if parts and (parts[-1][1:] == [b, i, url] or not text.strip()):
                parts[-1][0] += text
            else:
                parts.append([text, b, i, url])
        plain = clean("".join(p[0] for p in parts)).strip()
        out = ""
        for text, b, i, url in parts:
            core = text.strip()
            if not url and BARE_URL.search(core):   # así el enlace conserva sus _
                core = BARE_URL.sub(lambda m: f"[{m[0].translate(LOOKALIKE)}]({m[0]})", core)
                out += (" " if text[:1] == " " else "") + core + (" " if text[-1:] == " " else "")
                continue
            core = core.translate(LOOKALIKE)
            if core:
                mark = "*" * (2 * b + i)
                core = mark + core + mark
                if url and url != core and "[" not in core and "]" not in core:
                    core = f"[{core}]({url})"
                elif url:
                    core = f"[enlace]({url})" if "[" in core else f"[{core}]({url})"
            lead = " " if text[:1] == " " else ""
            out += lead + core + (" " if text[-1:] == " " and text.strip() else "")
        return clean(out).strip(), plain

    # ── Lo demás ──

    def background(self, part):
        for source in (part, self.layout, self.master):
            bg = source.root.find(f"{P}cSld/{P}bg") if source is not None else None
            if bg is None:
                continue
            blip = bg.find(f".//{A}blip")
            if blip is not None and source.target(blip.get(R + "embed")) in self.zf.NameToInfo:
                self.out.background = source.target(blip.get(R + "embed"))
            break
        # Una imagen que lo cubre todo, detrás del resto, también es un fondo
        items = self.out.items
        if items and items[0].image and not items[0].step:
            b = items[0].box
            if b.w >= 0.9 and b.h >= 0.9 and len(items) > 1:
                self.out.background = items.pop(0).image

    def transition(self, root):
        names = []
        for t in root.iter(P + "transition"):
            for effect in t:
                name = effect.tag.rsplit("}", 1)[-1]
                if name in ("sndAc", "extLst"):
                    continue
                names.append(effect.get("prst") or name)
                if name in ("fade", "dissolve"):
                    self.out.transition = "fade"
                elif name == "push":
                    self.out.transition = {"l": "slide-left", "r": "slide-right", "u": "slide-up",
                                           "d": "slide-down"}[effect.get("dir", "l")]
        if names and not self.out.transition:
            self.out.lost.append(f"la transición «{names[0]}»")
        elif names and names[0] not in ("fade", "dissolve", "push"):
            self.out.lost.append(f"la transición «{names[0]}» (queda {self.out.transition})")

    def notes(self, part):
        notes = self.part(part.by_type("notesSlide"))
        if notes is None:
            return
        pars = []
        for shape in notes.root.iter(P + "sp"):
            ph = ph_of(shape)
            if ph is not None and ph.get("type") == "body":
                pars += [clean("".join(t.text or "" for t in p.iter(A + "t"))).strip()
                         for p in shape.iter(A + "p")]
        text = re.sub(r"\n{3,}", "\n\n", "\n".join(pars)).strip().replace("-->", "→")
        text = re.sub(r"(?m)^---$", "—", text)
        self.out.notes = shorten(text, MAX_NOTES)
        if self.out.notes != text:
            self.out.lost.append("el final de las notas (demasiado largas)")

    def pick_title(self):
        items = self.out.items
        texts = [i for i in items if i.lines and i.lines[0].kind != "row"]
        title = next((i for i in texts if i.role == "title"), None)
        if title is None:
            # Sin título: la caja más alta, si es corta y está arriba
            top = min(texts, key=lambda i: i.box.y, default=None)
            if top and len(top.lines) == 1 and top.box.y < 0.35 and len(items) > 1 \
                    and top.lines[0].kind in ("body", "bullet") and len(top.lines[0].plain) <= 70 \
                    and not top.lines[0].step:
                title = top
        if title is not None:
            items.remove(title)
            self.out.title = clean(" ".join(l.plain for l in title.lines)).translate(LOOKALIKE)


def split_breaks(par):
    out, cur = [], ET.Element(par.tag)
    for el in par:
        if el.tag == A + "br":
            out.append(cur)
            cur = ET.Element(par.tag)
        else:
            cur.append(el)
    return out + [cur]


# ── Imágenes ─────────────────────────────────────────────────────────────────


def image_size(data):
    """(ancho, alto) o None. PNG, GIF, BMP y JPEG."""
    if data[:8] == b"\x89PNG\r\n\x1a\n":
        return struct.unpack(">II", data[16:24])
    if data[:4] == b"GIF8":
        return struct.unpack("<HH", data[6:10])
    if data[:2] == b"BM" and len(data) > 26:
        w, h = struct.unpack("<ii", data[18:26])
        return w, abs(h)
    if data[:2] == b"\xff\xd8":
        i = 2
        while i + 9 < len(data):
            if data[i] != 0xFF:
                i += 1
                continue
            mark = data[i + 1]
            if mark == 0xFF or mark == 0x01 or 0xD0 <= mark <= 0xD8:
                i += 1 if mark == 0xFF else 2
                continue
            if 0xC0 <= mark <= 0xCF and mark not in (0xC4, 0xC8, 0xCC):
                h, w = struct.unpack(">HH", data[i + 5:i + 9])
                return w, h
            i += 2 + struct.unpack(">H", data[i + 2:i + 4])[0]
    return None


def soffice():
    return shutil.which("soffice") or shutil.which("libreoffice")


def run_soffice(kind, source, folder):
    """Convierte con LibreOffice en un perfil propio. Devuelve la ruta o None."""
    if not soffice():
        return None
    profile = "file://" + os.path.join(folder, "perfil").replace(" ", "%20")
    subprocess.run([soffice(), f"-env:UserInstallation={profile}", "--headless", "--convert-to", kind,
                    "--outdir", folder, source], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                   timeout=300, check=False)
    out = os.path.join(folder, os.path.splitext(os.path.basename(source))[0] + "." + kind)
    return out if os.path.exists(out) else None


class Images:
    """Extrae a la carpeta de imágenes solo las que se usan."""

    def __init__(self, zf, folder):
        self.zf, self.folder, self.done = zf, folder, {}

    def get(self, name):
        """(archivo, proporción) o None si C-Slides no podría leerla."""
        if name not in self.done:
            self.done[name] = self.extract(name)
        return self.done[name]

    def extract(self, name):
        data = read_part(self.zf, name)
        stem, ext = os.path.splitext(posixpath.basename(name))
        stem, ext = re.sub(r"[^\w-]", "_", stem), ext.lower()
        size = image_size(data)
        if ext not in FORMATS or size is None:
            with tempfile.TemporaryDirectory() as tmp:
                source = os.path.join(tmp, stem + (ext if re.fullmatch(r"\.\w+", ext) else ".img"))
                with open(source, "wb") as f:
                    f.write(data)
                made = run_soffice("png", source, tmp) if ext in (
                    ".emf", ".wmf", ".tif", ".tiff", ".svg", ".webp") else None
                if not made:
                    return None
                with open(made, "rb") as f:
                    data = f.read()
            ext, size = ".png", image_size(data)
        if not size or not size[0] or not size[1]:
            return None
        self.write(stem + ext, data)
        return stem + ext, size[0] / size[1]

    def write(self, name, data):
        os.makedirs(self.folder, exist_ok=True)
        with open(os.path.join(self.folder, name), "wb") as f:
            f.write(data)


def rasterize(path, numbers, hidden, images):
    """Dibuja diapositivas enteras con LibreOffice. Devuelve {número: archivo}."""
    if not soffice() or not shutil.which("pdftoppm"):
        raise PptxError("--as-image necesita LibreOffice y pdftoppm (poppler-utils)")
    out = {}
    with tempfile.TemporaryDirectory() as tmp:
        source = os.path.join(tmp, "p.pptx")
        shutil.copyfile(path, source)
        pdf = run_soffice("pdf", source, tmp)
        if not pdf:
            raise PptxError("LibreOffice no pudo dibujar la presentación")
        for n in numbers:
            page = str(n - sum(h < n for h in hidden))   # el PDF no trae las ocultas
            base = os.path.join(tmp, f"slide{n}")
            subprocess.run(["pdftoppm", "-png", "-singlefile", "-scale-to-x", "1920", "-scale-to-y", "-1",
                            "-f", page, "-l", page, pdf, base], check=False, stderr=subprocess.DEVNULL)
            if os.path.exists(base + ".png"):
                with open(base + ".png", "rb") as f:
                    images.write(f"diapositiva{n}.png", f.read())
                out[n] = f"diapositiva{n}.png"
    return out


# ── Escritura ────────────────────────────────────────────────────────────────


def rows_of(text, width, char):
    """Líneas que ocupa un texto con `char` px por letra; las mayúsculas son más anchas."""
    length = len(text) + 0.25 * sum(c.isupper() for c in text)
    return max(1, math.ceil(length * char / max(width, 1)))


def line_height(line, width):
    if line.kind == "sep":
        return 0
    if line.kind == "row":
        cells = line.text.strip("| ").split(" | ")
        total = sum(len(c) for c in cells) or 1
        return 16 + 36 * max(rows_of(c, width * max(len(c), 1) / total - 24, 11.5) for c in cells)
    return rows_of(line.plain, width - 30, 11.5) * 36 + 8


def title_lines(title, suffix=""):
    if not title:
        return [], 0
    text = shorten(title, 56 if suffix else MAX_TEXT) + suffix
    if len(text) <= 64:   # el # es muy grande: como mucho, dos líneas
        return [f"# {text}"], 22 + 80 * rows_of(text, WIDTH, 29)
    return [f"## {text}"], 14 + 47 * rows_of(text, WIDTH, 16)


class Writer:
    def __init__(self, images, folder_name):
        self.images, self.folder = images, folder_name
        self.shown = 0      # pausas ya escritas en la diapositiva
        self.reordered = False

    def slide(self, s):
        """Una lista de diapositivas de C-Slides, cada una con sus líneas."""
        head = []
        if s.transition and s.number > 1:
            head.append(f"<!-- transition: {s.transition} -->")
        if s.full_image:
            pages = [[f"![Diapositiva {s.number}]({self.folder}/{s.full_image})"]]
            return self.finish(s, head, pages)

        pics = []
        for item in [i for i in s.items if i.image]:
            got = self.images.get(item.image)
            if got:
                pics.append((item, *got))
            else:
                s.lost.append(f"una imagen {os.path.splitext(item.image)[1]} (formato no admitido)")
        texts = self.reading_order([i for i in s.items if i.lines])
        self.captions(texts, pics)
        texts = [i for i in texts if i.lines]
        back = self.images.get(s.background) if s.background else None

        subtitle = [i for i in texts if i.role == "subtitle"]
        if s.cover and s.title and not pics and len(texts) == len(subtitle) <= 1:
            page = ["<!-- slide-type: cover -->", *self.background(back, True), f"# {s.title}"]
            if subtitle:
                page.append("## " + " · ".join(l.plain for l in subtitle[0].lines).translate(LOOKALIKE))
            return self.finish(s, head, [page])
        # Una sola frase, sin nada más: centrada, como una portada
        alone = s.title if not texts else ""
        if not s.title and len(texts) == 1 and len(texts[0].lines) == 1 \
                and texts[0].lines[0].kind in ("body", "bullet"):
            alone = texts[0].lines[0].plain.translate(LOOKALIKE)
        if alone and not pics and len(alone) <= 160:
            page = ["<!-- slide-type: cover -->", *self.background(back, True)]
            return self.finish(s, head, [page + [("# " if len(alone) <= 120 else "## ") + alone]])

        lines = [l for i in texts for l in i.lines]
        pages = [p for p in self.pages(s, texts, lines, pics)]
        if len(pages) > 1:
            s.lost.append(f"el tamaño: no cabía y ocupa {len(pages)} diapositivas")
        extra = self.background(back, bool(s.title or lines or pics))
        return self.finish(s, head, [extra + p for p in pages])

    def finish(self, s, head, pages):
        if s.notes:
            pages[0] = pages[0] + ["<!-- notes:", *s.notes.split("\n"), "-->"]
        pages[0] = head + pages[0]
        return pages

    def background(self, back, dim):
        if not back:
            return []
        opacity = ", opacity=0.25" if dim else ""
        return [f"<!-- img: fit=background{opacity} -->", f"![]({self.folder}/{back[0]})"]

    @staticmethod
    def reading_order(items):
        """Por columnas si las hay; si forman una rejilla de varias filas, por filas."""
        rows, cols = [], []
        for item in sorted(items, key=lambda i: i.box.y):
            if rows and item.box.y - rows[-1][0].box.y < 0.06:
                rows[-1].append(item)
            else:
                rows.append([item])
        for item in sorted(items, key=lambda i: i.box.x):
            # Pertenece a la última columna si se solapa de verdad con ella
            if cols and any(item.box.overlap_x(o.box) > 0.15 * min(item.box.w, o.box.w) for o in cols[-1]):
                cols[-1].append(item)
            else:
                cols.append([item])
        if len(cols) > 1 and sum(len(row) > 1 for row in rows) <= 2:
            return [i for col in cols for i in sorted(col, key=lambda i: i.box.y)]
        return [i for row in rows for i in sorted(row, key=lambda i: i.box.x)]

    @staticmethod
    def captions(texts, pics):
        """Una caja corta pegada a una imagen, por encima o por debajo, es su pie."""
        found = []
        for t in texts:
            if t.role or len(t.lines) != 1 or t.lines[0].kind != "body" or len(t.lines[0].plain) > 60:
                continue
            for n, (pic, _, _) in enumerate(pics):
                gap = max(t.box.y - pic.box.y - pic.box.h, pic.box.y - t.box.y - t.box.h)
                if -0.05 < gap < 0.08 and t.box.overlap_x(pic.box) > 0.6 * min(t.box.w, pic.box.w):
                    found.append((abs(gap), id(t), n, t, pic))
        for _, _, _, t, pic in sorted(found, key=lambda f: f[:3]):
            if t.lines and not pic.caption:
                pic.caption = t.lines[0].plain
                t.lines = []

    # ── Reparto ──

    def pages(self, s, texts, lines, pics):
        """Coloca texto e imágenes; abre otra diapositiva si no caben."""
        head, used = title_lines(s.title)
        free = HEIGHT - used
        need = sum(line_height(l, WIDTH) for l in lines)
        side = None
        if len(pics) == 1 and lines:
            pic = pics[0][0]
            beside = any(pic.box.overlap_y(t.box) > 0.3 * min(pic.box.h, t.box.h) and
                         pic.box.overlap_x(t.box) < 0.3 * min(pic.box.w, t.box.w) for t in texts)
            if beside or need > free * 0.5:
                side, pics = pics[0], []

        page = list(head)
        self.shown = 0
        if side:
            item, name, ratio = side
            left = item.box.x + item.box.w / 2 < 0.5
            # Al 42 % del ancho, salvo que así no quepa de alto
            size = "width=42%" if WIDTH * 0.42 / ratio <= free else "height=95%"
            share = 0.42 if size.startswith("width") else min(0.7, free * 0.95 * ratio / WIDTH)
            page += self.pause(item.step if item.step <= min((l.step for l in lines), default=0) else 0)
            page += self.image(item, name, f"{size}, float={'left' if left else 'right'}")
        beside = (WIDTH * share / side[2]) if side else 0   # alto de la imagen lateral
        height = 0
        for l in lines:
            width = WIDTH * (1 - share) - 30 if height < beside else WIDTH
            h = line_height(l, width)
            if height and height + h > free:
                yield page
                head, used = title_lines(s.title, " (cont.)")
                page, height, width, free, self.shown = list(head), 0, WIDTH, HEIGHT - used, 0
                h = line_height(l, WIDTH)
            page += self.pause(l.step)
            page.append(l.text)
            height += h

        # Las imágenes, en filas; con poco sitio debajo del texto, aparte
        steps = [p[0].step for p in pics]
        order = self.reading_order([p[0] for p in pics])
        if any(steps):
            order.sort(key=lambda i: i.step)
        pics = [next(p for p in pics if p[0] is i) for i in order]
        size = IMAGES_PER_SLIDE
        while size > 2 and len(pics) > size and 0 < len(pics) % size < size - 1:
            size -= 1   # 5 → 3 + 2 y 6 → 3 + 3, mejor que dejar una suelta
        groups = [pics[i:i + size] for i in range(0, len(pics), size)]
        for n, group in enumerate(groups):
            if (n or (lines and free - height < 230)) and page:
                yield page
                page, self.shown = title_lines(s.title, " (cont.)")[0], 0
            page += self.row(group, free - height if n == 0 else HEIGHT - title_lines(s.title, " (cont.)")[1])
        yield page

    def pause(self, step):
        """Una pausa cuando aparece algo de un clic posterior."""
        if step <= self.shown:
            return []
        self.shown = step
        return ["<!-- pause -->"]

    @staticmethod
    def biggest(group):
        """Alto máximo: el doble que en el original, para no inflar los iconos."""
        return max(40, 2 * 720 * max(item.box.h for item, _, _ in group))

    def row(self, group, free):
        """Imágenes en fila con la misma altura, la mayor que quepa."""
        free -= 32 * any(item.caption for item, _, _ in group)
        if len(group) == 1:
            item, name, ratio = group[0]
            most = self.biggest(group)
            if most < min(WIDTH / ratio, 0.9 * free):
                config = f"width={max(1, int(100 * most * ratio / WIDTH))}%"
            elif WIDTH / ratio <= 0.9 * free:
                config = "width=100%"
            else:   # los % de alto son del hueco real, algo mayor que el calculado
                config = "height=100%" if ratio * free * 1.25 <= WIDTH else "height=80%"
            return self.pause(item.step) + self.image(item, name, config)
        out, left = [], WIDTH
        room = WIDTH - 30 * (len(group) - 1) - 2 * len(group)   # 2: redondeo de los %
        height = min(room / sum(ratio for _, _, ratio in group), free, self.biggest(group))
        for n, (item, name, ratio) in enumerate(group, 1):
            # Una flotante no pasa del 70 % del hueco: la última, que lo llena, no flota
            place = "float=left" if n < len(group) else "align=left"
            out += self.pause(item.step)
            out += self.image(item, name, f"width={max(1, int(100 * height * ratio / left))}%, {place}")
            left -= height * ratio + 30
        return out

    def image(self, item, name, config):
        alt = shorten(item.caption or item.alt, MAX_CELL).translate({ord("["): "(", ord("]"): ")"})
        if item.caption:
            config = f"{config}, caption=true" if config else "caption=true"
        return ([f"<!-- img: {config} -->"] if config else []) + [f"![{alt}]({self.folder}/{name})"]


# ── Programa ─────────────────────────────────────────────────────────────────


def convert(path, out_md, theme=None, as_image=""):
    """Convierte y escribe. Devuelve (diapositivas leídas, escritas, ocultas)."""
    try:
        zf = zipfile.ZipFile(path)
    except zipfile.BadZipFile:
        raise PptxError("no es un .pptx (los .ppt antiguos hay que guardarlos antes como .pptx)") from None
    with zf:
        try:
            reader = Reader(zf)
            slides = list(reader.slides())
        except ET.ParseError as e:
            raise PptxError(f"XML dañado: {e}") from None
        if not slides:
            raise PptxError("no tiene ninguna diapositiva visible")
        folder = re.sub(r"[^\w-]+", "_", os.path.splitext(os.path.basename(out_md))[0]).strip("_") + "_img"
        images = Images(zf, os.path.join(os.path.dirname(os.path.abspath(out_md)), folder))

        if as_image == "auto":
            numbers = [s.number for s in slides if s.needs_image]
        else:
            numbers = [int(n) for n in as_image.split(",") if n]
            known = {s.number for s in slides}
            bad = [str(n) for n in numbers if n not in known]
            if bad:
                raise PptxError("no existe o está oculta la diapositiva " + ", ".join(bad))
        if numbers:
            drawn = rasterize(path, numbers, reader.hidden, images)
            for s in slides:
                if s.number in drawn:
                    s.full_image = drawn[s.number]
                    s.lost = ["el texto: va como imagen"]

        front = [f"theme: {theme or ('dark' if reader.dark() else 'light')}"]
        writer = Writer(images, folder)
        shared = {s.background for s in slides}
        if len(shared) == 1 and len(slides) > 1 and "" not in shared:
            back = images.get(shared.pop())   # el mismo en todas: una vez, arriba
            if back:
                front += [f"background: {folder}/{back[0]}", "background-opacity: 0.25"]
            for s in slides:
                s.background = ""
        pages = [p for s in slides for p in writer.slide(s)]
        if len(pages) == 1:
            front.append("autosplit: false")   # sin separadores se dividiría sola
        text = "---\n" + "\n".join(front) + "\n---\n\n" + "\n\n---\n\n".join("\n".join(p) for p in pages) + "\n"
        with open(out_md, "w", encoding="utf-8", newline="\n") as f:
            f.write(text)
        return slides, len(pages), reader.hidden


def main(argv=None):
    ap = argparse.ArgumentParser(description="Convierte un .pptx a Markdown para C-Slides.")
    ap.add_argument("pptx", help="presentación de PowerPoint o descargada de Google Slides")
    ap.add_argument("-o", "--output", help="archivo .md (por defecto, junto al .pptx)")
    ap.add_argument("-t", "--theme", help="tema de C-Slides (por defecto, dark o light según el original)")
    ap.add_argument("--as-image", default="", metavar="N,N|auto",
                    help="diapositivas que van enteras como imagen; auto = las que tienen gráficos o "
                         "SmartArt (necesita LibreOffice y pdftoppm)")
    ap.add_argument("-f", "--force", action="store_true", help="sobrescribe el .md si ya existe")
    args = ap.parse_args(argv)
    if args.as_image != "auto" and not re.fullmatch(r"(\d+(,\d+)*)?", args.as_image):
        ap.error("--as-image espera números separados por comas, o auto")
    out = args.output or os.path.splitext(args.pptx)[0] + ".md"
    if os.path.exists(out) and not args.force:
        print(f"Error: {out} ya existe (usa --force para sobrescribirlo)", file=sys.stderr)
        return 1
    try:
        slides, pages, hidden = convert(args.pptx, out, args.theme, args.as_image)
    except (PptxError, OSError, zipfile.BadZipFile) as e:
        print(f"Error: {args.pptx}: {e}", file=sys.stderr)
        return 1
    print(f"{out}: {pages} diapositivas")
    if hidden:
        print("Ocultas, no convertidas: " + ", ".join(map(str, hidden)))
    lossy = [s for s in slides if s.lost]
    if lossy:
        print("Se pierde o cambia (número de la diapositiva original):")
    for s in lossy:
        seen = {}
        for what in s.lost:
            seen[what] = seen.get(what, 0) + 1
        print(f"  {s.number}: " + "; ".join(w + (f" (x{n})" if n > 1 else "") for w, n in seen.items()))
    return 0


if __name__ == "__main__":
    sys.exit(main())
