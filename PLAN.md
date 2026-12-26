# Roadmap

Solo lo pendiente; lo ya hecho está en el historial de git y en el README.

## Próximo (cambios pequeños)

- **Ocultar número y barra de progreso** desde CLI o frontmatter; hoy solo con la tecla `N`.

## Presentador en otra computadora (Windows y Linux)

Ver las notas, la diapositiva actual, la siguiente y el cronómetro, y pasar diapositivas, desde
otra computadora.

Hecho: la página web de `slides-remote`, para cualquier sistema con navegador. Falta que la
computadora que proyecta pueda ser Windows:

1. **Ventana del presentador en Windows** (`P`): `presenter.c` ya dibuja sin depender del sistema;
   falta la segunda ventana en `backend_win32.c`.
2. **`--remote` en Windows**, para proyectar desde Windows y controlarlo desde fuera: otro canal en
   lugar del socket Unix, con las mismas reglas de seguridad (`remote_parse()` valida las rutas).

## Conversor de PowerPoint a Markdown

Script aparte (`tools/pptx2slides.py`, solo biblioteca estándar: un `.pptx` es un ZIP con XML), no
dentro de `slides`. Google Slides entra por la misma vía: Archivo > Descargar > `.pptx`.

- **Se convierte**: títulos, listas con niveles, negrita y cursiva, enlaces, tablas, imágenes
  (a una carpeta junto al `.md`) y notas.
- **Transiciones**: fundido a `fade` y empujar/desplazar a `slide-*`; el resto, sin transición y con aviso.
- **Animaciones de objetos**: no hay equivalente. Paso previo útil también sin conversor:
  `<!-- pause -->`, que muestra el contenido por partes con cada avance. Las entradas «al hacer
  clic» se convierten en pausas; énfasis, trayectorias y salidas se descartan con aviso.
- **Diapositivas de diseño libre** (SmartArt, gráficos, cajas superpuestas): opción de usar una
  imagen de la diapositiva entera con `fit=background`, hecha con LibreOffice si está instalado.
- Al terminar, un resumen de lo que se perdió en cada diapositiva.

Visto en 17 `.pptx` reales de 2018 (222 diapositivas): casi la mitad no tiene título en su
marcador (hay que deducirlo o dejarla sin él); solo una presentación anima objetos, y 36 de sus 37
entradas son de imágenes, así que `pause` debe valer también entre imágenes, no solo entre líneas.

Primera versión: texto, imágenes, tablas, notas y resumen. Después, `pause` y sus conversiones.

## Funcionalidades

- **Más lenguajes en el resaltado**: Rust, Java (hay C, Python, Go, JS, TS, TSX, HTML, CSS y shell).
- **Separador horizontal dentro de una slide** (`***`, `___`); `---` ya divide slides.

## Plataformas

- **Wayland**: escala fraccionaria (hoy dibuja a la entera superior y el escritorio reduce) y métodos de entrada (IME) en el filtro del selector.
- **Windows**: pestañas, selector propio y vista de carpeta (`Ctrl+A`), que solo existen en Linux/BSD.

## Calidad

- Declarar en una cabecera `parse_line`, que los tests de Python usan sin que esté en ningún `.h`.
- Tests de la interfaz (selector, pestañas, menú de temas, vista de carpeta): no hay ninguno.

## Layouts diseñados

Hechos: `slide-type: cover` y `end` (`src/render/render_layout.c`). Falta:

- `<!-- slide-type: quote -->` con autor (opcional).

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

### Criterio de aceptación

- `make themes` regenera `themes_data.c` desde `themes.json` sin diffs manuales.
