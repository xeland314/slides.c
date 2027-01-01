---
name: c-slides
description: >
  Crea presentaciones en formato Markdown para C-Slides (github.com/xeland314/slides.c), un presentador
  minimalista de alto rendimiento escrito en C con X11/Wayland/Win32, Cairo y Pango. Usa esta skill siempre que
  el usuario quiera crear una presentación, diapositivas, slides, o un archivo .md para C-Slides. También
  úsala cuando quieran convertir contenido existente (notas, documentos, ideas) en una presentación, cuando
  pidan "hacer slides de X", o cuando necesiten frontmatter, transiciones entre slides, notas del
  presentador, exportación a PNG/PDF/JPG/SVG/GIF, slides con fotos o logo, o presentar un README existente (auto-división). Si el usuario menciona C-Slides, alguno de sus 11 temas
  (dark, rose, monokai, nord, light, blue, ambercat, dracula, gruvbox, catppuccin, tokyo-night), o quiere
  exportar slides, esta skill es la indicada.
---

# C-Slides Skill

Genera archivos Markdown compatibles con C-Slides: un presentador minimalista para desarrolladores
que renderiza Markdown directamente con Cairo + Pango, sobre Wayland o X11 (Linux/BSD) o Win32 (Windows nativo).

## Flujo de trabajo

1. **Entender el contenido**: ¿Tema, audiencia, número de slides aproximado?
2. **Generar el archivo `.md`**: Siguiendo la sintaxis C-Slides al pie de la letra.
3. **Entregar el archivo** listo para usar con `./slides presentacion.md`.

Si el usuario no da suficiente contexto, haz preguntas breves antes de generar.

---

## Sintaxis C-Slides

> ⚠️ C-Slides usa un parser **lineal orientado a slides** (una línea = un elemento).
> NO es CommonMark. Seguir estas reglas es crítico para que el renderizado sea correcto.

### Separador de slides
```
---
```
Cada `---` en una línea sola crea una nueva diapositiva. La primera slide no necesita `---` antes.

**Auto-división:** si un archivo no tiene ningún `---` (fuera de bloques de código), C-Slides lo
divide automáticamente: cada `#` o `##` abre una slide (un `##` justo tras un `#` se queda junto,
como portada), y las slides con más de ~12 líneas se cortan en una línea vacía con el subtítulo
`<último título> (cont.)`. Sirve para presentar un README existente sin modificarlo.
Al **generar** presentaciones, usa siempre `---` explícitos: el control de qué va en cada slide es
mejor que el corte automático. Para desactivarla en un archivo: `autosplit: false` en el frontmatter.

### Títulos
```markdown
# Título Principal       ← H1: grande, color primario
## Subtítulo             ← H2: mediano, color secundario
```

### Texto y énfasis
```markdown
Párrafo normal con wrapping automático.
*Itálica*   **Negrita**   ***Ambos***
`código inline`
```

### Listas (máximo 2 niveles)
```markdown
- Item de primer nivel
- Otro item
  - Sub-item (dos espacios o más, o tabulador, + guión)
  - Otro sub-item
```

### Listas numeradas
```markdown
1. Primer paso
2. Segundo paso
a) Alternativa A
b) Alternativa B
i) Sub-punto en numeración romana
```
El marcador es un número de hasta 3 cifras, una letra o un romano corto (`iv)`), seguido de `.` o `)` y un espacio.
Otras palabras cortas no crean lista: `Sr. García` es un párrafo.

### Checklists
```markdown
- [x] Tarea completada
- [ ] Tarea pendiente
```

### Enlaces
```markdown
Más información en [la web](https://example.com) o por [correo](mailto:hola@example.com).
```
Se ven subrayados y se abren con clic (ventana y PDF). Solo son clicables `http(s)://` y `mailto:`.

### Imágenes
```markdown
![descripción](img/foto.jpg)

<!-- img: height=60%, radius=20 -->
![otra](img/otra.png)
```
Cada imagen va en su propia línea; `!img/foto.jpg` también vale. La directiva `img:` se escribe en
una sola línea **antes** de la imagen, con claves separadas por comas:

