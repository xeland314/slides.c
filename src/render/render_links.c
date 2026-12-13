#include "render_links.h"
#include "render_util.h"
#include <cairo/cairo-pdf.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

#define MAX_LINE_LINKS 32   /* enlaces por línea */
#define MAX_HITS       128  /* rectángulos clicables por diapositiva */
#define URL_LEN        2048

typedef struct {
    double x0, y0, x1, y1;
    char   url[URL_LEN];
} LinkHit;

static LinkHit  hits[MAX_HITS];
static int      n_hits = 0;
static int      recording = 0;
static uint32_t link_color = 0xffffff;

void links_set_color(uint32_t color) { link_color = color; }
void links_clear(void) { n_hits = 0; }
void links_record(int on) { recording = on; }

const char *links_hit(double x, double y) {
    for (int i = 0; i < n_hits; i++)
        if (x >= hits[i].x0 && x < hits[i].x1 && y >= hits[i].y0 && y < hits[i].y1)
            return hits[i].url;
    return NULL;
}

/* Copia la URL codificando (%XX) todo lo que no sea ASCII seguro. Devuelve 0 si
 * el esquema no es web/correo o no cabe. */
static int clean_url(const char *url, int len, char *out, size_t size) {
    if (strncasecmp(url, "http://", 7) != 0 && strncasecmp(url, "https://", 8) != 0 &&
        strncasecmp(url, "mailto:", 7) != 0)
        return 0;
    size_t w = 0;
    for (int i = 0; i < len; i++) {
        unsigned char c = (unsigned char)url[i];
        if (w + 4 > size) return 0;
        if (c > 0x20 && c < 0x7f && !strchr("\"'<>\\^`{|}", c)) out[w++] = (char)c;
        else w += (size_t)snprintf(out + w, size - w, "%%%02X", c);
    }
    out[w] = '\0';
    return 1;
}

void layout_set_md(PangoLayout *lay, const char *text) {
    static char markup[MAX_LINE_LEN * 4];
    MdLink links[MAX_LINE_LINKS];
    int n = md_to_markup_links(text, markup, sizeof(markup), links, MAX_LINE_LINKS);
    pango_layout_set_markup(lay, markup, -1);
    if (n == 0) return;

    PangoAttrList *old = pango_layout_get_attributes(lay);
    PangoAttrList *attrs = old ? pango_attr_list_copy(old) : pango_attr_list_new();
    for (int i = 0; i < n; i++) {
        PangoAttribute *a[2] = {
            pango_attr_underline_new(PANGO_UNDERLINE_SINGLE),
            pango_attr_foreground_new((guint16)(((link_color >> 16) & 0xff) * 257),
                                      (guint16)(((link_color >> 8) & 0xff) * 257),
                                      (guint16)((link_color & 0xff) * 257)),
        };
        for (int k = 0; k < 2; k++) {
            a[k]->start_index = (guint)links[i].start;
            a[k]->end_index = (guint)links[i].end;
            pango_attr_list_insert(attrs, a[k]);
        }
    }
    pango_layout_set_attributes(lay, attrs);
    pango_attr_list_unref(attrs);
}

static void add_rect(cairo_t *cr, const char *url, double x, double y, double w, double h) {
    if (cairo_surface_get_type(cairo_get_target(cr)) == CAIRO_SURFACE_TYPE_PDF) {
        char attr[URL_LEN + 160], num[4][G_ASCII_DTOSTR_BUF_SIZE];
        double v[4] = {x, y, w, h};
        /* punto decimal siempre, sea cual sea el locale */
        for (int i = 0; i < 4; i++) g_ascii_formatd(num[i], sizeof(num[i]), "%.2f", v[i]);
        snprintf(attr, sizeof(attr), "uri='%s' rect=[%s %s %s %s]", url, num[0],
                 num[1], num[2], num[3]);
        cairo_tag_begin(cr, CAIRO_TAG_LINK, attr);
        cairo_tag_end(cr, CAIRO_TAG_LINK);
    }
    if (recording && n_hits < MAX_HITS) {
        LinkHit *k = &hits[n_hits++];
        k->x0 = x; k->y0 = y;
        k->x1 = x + w; k->y1 = y + h;
        cairo_user_to_device(cr, &k->x0, &k->y0);   /* zoom y barra de pestañas */
        cairo_user_to_device(cr, &k->x1, &k->y1);
        snprintf(k->url, sizeof(k->url), "%s", url);
    }
}

void layout_show_md(cairo_t *cr, PangoLayout *lay, const char *text, double x, double y) {
    cairo_move_to(cr, x, y);
    pango_cairo_show_layout(cr, lay);

    static char markup[MAX_LINE_LEN * 4];
    MdLink links[MAX_LINE_LINKS];
    int n = strchr(text, '[')
        ? md_to_markup_links(text, markup, sizeof(markup), links, MAX_LINE_LINKS) : 0;
    for (int i = 0; i < n; i++) {
        char url[URL_LEN];
        if (!clean_url(links[i].url, links[i].url_len, url, sizeof(url))) continue;
        /* Un enlace puede ocupar varias líneas */
        PangoLayoutIter *it = pango_layout_get_iter(lay);
        do {
            PangoLayoutLine *ln = pango_layout_iter_get_line_readonly(it);
            int a = links[i].start, b = links[i].end;
            if (a < ln->start_index) a = ln->start_index;
            if (b > ln->start_index + ln->length) b = ln->start_index + ln->length;
            if (a >= b) continue;
            PangoRectangle lr;
            pango_layout_iter_get_line_extents(it, NULL, &lr);
            int *ranges, nr;
            pango_layout_line_get_x_ranges(ln, a, b, &ranges, &nr);
            for (int r = 0; r < nr; r++)
                add_rect(cr, url, x + (double)ranges[2 * r] / PANGO_SCALE,
                         y + (double)lr.y / PANGO_SCALE,
                         (double)(ranges[2 * r + 1] - ranges[2 * r]) / PANGO_SCALE,
                         (double)lr.height / PANGO_SCALE);
            g_free(ranges);
        } while (pango_layout_iter_next_line(it));
        pango_layout_iter_free(it);
    }
}
