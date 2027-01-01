# C-Slides

Un presentador de diapositivas minimalista y de alto rendimiento escrito en **C** utilizando **Cairo** y **Pango**. Renderiza archivos Markdown directamente en pantalla con transiciones suaves, temas visuales y exportación a PNG/PDF/SVG/GIF/JPG.

## Previsualización

| Dark (Default) | Monokai |
| :---: | :---: |
| ![Dark](examples/preview_dark.png) | ![Monokai](examples/preview_monokai.png) |

| Nord | Rose |
| :---: | :---: |
| ![Nord](examples/preview_nord.png) | ![Rose](examples/preview_rose.png) |

| Light | Ambercat |
| :---: | :---: |
| ![Light](examples/preview_light.png) | ![Ambercat](examples/preview_ambercat.png) |

| Blue | Catppuccin |
| :---: | :---: |
| ![Blue](examples/preview_blue.png) | ![Catppuccin](examples/preview_catppuccin.png) |

| Dracula | Gruvbox |
| :---: | :---: |
| ![Dracula](examples/preview_dracula.png) | ![Gruvbox](examples/preview_gruvbox.png) |

| Tokyo Night | |
| :---: | :---: |
| ![Tokyo Night](examples/preview_tokyo-night.png) | |

## Características

### Contenido Markdown
- Títulos (`#` a `######`) con tamaños decrecientes
- Párrafos con word-wrapping automático
- Listas con viñetas (dos niveles: la sangría de 2 espacios o más, o un tabulador, es el segundo)
- Listas numeradas (`1.`, `a)`, `iv)`, etc.)
- Listas de tareas (`- [ ]` / `- [x]`)
- Blockquotes con barra lateral
- Imágenes PNG/JPG/GIF/BMP (auto-escalado, caché de 64 slots)
- Tablas con ancho proporcional, wrapping, filas alternadas y cabecera
- Bloques de código (fenced) con resaltado de sintaxis
- Códulo inline (`código`)
- Énfasis: **bold**, *italic*, ***combinado***
- Enlaces `[texto](url)`, clicables en la ventana y en el PDF exportado

### Transiciones entre diapositivas
- `fade` — Fundido cruzado
- `slide-left` — Entrada desde la derecha
- `slide-right` — Entrada desde la izquierda
- `slide-up` — Entrada desde abajo
- `slide-down` — Entrada desde arriba
- `none` — Corte instantáneo
- Duración: 300ms por defecto, configurable con `--transition-ms` o `transition-ms:` en frontmatter (0-10000, `0` = instantáneo); easing smoothstep
- Configurables por slide via `<!-- transition: tipo -->`

### Mostrar una diapositiva por partes
`<!-- pause -->`, solo en su línea, detiene la diapositiva ahí: cada avance muestra el trozo siguiente.
```markdown
# Tres ideas
- Primera
<!-- pause -->
- Segunda
<!-- pause -->
![Foto](foto.png)
```
- Vale entre líneas, imágenes y filas de tabla (hasta 32 por diapositiva); no dentro de un bloque de código ni en `cover`/`end`. Lo ya visible no se mueve.
- Al retroceder se deshace parte a parte; `Inicio`, `Fin` e ir a una diapositiva la abren por su primera parte.
- En modo kiosk, el intervalo cuenta para cada parte.
- Las exportaciones, la vista general y las miniaturas muestran la diapositiva completa.
- La ventana del presentador y el control remoto enseñan lo que ve el público y lo que saldrá después.
- Ejemplo: `examples/pause.md`

### Temas visuales (11 integrados)
| Tema | Descripción |
| :--- | :--- |
| `dark` | Fondo oscuro, texto blanco, acentos neutros |
| `rose` | Vino oscuro, acentos rosados |
| `monokai` | Vibrante, títulos rosados, viñetas verdes |
| `nord` | Azul-gris ártico, azules y verdes suaves |
| `light` | Fondo blanco, texto oscuro, acentos azules |
| `blue` | Pizarra azul profunda, acentos cielo |
| `ambercat` | Ámbar/marrón técnico |
| `dracula` | Púrpura/rosa/cian vibrante |
| `gruvbox` | Tono tierra retro |
| `catppuccin` | Pastel suave (mocha) |
| `tokyo-night` | Ciberpunk azul/rosa/cian |

