# Imágenes

Cómo insertar imágenes, controlar su tamaño y componer diapositivas con fotos.
Ejemplos ejecutables:

```bash
./slides examples/images_layout.md   # composiciones: logo, columnas, fotos en fila, pie
./slides examples/cover_end.md       # portada, cierre, pie de foto e imagen de fondo
./slides examples/img_config.md      # cada propiedad de img: por separado
```

## Insertar una imagen

```markdown
![descripción](img/foto.jpg)
!img/foto.jpg
```

Las dos formas son equivalentes. La imagen ocupa **su propia línea**; la descripción solo se
muestra si pides un pie con `caption=true`.

- **Rutas**: absolutas o relativas a la **carpeta del `.md`**. Si ahí no existe, se busca en la
  carpeta desde la que se ejecuta `slides` (lo único que se hacía hasta la versión 0.7.0).
- **Formatos**: PNG (con transparencia), JPG, GIF (animado), BMP, PPM, TGA y PSD.
  No hay SVG ni WebP: conviértelos a PNG (`rsvg-convert`, `magick`).
- **Nombres**: pueden llevar espacios y paréntesis emparejados (`foto (1).jpg`). El título
  opcional de Markdown (`![a](b.png "título")`) se acepta y se ignora.
- **Fotos del móvil**: se aplica la orientación EXIF de los JPG, así que no salen giradas.
- Si no se puede cargar, aparece un aviso `⚠ No se encontró: …` en la diapositiva.

## Cómo se colocan

Cada diapositiva se dibuja de arriba abajo, y una imagen es un elemento más: aparece debajo de
lo anterior y empuja lo siguiente (salvo con `float`, que la pone al lado). Sin directiva, la imagen:

- se centra y se reduce hasta caber en el ancho útil (ventana − 160 px) y en el **alto que queda**;
- nunca se amplía por encima de su tamaño original;
- usa todo el alto restante si es grande, así que el texto que vaya después no cabrá.
  Para poner texto debajo, limita la imagen con `height`.

## Directiva `img:`

```
<!-- img: clave=valor, clave=valor, ... -->
![alt](ruta.png)
```

Va en una sola línea y se aplica a la imagen siguiente. Se toleran líneas vacías entre medias;
si lo siguiente no es una imagen, se descarta sin avisar.

| Clave | Valores | Por defecto | Descripción |
|-------|---------|-------------|-------------|
| `fit` | `contain`, `cover`, `fill`, `background` | `contain` | Modo de ajuste (ver abajo). |
| `width` | px o `%` del ancho útil | — | El alto se calcula con la proporción original. |
| `height` | px o `%` del **alto restante** | — | El ancho se calcula con la proporción original. |
| `align` | `left`, `center`, `right` | `center` | Alineación horizontal, en su propia franja. |
| `float` | `left`, `right` | — | Columna lateral: lo que sigue va al lado (ver abajo). |
| `radius` | px | `0` | Esquinas redondeadas. |
| `rotate` | grados (admite negativos) | `0` | Rotación sobre el centro. |
| `opacity` | `0.0`–`1.0` o `0%`–`100%` | `1.0` | Transparencia. |
| `caption` | `true`, `false` | `false` | Pie centrado con la descripción de `![...]`. |

- **`fit=contain`**: la imagen se ve completa. Se combina con todas las demás propiedades.
- **`fit=cover`**: llena el ancho útil y el alto restante, recortando lo que sobra. Respeta los
  márgenes; para llegar a los bordes usa `background`.
- **`fit=fill`**: igual, pero deforma la imagen en lugar de recortarla.
- **`fit=background`**: cubre la diapositiva entera, hasta los bordes y detrás del texto, sin
  ocupar sitio (ver abajo). Solo admite `opacity`.
- Con `cover` y `fill` solo se tienen en cuenta `opacity` y `caption`; el resto de claves se ignora. La
  excepción es `float`, que admite además `width`, `height` y `radius`.
- `width` y `height` juntos fuerzan ese tamaño exacto, aunque deforme la imagen.
- `width` y `height` son literales: pueden **ampliar** la imagen y sacarla de la pantalla. En
  fotos verticales usa `height`.

