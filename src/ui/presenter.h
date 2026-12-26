#ifndef PRESENTER_H
#define PRESENTER_H

#include "../../slider.h"
#include <cairo/cairo.h>

/* Vista del presentador: diapositiva actual y siguiente, notas, tiempo y hora.
 * Solo dibuja con cairo; la ventana la gestiona el backend (backend_unix.c o backend_win32.c). */

typedef struct {
    cairo_surface_t *body;   /* miniaturas y notas ya dibujadas */
    unsigned rev;
    int current, step, w, h;
} PresenterView;

/* Huella del aspecto de s en una vista de w x h: cambia con el archivo, su
 * recarga, el tema, la fuente o el tamaño. Nunca es 0. */
unsigned presenter_rev(const Slider *s, int w, int h);

/* Dibuja la vista en w x h. view_w/view_h: tamaño con el que se ven las
 * diapositivas en la ventana principal. s NULL = no hay presentación. Las
 * miniaturas solo se rehacen si algo cambió: se puede llamar cada segundo. */
void presenter_render(PresenterView *v, cairo_t *cr, int w, int h, Slider *s, int current,
                      int view_w, int view_h, double elapsed_ms, const char *clock);
void presenter_free(PresenterView *v);

#endif
