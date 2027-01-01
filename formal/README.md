# Modelo formal en Lean 4

Modelo ejecutable de la parte de C-Slides que decide qué va en cada diapositiva. Sirve para dos cosas:

1. **Demostrar** propiedades para cualquier entrada.
2. **Cruzar** resultados: Lean compila el modelo a C y de ahí a un ejecutable (`slides-modelo`), cuya
   salida se compara con la de `libslider.so` en miles de documentos aleatorios.

Las demostraciones hablan del modelo, no del C. Lo que une a los dos es el cruce, que es un test.

```bash
make lean        # comprueba las demostraciones y compila slides-modelo
make test-lean   # además, lo cruza con libslider.so
CASOS_LEAN=20000 SEMILLA_LEAN=7 make test-lean
```

Solo necesita [elan](https://github.com/leanprover/elan), que descarga la versión de `lean-toolchain`.
No usa Mathlib. El presentador no depende de nada de esto.

## Qué se modela

| Módulo | C | Propiedades demostradas |
| :--- | :--- | :--- |
| `Slides/Linea.lean` | `parse_line()` | Texto, marca y columnas caben en los búferes de `ParsedLine` |
| `Slides/Paginacion.lean` | `slider_load()` y la auto-división | `carga_limites`, `valla_cierra`, `valla_abre`, `autodivision_conserva` |
| `Slides/Navegacion.lean` | `navigate.c` | Avanzar y retroceder se deshacen entre sí, nunca salen del rango y solo se detienen en los extremos |

- `carga_limites`: nunca se superan `MAX_SLIDES`, `MAX_LINES` ni `MAX_PAUSES`.
- `valla_cierra` / `valla_abre`: una valla de código cambia de estado aunque la diapositiva esté llena.
- `autodivision_conserva`: la auto-división no pierde, duplica ni reordena líneas. Vale para documentos
  sin directivas `<!-- -->` y con menos de `MAX_SLIDES` diapositivas.

## Qué queda fuera

- Los valores de las directivas (transición, opciones de imagen, texto de las notas) y del frontmatter,
  salvo `autosplit`.
- Las pausas cuyo único contenido nuevo es una imagen de fondo: el C las quita y el modelo no.
- La carpeta que el C antepone a las imágenes que existen.
- Los bytes `\0`, los lexers de resaltado y el render.

## Al cambiar el parser

Cambia `parser.c` o `navigate.c` y el modelo a la vez. Si difieren, `make test-lean` muestra el documento
y la primera línea distinta. Cada `L` del volcado es `tipo [texto] [marca] [columnas]`, en hexadecimal.
