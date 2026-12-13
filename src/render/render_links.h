#ifndef RENDER_LINKS_H
#define RENDER_LINKS_H

#include <pango/pangocairo.h>
#include <stdint.h>

/* Texto Markdown con enlaces [texto](url): estilo, zonas clicables y enlaces
 * en el PDF. Solo son clicables http://, https:// y mailto:. */

/* Color de los enlaces (lo fija slider_render según el tema) */
void links_set_color(uint32_t color);

/* Aplica el markup y el estilo de los enlaces de `text` a un layout */
void layout_set_md(PangoLayout *lay, const char *text);
/* Dibuja en (x, y) un layout preparado con layout_set_md(lay, text) */
void layout_show_md(cairo_t *cr, PangoLayout *lay, const char *text, double x, double y);

/* Zonas clicables del último fotograma. El backend activa el registro solo
 * mientras dibuja la diapositiva actual (no en miniaturas). */
void        links_clear(void);
void        links_record(int on);
/* URL bajo (x, y), en coordenadas de la ventana, o NULL */
const char *links_hit(double x, double y);

#endif