### Frontmatter (metadatos YAML)
Configuración incrustada al inicio del archivo:
```markdown
---
theme: dracula
font: JetBrains Mono
scale: 1.2
transition-ms: 500
colors:
  bg: "#0f0f23"
  title: "#ff6b6b"
  sub: "#a9b1d6"
  body: "#c0caf5"
  bullet: "#7dcfff"
  accent: "#7aa2f7"
  num: "#565f89"
  table-hdr: "#1a1b26"
  table-row: "#24283b"
  table-alt: "#1f2335"
  table-bdr: "#3b4261"
  code-bg: "#1a1b26"
  code-txt: "#c0caf5"
  code-kw: "#bb9af7"
  code-com: "#565f89"
  code-str: "#9ece6a"
  code-sym: "#f7768e"
---
```

### Auto-división (archivos sin separadores)
Si el archivo no tiene ninguna línea `---` fuera de bloques de código, C-Slides lo divide solo para que un README normal se pueda presentar sin modificarlo:

- Cada título `#` o `##` inicia una diapositiva nueva (si la actual ya tiene contenido).
- Excepción: un `##` justo después de un `#` se queda en la misma diapositiva (portada título + subtítulo).
- Si una diapositiva acumula demasiado contenido (más de 12 líneas) sin títulos, se corta en la siguiente línea vacía y la continuación lleva como subtítulo el último título seguido de `(cont.)`.
- Las listas o párrafos largos sin líneas vacías también se cortan, en un elemento de primer nivel, unas pocas líneas después del límite.
- Las tablas, bloques de código y sub-viñetas no se parten en el corte por longitud.

Para desactivarlo, añade `autosplit: false` al frontmatter (también acepta `off` o `no`). Con `auto`, `true`, `on` o `yes` queda activo (valor por defecto). Si el archivo tiene separadores `---`, nunca se aplica.

Al cargar un archivo dividido se muestra en la terminal: `[slides] Auto-división: N slide(s) generados`.

### Notas del presentador
- `<!-- notes: texto -->` en una línea
- `<!-- notes:` ... `-->` multilinea
- Se imprimen en la terminal al navegar
- `P` (o `--presenter`) abre la **ventana del presentador**: notas, diapositiva actual
  y siguiente, cronómetro y hora. Llévala a la pantalla del portátil y deja la principal en el
  proyector. `R` reinicia el cronómetro; se puede pasar de diapositiva desde ella.

### Portada y cierre

```markdown
<!-- slide-type: cover -->
# Título de la charla
## Subtítulo
categoria: Taller
icono: 🐱
handle: @usuario

---

<!-- slide-type: end -->
# Gracias / por venir
descripcion: Texto bajo el título.
botones: Me gusta, Comentar, Guardar
handle: @usuario
```

Son dos diseños centrados con los colores del tema; el tamaño se adapta a la resolución.
`slide-type` afecta solo a esa diapositiva. Todos los campos son opcionales: `icono` es un emoji
o la ruta de una imagen, ` / ` parte en dos líneas el título del cierre, y `botones` admite hasta
cinco. Cualquier otro texto se omite y se avisa en la terminal. Ejemplo: `examples/cover_end.md`.

### Hot reload
- Detecta cambios en el archivo `.md` cada 500ms
- Recarga automática preservando tema, fuente y escala
- Notificación en consola

### Exportación
- `--export png` — Exporta diapositivas a PNG (una por slide)
- `--export pdf` — Exporta todas las slides a un solo PDF
- `--export svg` — Exporta diapositivas a SVG (vectorial, una por slide)
- `--export gif` — Exporta todas las slides como GIF animado
- `--export jpg` / `--export jpeg` — Exporta diapositivas a JPEG (una por slide, calidad 90)
- `--export-res WxH` — Resolución personalizada (defecto: 1080x1080)
- `--slide N` — Seleccionar diapositiva específica (0-index, para png/svg/jpg)

### Backends de ventana
- **Win32** (Windows nativo) — GDI double-buffer, timer 60fps
- **Wayland** (Linux/BSD) — Nativo, sin XWayland: al ritmo de la pantalla y nítido con escala 2x
- **X11** (Linux/BSD) — Doble buffer, framerate adaptativo
- Teclado, ratón, pantalla completa en todos

## Requisitos

### Linux
```bash
sudo apt install flex libcairo2-dev libpango1.0-dev libx11-dev \
  libwayland-dev wayland-protocols libxkbcommon-dev
```
`make` incluye X11 y Wayland según las bibliotecas que encuentre; con una basta. Para elegir:
`make X11=0` (solo Wayland) o `make WAYLAND=0` (solo X11). Tras cambiarlo, `make clean`.

