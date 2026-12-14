#include "render_util.h"
#include "render_links.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

PangoLayout *make_layout(cairo_t *cr, const char *font_desc_str, double max_width_px) {
    PangoLayout *l = pango_cairo_create_layout(cr);
    PangoFontDescription *fd = pango_font_description_from_string(font_desc_str);
    pango_layout_set_font_description(l, fd);
    pango_font_description_free(fd);
    if (max_width_px > 0)
        pango_layout_set_width(l, (int)(max_width_px * PANGO_SCALE));
    pango_layout_set_wrap(l, PANGO_WRAP_WORD_CHAR);
    return l;
}

void set_color(cairo_t *cr, double r, double g, double b) {
    cairo_set_source_rgb(cr, r, g, b);
}

/* Reconoce [texto](url) o [texto](url "título") en p. Devuelve el ']' que cierra
 * el texto y deja en *after lo que sigue al ')', o NULL si no es un enlace. */
static const char *parse_link(const char *p, MdLink *l, const char **after) {
    int depth = 0;
    const char *close = p;
    for (; *close; close++) {
        if (*close == '[') depth++;
        else if (*close == ']' && --depth == 0) break;
    }
    if (!*close || close == p + 1 || close[1] != '(') return NULL;

    const char *u = close + 2, *e = u;
    while (*u == ' ') u++;
    depth = 0;
    for (e = u; *e && *e != ' '; e++) {      /* admite paréntesis equilibrados */
        if (*e == '(') depth++;
        else if (*e == ')' && depth-- == 0) break;
    }
    if (e == u) return NULL;
    const char *q = e;
    while (*q == ' ') q++;
    if (*q == '"') {
        q = strchr(q + 1, '"');
        if (!q) return NULL;
        q++;
        while (*q == ' ') q++;
    }
    if (*q != ')') return NULL;
    l->url = u;
    l->url_len = (int)(e - u);
    *after = q + 1;
    return close;
}

void md_to_markup(const char *in, char *out, size_t out_size) {
    md_to_markup_links(in, out, out_size, NULL, 0);
}

int md_to_markup_links(const char *in, char *out, size_t out_size, MdLink *links, int max) {
    size_t wi = 0;
    int vis = 0;                        /* bytes de texto visible escritos */
    int n_links = 0;
    MdLink cur = {0};
    const char *link_close = NULL;      /* ']' del enlace abierto */
    const char *link_after = NULL;
    const char *p = in;
    int bold = 0;
    int italic = 0;
    int code = 0;

#define WRITE(s) do { \
    size_t _l = strlen(s); \
    if (wi + _l < out_size - 1) { memcpy(out + wi, s, _l); wi += _l; } \
} while(0)

    while (*p) {
        if (link_close && p == link_close) {
            cur.end = vis;
            if (n_links < max && cur.end > cur.start) links[n_links++] = cur;
            p = link_after;
            link_close = NULL;
            continue;
        }
        /* Las imágenes en línea ![alt](ruta) se dejan como están */
        if (*p == '[' && !code && !link_close && (p == in || p[-1] != '!')) {
            link_close = parse_link(p, &cur, &link_after);
            if (link_close) { cur.start = vis; p++; continue; }
        }

        if (*p == '&') { WRITE("&amp;"); vis++; p++; continue; }
        if (*p == '<') { WRITE("&lt;"); vis++; p++; continue; }
        if (*p == '>') { WRITE("&gt;"); vis++; p++; continue; }

        if (*p == '`') {
            if (!code) { WRITE("<tt>"); code = 1; }
            else { WRITE("</tt>"); code = 0; }
            p++; continue;
        }

        if (code) {
            if (wi < out_size - 1) { out[wi++] = *p; vis++; }
            p++; continue;
        }

        if (strncmp(p, "***", 3) == 0 || strncmp(p, "___", 3) == 0) {
            if (!bold && !italic) { WRITE("<b><i>"); bold = 1; italic = 1; }
            else if (bold && italic) { WRITE("</i></b>"); bold = 0; italic = 0; }
            p += 3; continue;
        }
        if (strncmp(p, "**", 2) == 0 || strncmp(p, "__", 2) == 0) {
            if (!bold) { WRITE("<b>"); bold = 1; }
            else { WRITE("</b>"); bold = 0; }
            p += 2; continue;
        }
        if (*p == '*' || *p == '_') {
            if (!italic) { WRITE("<i>"); italic = 1; }
            else { WRITE("</i>"); italic = 0; }
            p++; continue;
        }

        if (wi < out_size - 1) { out[wi++] = *p; vis++; }
        p++;
    }
    if (italic) WRITE("</i>");
    if (bold) WRITE("</b>");

    out[wi] = '\0';
#undef WRITE
    return n_links;
}

double render_pango(cairo_t *cr, PangoLayout *lay, const char *text, double x, double y) {
    layout_set_md(lay, text);
    int tw, th;
    pango_layout_get_pixel_size(lay, &tw, &th);
    layout_show_md(cr, lay, text, x, y);
    return (double)th;
}
