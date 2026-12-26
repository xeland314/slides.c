#ifndef RENDER_LAYOUT_H
#define RENDER_LAYOUT_H

#include <cairo/cairo.h>
#include "../../slider.h"
#include "../core/internal.h"

/* Dibuja una diapositiva cover/end. A diferencia del Markdown, que usa tamaños
 * fijos en píxeles, estos diseños se escalan con la superficie. */
void render_layout(cairo_t *cr, Slider *s, const Slide *slide, int w, int h);

#endif