| Clave | Valores |
| :--- | :--- |
| `fit` | `contain` (por defecto, se ve entera), `cover` (llena y recorta), `fill` (deforma), `background` (detrás del texto, hasta los bordes) |
| `width` | px o % del ancho útil; el alto sale de la proporción |
| `height` | px o % del alto que queda libre; el ancho sale de la proporción |
| `align` | `center` (por defecto), `left`, `right`; ocupa su propia franja |
| `float` | `right`, `left`: columna lateral, el texto siguiente va al lado |
| `radius` / `rotate` / `opacity` | px / grados / `0.0`–`1.0` |
| `caption` | `true`: pie centrado con el texto de `![...]` |

Reglas que evitan errores:
- **Rutas relativas a la carpeta del `.md`**. Hasta la versión 0.7.0 lo eran a la carpeta desde la
  que se ejecuta `slides`: dar el comando con `cd` a la de la presentación vale para todas.
- Usa `width` **o** `height`; los dos juntos fuerzan el tamaño exacto y pueden deformar la imagen.
- Con `float`, la imagen se escribe **antes** del texto que la acompaña. Sin tamaño ocupa hasta el
  45 % del ancho; con `width` o `height`, hasta el 70 %.
- `width`/`height` pueden sacar la imagen de la pantalla. Sin directiva se ajusta sola al hueco:
  es la mejor opción si la imagen es lo último de la slide.
- Si va texto debajo, limita la imagen (`height=60%`); si no, ocupa todo el alto.
- `cover` y `fill` solo admiten `opacity` y `caption` (con `float`, también tamaño y `radius`) y respetan los márgenes.
- `fit=background` solo admite `opacity`; con fotos usa `0.2`–`0.4` para que el texto se lea.
- PNG, JPG, GIF, BMP. Ni SVG ni WebP: convertir a PNG.
- No existen `x`, `y`, `fit=none` ni propiedades indentadas bajo la imagen (saldrían como texto).

Para presentaciones con fotos, sigue la sección **Presentaciones con fotos**, más abajo.

### Tablas
```markdown
| Columna A | Columna B | Columna C |
| :--- | :---: | ---: |
| izquierda | centro | derecha |
| valor | valor | valor |
```
Alineación: `:---` izquierda, `:---:` centro, `---:` derecha.

### Blockquotes
```markdown
> "Texto de la cita aquí."
```

### Bloques de código con resaltado
````markdown
```c
int main() {
    // comentario
    return 0;
}
```
````
Lenguajes soportados: `c`, `python`, `javascript`, `go`, `bash`, y cualquier otro
(el resaltado es general: keywords, strings, símbolos, comentarios).

### Frontmatter (metadatos YAML)
Al inicio del archivo, entre `---`, se puede fijar tema/fuente/escala por defecto:
```markdown
---
theme: dracula
font: JetBrains Mono
scale: 1.2
---

# Primera slide
...
```
Claves disponibles: `theme`/`palette`, `font`/`font-family`, `scale`/`font-scale`, `transition-ms` (duración de las transiciones), `colors:`
(bloque con colores individuales) y `autosplit: auto|false` (ver auto-división arriba).
`logo: img/logo.png` pone un logo fijo arriba a la derecha en todas las slides (`logo-height: 90`,
en px, opcional). `background: img/fondo.png` y `background-opacity: 0.2` ponen un fondo en todas.
Los flags de la CLI (`-p`, `-f`, `-s`, etc.) sobrescriben lo definido en el frontmatter.
⚠️ El primer bloque `---...---` del archivo se interpreta como frontmatter, no como
separador de slide; la primera diapositiva real empieza justo después de cerrarlo.