### Windows (MSYS2 UCRT64)
Instala las dependencias desde la terminal UCRT64 de MSYS2 (no PowerShell):
```
pacman -S mingw-w64-ucrt-x86_64-cairo mingw-w64-ucrt-x86_64-pango \
          mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-pkgconf make flex
```

## Compilar

```bash
make
```

Esto produce:
- `slides` / `slides.exe` — Presentador interactivo
- `libslider.so` / `slider.dll` — Librería compartida (para Python ctypes)

En Windows, el Makefile auto-detecta MSYS2 (`C:/msys64/ucrt64`, `C:/msys2/ucrt64`).
Si ya tienes Cairo y Pango en `mingw64`, también sirve: se usa si no hay `ucrt64` o si compilas desde la
terminal MINGW64. Ya no se prueba en la CI, porque MSYS2 está retirando ese entorno y no ofrece esos paquetes.
Si usas Cygwin GCC, el Makefile muestra una advertencia.

Los nombres de archivo con caracteres fuera del idioma del sistema necesitan Windows 10 1903 o posterior.

## Uso

```bash
./slides [opciones] [presentacion.md ...]
```

Sin argumentos se abre un selector de archivos gráfico. Con varios archivos, cada uno se abre en una pestaña.

En Linux, la documentación completa está disponible vía `man`:
```bash
man slides
```

### Opciones

| Flag | Descripción |
| :--- | :--- |
| `-p, --palette <nombre>` | Elegir tema (dark, rose, monokai, nord, light, ...) |
| `-f, --font-family <str>` | Tipografía (ej. 'Arial', 'JetBrains Mono') |
| `-s, --font-scale <num>` | Factor de escala (ej. 1.2) |
| `-e, --export <tipo>` | Exportar a 'pdf', 'png', 'svg', 'gif' o 'jpg' |
| `-er, --export-res <WxH>` | Resolución de exportación (ej. 1920x1080) |
| `-sl, --slide <num>` | Slide específico para exportar (0-index, para png/svg/jpg) |
| `--kiosk <sec>` | Avance automático cada N segundos (bucle infinito) |
| `--auto-advance <sec>` | Igual que --kiosk |
| `--transition-ms <ms>` | Duración de las transiciones, 0-10000 (por defecto 300; 0 = corte instantáneo) |
| `--presenter` | Abre la ventana del presentador al arrancar |
| `--backend <nombre>` | Sistema de ventanas: `auto` (por defecto), `wayland` o `x11` |
| `--remote` | Control remoto desde el móvil (ver [`remote/README.md`](remote/README.md)) |
| `--remote-root <dir>` | Carpeta que el móvil puede abrir (por defecto, la del primer archivo) |
| `--remote-socket <ruta>` | Ruta del socket de control |
| `--bg`, `--title`, `--sub`, … | 17 colores vía CLI (ver [`docs/colors.md`](docs/colors.md)) |
| `-v, --version` | Versión |
| `-h, --help` | Ayuda |

Los argumentos CLI sobrescriben la configuración de frontmatter. La lista completa
de colores y su uso en frontmatter está en [`docs/colors.md`](docs/colors.md).

### Controles

| Tecla | Acción |
| :--- | :--- |
| `→` `Enter` `Space` `PageDown` | Siguiente diapositiva |
| `←` `Backspace` `PageUp` | Diapositiva anterior |
| `Home` | Primera diapositiva |
| `End` | Última diapositiva |
| `F` `F11` | Pantalla completa (toggle) |
| `Ctrl++` | Acercar (zoom in) |
| `Ctrl+-` | Alejar (zoom out) |
| `Ctrl+0` | Restablecer zoom |
| `Tab` | Vista general (mini-mapa de todas las slides) |
| `→` `←` `↑` `↓` `Enter` | Navegar y seleccionar en vista general |
| `Esc` | Salir / Cerrar vista general |
| `N` | Mostrar/ocultar número de slide y barra de progreso |
| `T` | Menú de temas: cambia el tema en vivo |
| `→` `←` `↑` `↓` `Enter` | Navegar y aplicar en el menú de temas (`Esc`/`T` cierra) |
| `P` | Ventana del presentador: notas, siguiente y cronómetro |
| `R` | Reiniciar el cronómetro del presentador |
| `Q` | Salir |

Ratón: clic izquierdo/rueda-arriba = anterior, clic derecho/rueda-abajo = siguiente. Clic izquierdo sobre
un enlace `http(s)://` o `mailto:` lo abre en el navegador; otros destinos (rutas, `#ancla`) solo se muestran.

