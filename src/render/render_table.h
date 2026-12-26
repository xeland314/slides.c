#ifndef RENDER_TABLE_H
#define RENDER_TABLE_H

#include <cairo/cairo.h>
#include <pango/pangocairo.h>
#include "../core/internal.h"
#include "../../slider.h"

// Dibuja solo las primeras `shown` líneas, con los anchos de la tabla completa
double render_table(cairo_t *cr, PangoLayout *lay_body,
                    Slider *s, SlideLine *lines, int start, int count, int shown,
                    double x, double y, double max_w);

#endif