### Transiciones entre slides
Se configuran por slide con un comentario HTML justo antes del contenido de esa slide:
```markdown
<!-- transition: slide-left -->
# Slide con transición personalizada
```
Tipos válidos: `fade`, `slide-left`, `slide-right`, `slide-up`, `slide-down`, `none`.

### Mostrar por partes
`<!-- pause -->` en su propia línea detiene la slide: cada avance muestra lo siguiente.
Desde la versión 0.9.0; en las anteriores el comentario sale escrito en la slide.
```markdown
- Primera idea
<!-- pause -->
- Segunda idea
```
Vale entre líneas, imágenes y filas de tabla, no dentro de bloques de código ni en portada/cierre.
En PDF y PNG la slide sale completa. Úsalo con moderación: solo si el orden importa al contarlo.

### Portada y cierre
Diseños centrados para la primera y la última slide (desde la versión 0.8.0):
```markdown
<!-- slide-type: cover -->
# Título de la charla
## Subtítulo
categoria: Taller
icono: 🐱
handle: @usuario
```
```markdown
<!-- slide-type: end -->
# Gracias / por venir
descripcion: Texto bajo el título.
botones: Me gusta, Comentar, Guardar
handle: @usuario
```
Los campos son opcionales; `icono` es un emoji o la ruta de una imagen. En estas slides solo valen
`#`, `##`, esos campos y una imagen `fit=background`: listas y párrafos no se muestran.

### Notas del presentador
No se muestran en la diapositiva: salen en la ventana del presentador (tecla `P` o `--presenter`),
en la app móvil y en la consola.
```markdown
<!-- notes: Recordar mencionar el benchmark antes de pasar a la demo -->
```
También soporta forma multilínea:
```markdown
<!-- notes:
Punto 1 a recordar.
Punto 2 a recordar.
-->
```

---

## Estructura recomendada de una presentación

```
# Título de la Presentación
## Subtítulo o autor

Introducción breve del tema.

---
# Sección 1
## Primer punto importante

- Concepto clave
- Otro concepto
  - Detalle adicional

---
# Sección 2
## Comparativa

| Opción | Ventaja | Estado |
| :--- | :--- | :---: |
| A | Rápida | ✅ |
| B | Flexible | ⚠️ |

---
# Conclusión
## Resumen

> "Frase memorable de cierre."

- Punto final 1
- Punto final 2
```

---

## Presentaciones con fotos

No exportes a PNG para pegar encima fotos o logos con Pillow: solo existirían en ese PDF, no al
presentar en vivo. Todo esto se hace en el propio `.md` (`float` y `logo` requieren C-Slides 0.7.0;
`caption`, `background` y `slide-type`, la 0.8.0, y `pause`, la 0.9.0: compruébalo con `slides --version`).

**Logo institucional en todas las slides**: `logo: img/logo.png` en el frontmatter.

**Texto a la izquierda y foto a la derecha** (el diseño por defecto para slides con viñetas):
```markdown
---
# Reparación
## Cables en lugar de botones

<!-- img: float=right -->
![Cautín y cables](img/reparacion.png)

- Se soldaron a los contactos del botón
- Se usó flux, pasta de soldar y cautín
```

**Fotos en fila bajo el texto**, si las viñetas son largas o hay 3 fotos: la imagen al final de la
slide y **sin directiva**; se ajusta sola al hueco.

**Una foto con pie**: `caption=true` y el pie como descripción, `![Placa ya limpia](img/placa.jpg)`.

**Foto con borde o varias juntas, cada una con su pie.** Únelas antes con `scripts/tira.py`
(incluido en esta skill; requiere Pillow):
```bash
python3 <carpeta-de-la-skill>/scripts/tira.py -o img/reparacion.png \
    --borde '#0048b6' --texto '#4a5a78' \
    cautin.jpg:Cautín "placa.jpg:Cables en la placa"
```
- `--borde`: el color `accent` del tema. `--texto`: un gris legible sobre el fondo del tema.
- En columna, 1 o 2 fotos; bajo el texto, hasta 3.
- Con una sola foto sin borde no hace falta el script: usa la foto con `float=right, radius=24, caption=true`.

