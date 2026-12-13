# Roadmap

Solo lo pendiente; lo ya hecho está en el historial de git y en el README.

## Próximo (cambios pequeños)

- **Enlaces Markdown** `[texto](url)`: hoy no se reconocen.
- **Duración de transición configurable** desde CLI (`--transition-ms`) y frontmatter;
  `TRANSITION_DEFAULT_MS` está fija en 300 ms.
- **Ocultar número y barra de progreso** desde CLI o frontmatter; hoy solo con la tecla `N`.

## Funcionalidades

- **Imagen de fondo** por slide o global.
- **Imágenes a sangre**: `fit=cover` respeta los márgenes; falta poder ocupar toda la slide.
- **Notas del presentador en una segunda ventana**; hoy solo se imprimen en consola.
- **Más lenguajes en el resaltado**: Rust, Java (hay C, Python, Go, JS, TS, TSX, HTML, CSS y shell).
- **Separador horizontal dentro de una slide** (`***`, `___`); `---` ya divide slides.

## Plataformas

- **Backend nativo para Wayland**, sin dependencia de X11.
- **Windows**: pestañas, selector propio y vista de carpeta (`Ctrl+A`), que solo existen en X11.
  Verificar antes que compila con MinGW: `filepicker.c` y `tabs.c` usan `realpath`.

## Calidad

- Declarar en una cabecera `parse_line`, que los tests de Python usan sin que esté en ningún `.h`.
- Tests de la interfaz (selector, pestañas, menú de temas, vista de carpeta): no hay ninguno.

## Layouts disenados: cover y end (mini motor de plantillas)

Objetivo: replicar la identidad visual de Cover Creator (herramienta web del portfolio
xeland314.github.io) sin clonar sus 21 templates. Solo 2-3 layouts especiales; todo lo
demas sigue siendo markdown puro. Aprovechar el mecanismo existente de directivas en
comentarios HTML (<!-- transition -->, <!-- notes -->, <!-- img: -->).

### Directiva propuesta

    <!-- slide-type: cover -->
    # Titulo grande de la portada
    ## Subtitulo
    categoria: DEEP DIVE
    icono: (emoji o ruta a PNG)

    <!-- slide-type: end -->
    # Thanks for / Reading!
    descripcion: Si te ha gustado este contenido, sigueme para mas.
    handle: @xeland314

Reglas:
- La directiva debe ser la PRIMERA linea de la slide (el parser ya divide por ---).
- Keys desconocidas se ignoran con warning en stderr (no fallar).
- Sin directiva => layout markdown normal (comportamiento actual intacto).
- Opcional fase 2: <!-- slide-type: quote --> con autor.

### Parser (src/core/parser.c)

1. Detectar <!-- slide-type: X --> al inicio de slide; guardar slide->layout (enum
   LAYOUT_MARKDOWN | LAYOUT_COVER | LAYOUT_END) en struct Slide (internal.h).
2. Parsear las keys siguientes como pares clave:valor de linea simple:
   - cover: titulo (de # ), subtitulo (## ), categoria (categoria:), icono (icono:)
   - end: dos lineas del #  separadas por / o campos first/second, descripcion,
     handle.
3. Tests: slide con directiva produce layout correcto; keys invalidas no crashean;
   slides normales siguen igual (los tests actuales deben pasar).

### Renderer (nuevo src/render/render_layout.c + hook en renderer.c)

Composicion Cairo/Pango del layout COVER sobre el canvas estandar (1080x1350 base,
respetar --export-res):
- Fondo: color theme.bg + 3 orbes radiales translucidos del color accent (cairo
  radial gradient, blur simulado con varios circulos concentricos alpha decreciente).
- Grid sutil: lineas verticales/horizontales cada 48px, stroke rgba blanco 7%.
- Badge de categoria arriba-centro: rounded rect con borde accent, texto uppercase
  tracking amplio (Pango letter-spacing via markup span letter_spacing).
- Titulo centrado, font ~72px * font_scale, bold; subtitulo debajo ~32px en theme.sub.
- Circulo con icono (emoji via Pango markup o imagen cacheada si icono: es ruta).
- Footer: handle en mono + logo.png (ya existe en raiz) abajo.
Composicion END similar: dos lineas gigantes, descripcion, fila de 3 botones sociales
(rects redondeados con textos Like/Comment/Save), footer.

### Temas compartidos con Cover Creator

Cover Creator define los mismos temas en TypeScript
(xeland314.github.io/src/components/tools/covers/types.ts -> THEME_STYLES +
THEME_BG_COLORS: dark, rose, blue, ambercat, catppuccin, obsidian, midnight...).
Plan de sincronizacion:
1. Extraer los hex a un JSON unico: tools/themes.json (bg, text, sub, footer, badge,
   accent, code-bg...) por tema, versionado en el portfolio.
2. Escribir scripts/gen_themes.py que lea themes.json y EMITA src/core/themes_data.c
   (array C de structs Theme). Anadir target make themes al Makefile.
3. Mapear los nombres de paleta ya existentes en slides.c a los nuevos valores para
   no romper los tests actuales; los temas nuevos (obsidian, midnight) se agregan.
4. Los ports (Python ctypes) heredan gratis porque usan slider.h.

### Criterios de aceptacion

- ./slides --palette rose demo-cover.md renderiza portada con badge/titulo/icono/footer.
- Export png/pdf/svg/gif respetan los layouts nuevos (misma ruta de render).
- Slides markdown puras quedan pixel-identicas a la version anterior (regression).
- make test verde (los actuales + los nuevos de parser/layout).
- make themes regenera themes_data.c desde themes.json sin diffs manuales.