El menú de temas (`T`) muestra la diapositiva actual renderizada con cada paleta. Si la presentación
se abrió con colores personalizados (bloque `colors:` del frontmatter o flags `--bg`, `--title`, …),
ese tema base aparece primero como **personalizado** para poder volver a él. El tema elegido se
conserva en la recarga en caliente y es independiente en cada pestaña. Funciona en Linux/BSD y Windows.

### Selector de archivos y pestañas (Linux/BSD)

Si ejecutas `./slides` sin archivo, aparece un selector de archivos Markdown (`.md`, `.markdown`)
dentro de la propia ventana. Puedes abrir varias presentaciones a la vez como pestañas; la barra
de pestañas aparece cuando hay 2 o más abiertas (y no estás en pantalla completa). Los archivos
abiertos desde el selector reciben las mismas opciones de CLI (tema, fuente, colores, kiosk, transición).

| Tecla | Acción |
| :--- | :--- |
| `Ctrl+O` | Abrir otro archivo (selector) en una pestaña nueva |
| `Ctrl+A` | Vista de carpeta: miniaturas de los `.md` de la carpeta actual |
| `Ctrl+Tab` / `Ctrl+PageDown` | Pestaña siguiente |
| `Ctrl+Shift+Tab` / `Ctrl+PageUp` | Pestaña anterior |
| `Ctrl+1` … `Ctrl+9` | Ir a la pestaña N |
| `Ctrl+W` | Cerrar pestaña (la última abre el selector) |
| `↑` `↓` `PgUp` `PgDn` `Enter` | Navegar/abrir en el selector |
| `Backspace` | Selector: borrar filtro o subir de carpeta |
| (escribir) | Selector: filtrar por nombre |
| `Ctrl+H` | Selector: mostrar/ocultar archivos ocultos |
| `Esc` | Selector: limpiar filtro / volver (sale si no hay pestañas) |

La vista de carpeta (`Ctrl+A`) es como la vista general (`Tab`), pero con archivos: muestra la primera
diapositiva de cada `.md`/`.markdown` de la carpeta del archivo activo, con su número de diapositivas
y un `●` si ya está abierto. Flechas, `PgUp`/`PgDn`, `Home`/`End` o la rueda para moverse; `Enter` o clic
para abrirlo en una pestaña (o ir a ella si ya existe); `Esc` o `Ctrl+A` para volver. Para ver otra carpeta,
navega hasta ella con el selector (`Ctrl+O`) y pulsa `Ctrl+A`.

También con el ratón: clic en una pestaña para activarla, en `×` para cerrarla y en `+` para abrir el selector;
en el selector, clic para seleccionar y doble clic para abrir. En Windows se usa el diálogo nativo
"Abrir archivo" cuando no se indica archivo (sin pestañas).

### Control remoto desde el móvil u otra computadora

`--remote` abre un socket local para controlar la presentación desde la app móvil
(`remote/mobile`, Flutter) a través del puente `slides-remote` (`remote/server`, Go + SQLite):
pasar diapositivas, ver la actual y la siguiente en miniatura, leer las notas y abrir otras presentaciones de la carpeta abierta y sus subcarpetas.

```bash
make remote
./slides --remote charlas/intro.md
remote/server/slides-remote        # muestra la URL (vale en un navegador) y el PIN
```

Funciona en Linux/BSD y en Windows (10 1903 o posterior).

Detalles, seguridad y API en [`remote/README.md`](remote/README.md).

### Convertir desde PowerPoint o Google Slides

```bash
python3 tools/pptx2slides.py charla.pptx     # crea charla.md y charla_img/
./slides charla.md
```

Solo necesita Python 3. Google Slides vale descargando la presentación como `.pptx`; los `.ppt`
antiguos hay que guardarlos antes en ese formato.

- **Se convierte**: títulos, listas, negrita y cursiva, enlaces, tablas, imágenes con su pie, fondos,
  notas, transiciones de fundido y empuje, y las animaciones de entrada al hacer clic, como `<!-- pause -->`.
- **No se conserva**: la posición exacta, los colores y fuentes (elige un tema claro u oscuro según el
  original), flechas, recortes, audio, vídeo y los demás efectos. Al terminar dice qué se pierde en
  cada diapositiva; si el contenido no cabe, la reparte en varias «(cont.)».
- **Gráficos, SmartArt y diseños libres**: `--as-image 3,7` pone esas diapositivas enteras como imagen, y
  `--as-image auto`, todas las que tengan gráficos o SmartArt. Necesita LibreOffice y `pdftoppm`.
- `-o salida.md`, `--theme nord` y `--force` (sobrescribe el `.md`). Repasa el resultado antes de presentar.

