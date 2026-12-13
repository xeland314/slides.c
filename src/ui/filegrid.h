#ifndef FILEGRID_H
#define FILEGRID_H

#include "../../slider.h"
#include <cairo/cairo.h>
#include <limits.h>
#include <stddef.h>

/* Vista de carpeta (Ctrl+A): cuadrícula con la primera diapositiva de cada
 * archivo Markdown de una carpeta, al estilo de la vista general (Tab).
 * Las miniaturas se generan de una en una (fg_load_next) para no bloquear la
 * ventana en carpetas grandes. Solo dibuja con cairo/pango. */

#define FILEGRID_COLS 4
#define FILEGRID_ROWS 3   /* filas visibles; el resto con desplazamiento */

typedef struct {
    char            *name;
    cairo_surface_t *thumb;     /* NULL si no se ha generado o falló */
    int              tried;     /* 1 = ya se intentó cargar */
    int              n_slides;
} FGEntry;

typedef struct {
    char     dir[PATH_MAX];
    FGEntry *entries;
    int      n;
    int      sel;
    int      scroll;            /* primera fila visible */
    int      thumb_w, thumb_h;  /* ventana para la que se generaron */
    char     status[256];
} FileGrid;

/* Lista los .md de dir (NULL = directorio actual) y preselecciona el archivo
 * con ese nombre (puede ser NULL) */
void fg_init(FileGrid *g, const char *dir, const char *select_name);
void fg_free(FileGrid *g);
/* Mueve la selección (dx columnas, dy filas). Devuelve 1 si cambió */
int  fg_move(FileGrid *g, int dx, int dy);
/* Selecciona la entrada i (se ajusta al rango) */
void fg_select(FileGrid *g, int i);
/* Índice de la entrada bajo (x, y) o -1 */
int  fg_hit(const FileGrid *g, int w, int h, int x, int y);
/* Ruta completa de la entrada seleccionada. Devuelve 0 si no hay */
int  fg_selected_path(const FileGrid *g, char *out, size_t n);
void fg_set_status(FileGrid *g, const char *msg);
/* Genera la siguiente miniatura visible pendiente para una ventana w x h.
 * Devuelve 1 si generó alguna (hay que redibujar), 0 si no queda trabajo */
int  fg_load_next(FileGrid *g, int w, int h, void (*configure)(Slider *));
/* is_open(path, ctx) indica si el archivo ya está en una pestaña (puede ser NULL) */
void fg_render(const FileGrid *g, cairo_t *cr, int w, int h,
               int (*is_open)(const char *path, void *ctx), void *ctx);

#endif