### Columnas: `float`

```markdown
# Reparación
## Cables en lugar de botones

<!-- img: float=right, radius=24 -->
![placa](img/placa.jpg)

- Se soldaron a los contactos del botón
- Se usó flux, pasta de soldar y cautín
```

- La imagen se escribe **antes** del texto que la acompaña y queda a su altura.
- Texto, listas, citas, tablas y código usan el ancho que queda. Al pasar el borde inferior de la
  imagen, el contenido vuelve a ocupar todo el ancho.
- Sin tamaño, la imagen ocupa hasta el 45 % del ancho y el alto restante. Con `width` o `height`
  puede llegar al 70 % del ancho.
- Dos `float=right` seguidas quedan una al lado de otra, la primera más a la derecha.
- `align` no tiene efecto con `float`.

## Imagen de fondo

En una diapositiva:

```markdown
<!-- img: fit=background, opacity=0.35 -->
![fondo](img/taller.jpg)

# Título sobre la foto
```

En todas, desde el frontmatter:

```yaml
---
background: img/fondo.png
background-opacity: 0.2
---
```

La imagen se recorta para cubrir la pantalla sin deformarse. La opacidad la mezcla con el color
de fondo del tema: con fotos, entre `0.2` y `0.4` el texto se sigue leyendo. El fondo propio de
una diapositiva sustituye al global. Una diapositiva solo con la imagen y `fit=background` es una
foto a pantalla completa.

## Logo fijo: `logo` en el frontmatter

```yaml
---
theme: light
logo: img/logo.png
logo-height: 90
---
```

Aparece arriba a la derecha en **todas** las diapositivas, a la altura del título, que se
estrecha para no pisarlo. `logo-height` va en px y es opcional: por defecto son 60 px
multiplicados por `scale`. El ancho máximo es el 40 % del útil. La ruta sigue las mismas reglas
que las demás imágenes; si no se encuentra, se avisa en la terminal y se omite.

## Recetas

### Varias fotos en fila, con borde y pie

Dos imágenes seguidas se apilan, aunque una lleve `align=left` y la otra `align=right`. Para
verlas en fila, con borde y pie, únelas antes en un PNG transparente con
[`skills/scripts/tira.py`](../skills/scripts/tira.py) (Python + Pillow):

```bash
python3 skills/scripts/tira.py -o img/reparacion.png --borde '#0048b6' --texto '#4a5a78' \
    antes.jpg:Antes placa.jpg:Reparación despues.jpg:Después
```

```markdown
# El proyecto
- Reparar un celular en desuso

![Antes, reparación y después](img/reparacion.png)
```

El script iguala las alturas, redondea las esquinas, aplica la orientación EXIF y escribe los
pies. Genera la tira grande a propósito: C-Slides la reduce para que quepa. Usa como `--borde`
el color `accent` del tema.

### Foto con pie al lado del texto

Crea la tira con una o dos fotos y ponla en una columna:

```markdown
<!-- img: float=right -->
![Original y nuevo](img/logos.png)

- `w logo` escribe la imagen nueva
```

### Logo solo en la portada

```markdown
<!-- img: height=90, align=right -->
![logo](logo.png)
# Título de la charla
```

Ocupa su propia franja y baja el título unos 100 px.

### Foto con pie

```markdown
<!-- img: height=60%, radius=24, caption=true -->
![Placa principal, ya limpia](img/placa.jpg)
```

El pie sale centrado bajo la foto, también con `float`. Para poner borde, o varias fotos en fila
con un pie cada una, usa `tira.py`.

### Que la foto no quede diminuta

La imagen recibe solo el alto que deja el texto, y `scale` agranda el texto. A 1920x1080 con
`scale: 1.7`, un título, un subtítulo y cuatro viñetas dejan unos 350 px. Si la foto es
importante, ponla en una columna con `float=right`, deja menos texto o dale una diapositiva propia.

## Qué no se puede hacer

- **Posición libre** (`x`, `y`) o imágenes **superpuestas** al texto (detrás
  sí: `fit=background`).
- **Imágenes en tablas o en medio de un párrafo.**