**Espacio.** Una foto bajo el texto recibe solo el alto que este deja: con `scale: 1.7` a 1080p,
subtítulo y 4 viñetas dejan unos 350 px. Con más de 2 o 3 viñetas, usa `float=right`.

**Comprueba el resultado** antes de entregar: exporta y mira las imágenes generadas.
```bash
cd carpeta && slides -e png -er 1920x1080 presentacion.md
```
Busca avisos "No se encontró", fotos diminutas y texto fuera de la pantalla.

**Convertir una presentación con fotos superpuestas** (un script que exporta a PNG y pega encima):
toma de él qué fotos y pies lleva cada slide y crea una tira por slide. Las que iban a la derecha,
con `float=right` tras el subtítulo; las que iban abajo, al final de la slide. El logo pasa al
frontmatter y el script deja de hacer falta: el PDF sale con `slides -e pdf -er 1920x1080`.

**No es posible**: posición libre (`x`, `y`), imagen encima del texto, ni imágenes
dentro de tablas.

---

## Reglas de diseño para buenos slides

- **Una idea por slide**: No sobrecargar con texto. Si hay mucho, dividir en más slides.
- **Títulos descriptivos**: El H1 es el tema, el H2 es el ángulo o subtema.
- **Listas cortas**: Máximo 5-6 items por lista. Más = nueva slide.
- **Código enfocado**: Mostrar solo el fragmento relevante, no archivos completos.
- **Tablas concisas**: Máximo 4-5 columnas. Preferir 3.
- **Citas para impacto**: Una cita por slide, al final como remate.
- **Imágenes con propósito**: Cada imagen debe aportar información, no decorar.
- **Checklists para progreso**: Usar `- [x]` / `- [ ]` para mostrar avance.

---

## Paletas disponibles

C-Slides trae 11 temas integrados. Informar al usuario sobre las opciones para ejecutar
su presentación:

| Paleta | Comando | Estilo |
| :--- | :--- | :--- |
| `dark` (default) | `./slides archivo.md` | Fondo oscuro, texto blanco, acentos neutros |
| `rose` | `./slides -p rose archivo.md` | Vino oscuro, acentos rosados |
| `monokai` | `./slides -p monokai archivo.md` | Vibrante, títulos rosados, viñetas verdes |
| `nord` | `./slides -p nord archivo.md` | Azul-gris ártico, azules y verdes suaves |
| `light` | `./slides -p light archivo.md` | Fondo blanco, texto oscuro, acentos azules |
| `blue` | `./slides -p blue archivo.md` | Pizarra azul profunda, acentos cielo |
| `ambercat` | `./slides -p ambercat archivo.md` | Ámbar/marrón técnico |
| `dracula` | `./slides -p dracula archivo.md` | Púrpura/rosa/cian vibrante |
| `gruvbox` | `./slides -p gruvbox archivo.md` | Tono tierra retro |
| `catppuccin` | `./slides -p catppuccin archivo.md` | Pastel suave (mocha) |
| `tokyo-night` | `./slides -p tokyo-night archivo.md` | Ciberpunk azul/rosa/cian |

También se pueden fijar colores individuales sin usar un tema completo:
```bash
./slides --bg 1a1a2e --title ff6b9d --text eaeaea --accent 4ecdc4 archivo.md
```

### Abrir presentaciones

```bash
./slides                         # sin argumentos: selector de archivos gráfico
./slides archivo.md              # abrir una presentación
./slides intro.md demo.md        # varias presentaciones, una por pestaña
./slides README.md               # un README sin '---' se auto-divide en slides
```

Atajos de pestañas (Linux/BSD): `Ctrl+O` abrir otro archivo, `Ctrl+A` ver en miniatura los `.md` de la carpeta, `Ctrl+Tab` / `Ctrl+Shift+Tab` cambiar,
`Ctrl+1…9` ir a la pestaña N, `Ctrl+W` cerrar. `Tab` sigue siendo la vista general de slides.
`T` abre el menú de temas para cambiar la paleta en vivo; si el archivo usa colores personalizados,
ese tema base aparece primero como "personalizado" para poder volver a él.
Los flags de tema/colores de la CLI se aplican también a los archivos abiertos desde el selector.

