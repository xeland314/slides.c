#!/usr/bin/env python3
"""Une fotos en una sola fila (PNG transparente) para insertarla en C-Slides.

C-Slides apila las imágenes en vertical; para verlas una al lado de otra, con
esquinas redondeadas, borde y pie de foto, se combinan antes en un archivo.

    python3 tira.py -o img/tira.png antes.jpg:Antes placa.jpg:Reparación despues.jpg

Cada foto es RUTA o RUTA:PIE. Requiere Pillow.
"""
import argparse
import os
import sys

from PIL import Image, ImageDraw, ImageFont, ImageOps

K = 3  # sobremuestreo para suavizar las esquinas


def separar(arg):
    """'foto.jpg:Pie' → (ruta, pie). Una ruta existente con ':' se respeta."""
    if os.path.exists(arg) or ":" not in arg:
        return arg, ""
    ruta, pie = arg.rsplit(":", 1)
    return ruta, pie.strip()


def cargar_letra(ruta, tam):
    for r in filter(None, (ruta, "LiberationSans-Regular.ttf", "DejaVuSans.ttf")):
        try:
            return ImageFont.truetype(r, tam)
        except OSError:
            if r == ruta:
                sys.exit(f"No se pudo abrir la fuente: {ruta}")
    return ImageFont.load_default(tam)


def enmarcar(foto, radio, borde, grosor):
    """Recorta las esquinas y dibuja el borde por dentro."""
    grande = (foto.width * K, foto.height * K)
    caja = (0, 0, grande[0] - 1, grande[1] - 1)
    if borde:
        marco = Image.new("RGBA", grande)
        ImageDraw.Draw(marco).rounded_rectangle(
            caja, radio * K, outline=borde, width=grosor * K)
        foto.alpha_composite(marco.resize(foto.size, Image.Resampling.LANCZOS))
    mascara = Image.new("L", grande)
    ImageDraw.Draw(mascara).rounded_rectangle(caja, radio * K, fill=255)
    mascara = mascara.resize(foto.size, Image.Resampling.LANCZOS)
    salida = Image.new("RGBA", foto.size)
    salida.paste(foto, (0, 0), mascara)
    return salida


def main():
    p = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    p.add_argument("fotos", nargs="+", metavar="RUTA[:PIE]")
    p.add_argument("-o", "--salida", required=True, help="PNG de salida")
    p.add_argument("--alto", type=int, default=720, help="alto de las fotos en px (720)")
    p.add_argument("--separacion", type=int, default=64, help="espacio entre fotos (64)")
    p.add_argument("--radio", type=int, default=44, help="radio de las esquinas (44)")
    p.add_argument("--borde", default="", help="color del borde, p. ej. '#0048b6'")
    p.add_argument("--grosor", type=int, default=8, help="grosor del borde (8)")
    p.add_argument("--texto", default="#808080", help="color del pie (#808080)")
    p.add_argument("--letra", type=int, default=52, help="tamaño del pie en px (52)")
    p.add_argument("--fuente", default="", help="archivo .ttf del pie")
    a = p.parse_args()

    letra = cargar_letra(a.fuente, a.letra)
    piezas = []
    for ruta, pie in map(separar, a.fotos):
        try:
            # exif_transpose: C-Slides no aplica la orientación EXIF del móvil
            foto = ImageOps.exif_transpose(Image.open(ruta)).convert("RGBA")
        except OSError as e:
            sys.exit(f"No se pudo abrir {ruta}: {e}")
        ancho = max(1, round(foto.width * a.alto / foto.height))
        foto = foto.resize((ancho, a.alto), Image.Resampling.LANCZOS)
        # Una columna es tan ancha como lo mayor entre la foto y su pie
        columna = max(ancho, round(letra.getlength(pie)))
        piezas.append((enmarcar(foto, a.radio, a.borde, a.grosor), pie, columna))

    alto_pie = round(a.letra * 1.8) if any(pie for _, pie, _ in piezas) else 0
    total = sum(c for *_, c in piezas) + a.separacion * (len(piezas) - 1)
    tira = Image.new("RGBA", (total, a.alto + alto_pie))
    dibujo = ImageDraw.Draw(tira)
    x = 0
    for foto, pie, columna in piezas:
        tira.paste(foto, (x + (columna - foto.width) // 2, 0))
        if pie:
            dibujo.text((x + columna / 2, a.alto + a.letra * 0.4), pie,
                        font=letra, fill=a.texto, anchor="ma")
        x += columna + a.separacion
    os.makedirs(os.path.dirname(a.salida) or ".", exist_ok=True)
    tira.save(a.salida)
    print(f"{a.salida}: {tira.width}x{tira.height}")


if __name__ == "__main__":
    main()