### Modo kiosk
`--kiosk N` avanza automáticamente a la siguiente diapositiva cada N segundos. Al llegar a la última, vuelve a la primera en bucle infinito. Ideal para vitrinas, displays públicos o ferias. La navegación manual resetea el contador.

```bash
./slides --kiosk 5 presentacion.md
./slides --auto-advance 10 presentacion.md
```

### Imágenes (`docs/images.md`)

```markdown
![foto](img/foto.jpg)

<!-- img: height=60%, radius=20, align=right -->
![captura](img/captura.png)
```

La directiva `<!-- img: clave=valor, ... -->` controla ajuste, tamaño, opacidad, bordes
redondeados, rotación y alineación de la imagen siguiente. Con `float=right` o `float=left` la
imagen forma una columna y el texto va al lado; con `caption=true` lleva pie y con
`fit=background` va detrás del texto, hasta los bordes (`background:` en el frontmatter, para todas). `logo: ruta.png` en el frontmatter pone un logo
fijo en todas las diapositivas. Para varias fotos en fila con pie, únelas con
`skills/scripts/tira.py`. Las rutas son relativas a la carpeta del `.md`.

Referencia, recetas y limitaciones en [`docs/images.md`](docs/images.md).

## Ejemplos

```bash
./slides examples/features.md
./slides examples/images_layout.md
./slides examples/cover_end.md            # portada, cierre, pie y fondo de imagen
./slides examples/transitions.md
./slides examples/pause.md                # mostrar por partes
./slides examples/custom_colors.md
./slides --palette dracula examples/frontmatter.md
./slides examples/img_config.md
./slides examples/links.md
./slides examples/autosplit.md            # README sin separadores '---'
./slides --export pdf --export-res 1920x1080 presentacion.md
./slides --export gif presentacion.md
./slides --export jpg --export-res 1920x1080 presentacion.md
./slides --export svg --slide 0 presentacion.md
./slides -e png -sl 2 presentacion.md     # exporta solo slide 3 como PNG
```

## Arquitectura

```
slider.h              API pública
src/
  core/
    parser.c          Parser Markdown + frontmatter + transiciones
    navigate.c        Paso entre diapositivas y entre las partes de <!-- pause -->
    themes.c          11 temas visuales
    highlighter.c     Resaltado de sintaxis genérico
    internal.h        Estructuras internas (Slide, Slider, Theme)
  render/
    renderer.c        Motor Cairo/Pango (solo slider_render)
    render_util.c     Utilidades de render (layouts, markup)
    image_cache.c     Caché de imágenes y GIF fotograma a fotograma
    render_table.c    Dibujado de tablas
    render_code.c     Bloques de código con syntax highlighting
    render_links.c    Enlaces: estilo, zonas clicables y PDF
    render_transition.c  Transiciones entre diapositivas
    render_layout.c   Diseños de portada y cierre (slide-type)
    export_png.c      Exportación a PNG
    export_jpg.c      Exportación a JPG
    export_pdf.c      Exportación a PDF
    export_gif.c      Exportación a GIF animado
    export_svg.c      Exportación a SVG
  ui/
    backend_win32.c   Ventana Win32 (nativa)
    backend_unix.c    Bucle de Linux/BSD (modo presentador + selector + pestañas)
    platform_x11.c    Ventanas y eventos de X11
    platform_wayland.c  Ventanas y eventos de Wayland
    filepicker.c      Selector de archivos Markdown (Cairo/Pango)
    filegrid.c        Vista de carpeta con miniaturas (Ctrl+A, Linux/BSD)
    tabs.c            Pestañas de presentaciones
    thememenu.c       Menú de temas en vivo (tecla T)
    presenter.c       Vista del presentador (tecla P)
    pathutil.c        Ruta real de un archivo (resuelve enlaces)
    remote.c          Socket de control remoto (--remote)
    remote_state.c    Estado y miniaturas para el control remoto
    help.c            Ayuda (--help / --version)
    help.h
    main.c            CLI + punto de entrada
```

## Tests

```bash
make test
```

Ejecuta 717 tests unitarios y de integración (Python + ctypes sobre `slider.dll` / `libslider.so`).

```bash
make test-lean
```

Comprueba las demostraciones del modelo en Lean 4 y lo cruza con `libslider.so` en miles de documentos
aleatorios (necesita [elan](https://github.com/leanprover/elan); ver `formal/README.md`).

```bash
make bench
```

Mide memoria (modelo, heap, pico de RSS) y tiempos de carga, dibujo y transición
con presentaciones sintéticas (solo Linux).