### Exportación

```bash
./slides --export png archivo.md                       # una imagen por slide
./slides --export pdf archivo.md                        # PDF completo
./slides --export jpg archivo.md                        # JPG (más comprimido)
./slides --export svg archivo.md                        # SVG vectorial
./slides --export gif archivo.md                        # GIF animado con transiciones
./slides --export png --export-res 1920x1080 archivo.md # resolución custom (default 1080x1080)
./slides --export png --slide 2 archivo.md               # solo una slide (0-index)
./slides --palette dracula --export pdf archivo.md       # combinar tema + exportación
```

### Otras opciones útiles

| Flag | Descripción |
| :--- | :--- |
| `-p, --palette <nombre>` | Elegir tema |
| `-f, --font-family <str>` | Tipografía (ej. `'JetBrains Mono'`) |
| `-s, --font-scale <num>` | Factor de escala (ej. `1.2`) |
| `-e, --export <tipo>` | Exportar a `pdf`, `png`, `jpg`, `svg` o `gif` |
| `-er, --export-res <WxH>` | Resolución de exportación |
| `-sl, --slide <num>` | Slide específico a exportar (0-index) |
| `--bg / --title / --sub / --text / --accent <hex>` | Colores individuales |
| `--bullet / --num / --table-hdr / --table-row / --table-alt / --table-bdr <hex>` | Colores de tabla |
| `--code-bg / --code-txt / --code-kw / --code-com / --code-str / --code-sym <hex>` | Colores de código |
| `--kiosk <sec>` / `--auto-advance <sec>` | Avance automático cada N segundos (loop infinito) |
| `--transition-ms <ms>` | Duración de las transiciones, 0-10000 (por defecto 300; 0 = corte instantáneo) |
| `[archivo.md ...]` | Uno o varios archivos (pestañas); sin archivos abre el selector |
| `-v, --version` / `-h, --help` | Versión / ayuda |

Los flags de CLI sobrescriben lo definido en el frontmatter del archivo.

---

## Colores configurables individualmente

Cada color del tema se puede sobrescribir por separado. Los flags aceptan hex sin `#`:
- `--bg` / `--title` / `--sub` / `--text` / `--bullet` / `--accent` / `--num`
- `--table-hdr` / `--table-row` / `--table-alt` / `--table-bdr`
- `--code-bg` / `--code-txt` / `--code-kw` / `--code-com` / `--code-str` / `--code-sym`

El flag `--accent` también ajusta `--bullet` automáticamente.

Cuando un usuario no especifica un color, el tema base provee el valor por defecto.

---

## Qué NO soporta C-Slides

- ❌ **Columnas de solo texto** — solo se puede poner una imagen al lado (`float`)
- ❌ **Listas dentro de tablas** — parser lineal no lo soporta  
- ❌ **HTML inline** — ignorado
- ❌ **Más de 2 niveles de listas** — solo `-` y `  -`

Si el usuario pide algo de esta lista, sugerir la alternativa más cercana soportada.

---

## Entrega

Siempre:
1. Crear el archivo `.md` y entregarlo con `present_files`.
2. Incluir el comando de ejecución sugerido (con paleta recomendada según el tema). Si son
   varias presentaciones relacionadas, sugerir abrirlas juntas: `./slides a.md b.md` (pestañas).
3. Mencionar brevemente cuántas slides tiene la presentación.
4. Si el usuario ya sabe qué tema/fuente/escala quiere usar siempre, ofrecer fijarlo vía
   frontmatter en el propio archivo en lugar de repetir flags de CLI cada vez.

Ver `references/ejemplos.md` para ejemplos completos de distintos tipos de presentaciones.
