#include "filegrid.h"
#include "filepicker.h"
#include "../core/internal.h"
#include <pango/pangocairo.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define HEADER_H 34.0
#define LABEL_H  24.0
#define PAD      8.0

/* ---------- datos ---------- */

void fg_init(FileGrid *g, const char *dir, const char *select_name) {
    memset(g, 0, sizeof(*g));
    /* El selector ya sabe listar y ordenar los .md de una carpeta */
    FilePicker fp;
    fp_init(&fp, dir);
    snprintf(g->dir, sizeof(g->dir), "%s", fp.dir);
    g->entries = calloc(fp.n_entries > 0 ? fp.n_entries : 1, sizeof(FGEntry));
    for (int i = 0; g->entries && i < fp.n_entries; i++) {
        if (fp.entries[i].is_dir) continue;
        g->entries[g->n++].name = strdup(fp.entries[i].name);
    }
    fp_free(&fp);
    for (int i = 0; select_name && i < g->n; i++)
        if (strcmp(g->entries[i].name, select_name) == 0) {
            fg_select(g, i);
            break;
        }
}

static void drop_thumbs(FileGrid *g) {
    for (int i = 0; i < g->n; i++) {
        if (g->entries[i].thumb) cairo_surface_destroy(g->entries[i].thumb);
        g->entries[i].thumb = NULL;
        g->entries[i].tried = 0;
    }
}

void fg_free(FileGrid *g) {
    drop_thumbs(g);
    for (int i = 0; i < g->n; i++) free(g->entries[i].name);
    free(g->entries);
    g->entries = NULL;
    g->n = 0;
}

void fg_set_status(FileGrid *g, const char *msg) {
    snprintf(g->status, sizeof(g->status), "%s", msg ? msg : "");
}

static int entry_path(const FileGrid *g, int i, char *out, size_t n) {
    const char *sep = strcmp(g->dir, "/") == 0 ? "" : "/";
    return snprintf(out, n, "%s%s%s", g->dir, sep, g->entries[i].name) < (int)n;
}

int fg_selected_path(const FileGrid *g, char *out, size_t n) {
    return g->n > 0 && entry_path(g, g->sel, out, n);
}

/* ---------- navegación ---------- */

void fg_select(FileGrid *g, int i) {
    if (i >= g->n) i = g->n - 1;
    if (i < 0) i = 0;
    g->sel = i;
    int row = i / FILEGRID_COLS;
    if (row < g->scroll) g->scroll = row;
    if (row >= g->scroll + FILEGRID_ROWS) g->scroll = row - FILEGRID_ROWS + 1;
}

int fg_move(FileGrid *g, int dx, int dy) {
    int old = g->sel;
    int sel = old + dx + dy * FILEGRID_COLS;
    if (dy != 0 && sel < 0) return 0;
    if (dy != 0 && sel >= g->n) {
        /* bajar hacia una última fila incompleta: ir al último archivo */
        if (g->n == 0 || (g->n - 1) / FILEGRID_COLS == old / FILEGRID_COLS) return 0;
    }
    fg_select(g, sel);
    return g->sel != old;
}

/* ---------- geometría ---------- */

static void geometry(int w, int h, double *cw, double *ch, double *scl) {
    *cw = (double)w / FILEGRID_COLS;
    *ch = (h - HEADER_H) / FILEGRID_ROWS;
    double th = *ch - LABEL_H - 2 * PAD;
    if (th < 10) th = 10;
    double sx = (*cw - 2 * PAD) / w, sy = th / h;
    *scl = sx < sy ? sx : sy;
}

int fg_hit(const FileGrid *g, int w, int h, int x, int y) {
    double cw, ch, scl;
    geometry(w, h, &cw, &ch, &scl);
    if (y < HEADER_H || y >= h || x < 0 || x >= w) return -1;
    int col = (int)(x / cw), row = (int)((y - HEADER_H) / ch);
    if (col >= FILEGRID_COLS || row >= FILEGRID_ROWS) return -1;
    int i = (g->scroll + row) * FILEGRID_COLS + col;
    return i < g->n ? i : -1;
}

/* ---------- miniaturas ---------- */

static void load_thumb(FileGrid *g, int i, int w, int h,
                       void (*configure)(Slider *)) {
    FGEntry *e = &g->entries[i];
    char path[PATH_MAX];
    e->tried = 1;
    if (!entry_path(g, i, path, sizeof(path))) return;
    Slider *s = slider_load(path);
    if (!s) return;
    if (configure) configure(s);
    e->n_slides = slider_get_count(s);
    if (e->n_slides > 0) {
        double cw, ch, scl;
        geometry(w, h, &cw, &ch, &scl);
        int tw = (int)(w * scl), th = (int)(h * scl);
        cairo_surface_t *sf = cairo_image_surface_create(
            CAIRO_FORMAT_RGB24, tw > 0 ? tw : 1, th > 0 ? th : 1);
        cairo_t *cr = cairo_create(sf);
        const Theme *t = s->theme;
        cairo_set_source_rgb(cr, COLOR_R(t->bg), COLOR_G(t->bg), COLOR_B(t->bg));
        cairo_paint(cr);
        cairo_scale(cr, scl, scl);
        slider_render(s, 0, cr, w, h, 0.0);
        cairo_destroy(cr);
        e->thumb = sf;
    }
    slider_free(s);
}

int fg_load_next(FileGrid *g, int w, int h, void (*configure)(Slider *)) {
    if (w != g->thumb_w || h != g->thumb_h) {   /* cambió el tamaño */
        drop_thumbs(g);
        g->thumb_w = w;
        g->thumb_h = h;
    }
    int first = g->scroll * FILEGRID_COLS;
    int last = first + FILEGRID_ROWS * FILEGRID_COLS;
    for (int i = first; i < last && i < g->n; i++)
        if (!g->entries[i].tried) {
            load_thumb(g, i, w, h, configure);
            return 1;
        }
    return 0;
}

/* ---------- dibujo ---------- */

static void label(cairo_t *cr, const char *font, const char *txt, double x,
                  double y, double max_w, double box_h, PangoAlignment align,
                  double r, double g, double b) {
    PangoLayout *l = pango_cairo_create_layout(cr);
    PangoFontDescription *fd = pango_font_description_from_string(font);
    pango_layout_set_font_description(l, fd);
    pango_layout_set_text(l, txt, -1);
    pango_layout_set_width(l, (int)(max_w * PANGO_SCALE));
    pango_layout_set_ellipsize(l, PANGO_ELLIPSIZE_MIDDLE);
    pango_layout_set_alignment(l, align);
    int tw, th;
    pango_layout_get_pixel_size(l, &tw, &th);
    cairo_set_source_rgb(cr, r, g, b);
    cairo_move_to(cr, x, y + (box_h - th) / 2.0);
    pango_cairo_show_layout(cr, l);
    pango_font_description_free(fd);
    g_object_unref(l);
}

void fg_render(const FileGrid *g, cairo_t *cr, int w, int h,
               int (*is_open)(const char *path, void *ctx), void *ctx) {
    double cw, ch, scl;
    geometry(w, h, &cw, &ch, &scl);

    cairo_set_source_rgb(cr, 0.08, 0.08, 0.1);
    cairo_paint(cr);

    /* Cabecera: carpeta (o error) a la izquierda, ayuda a la derecha */
    if (g->status[0])
        label(cr, "Sans Bold 12", g->status, 12, 0, w * 0.5 - 24, HEADER_H,
              PANGO_ALIGN_LEFT, 1.0, 0.45, 0.45);
    else {
        char head[PATH_MAX + 64];
        snprintf(head, sizeof(head), "%s  (%d)", g->dir, g->n);
        label(cr, "Sans Bold 12", head, 12, 0, w * 0.5 - 24, HEADER_H,
              PANGO_ALIGN_LEFT, 0.6, 0.6, 0.65);
    }
    label(cr, "Sans 10", "flechas mover · Enter/clic abrir · Ctrl+O otra carpeta · Esc cerrar",
          w * 0.5, 0, w * 0.5 - 12, HEADER_H, PANGO_ALIGN_RIGHT, 0.5, 0.53, 0.65);

    if (g->n == 0)
        label(cr, "Sans Italic 14", "(sin archivos .md en esta carpeta)", 0,
              HEADER_H, w, h - HEADER_H, PANGO_ALIGN_CENTER, 0.45, 0.47, 0.57);

    int first = g->scroll * FILEGRID_COLS;
    int last = first + FILEGRID_ROWS * FILEGRID_COLS;
    for (int i = first; i < last && i < g->n; i++) {
        const FGEntry *e = &g->entries[i];
        int col = (i - first) % FILEGRID_COLS, row = (i - first) / FILEGRID_COLS;
        double tw = w * scl, th = h * scl;
        double cx = col * cw;
        double ox = (int)(cx + (cw - tw) / 2.0);
        double oy = (int)(HEADER_H + row * ch + PAD);

        if (e->thumb) {
            cairo_set_source_surface(cr, e->thumb, ox, oy);
            cairo_paint(cr);
        } else {
            cairo_set_source_rgb(cr, 0.12, 0.13, 0.18);
            cairo_rectangle(cr, ox, oy, tw, th);
            cairo_fill(cr);
            label(cr, "Sans Italic 11", e->tried ? "(vacío o ilegible)" : "…", ox,
                  oy, tw, th, PANGO_ALIGN_CENTER, 0.45, 0.47, 0.57);
        }

        int is_sel = (i == g->sel);
        cairo_rectangle(cr, ox - 2, oy - 2, tw + 4, th + 4);
        if (is_sel) {
            cairo_set_source_rgb(cr, 1, 0.84, 0);
            cairo_set_line_width(cr, 3);
        } else {
            cairo_set_source_rgb(cr, 0.3, 0.3, 0.35);
            cairo_set_line_width(cr, 1);
        }
        cairo_stroke(cr);

        char path[PATH_MAX], name[400];
        int opened = is_open && entry_path(g, i, path, sizeof(path)) && is_open(path, ctx);
        int len = snprintf(name, sizeof(name), "%s", e->name);
        if (e->n_slides > 0)
            len += snprintf(name + len, sizeof(name) - len, "  (%d)", e->n_slides);
        if (opened)
            snprintf(name + len, sizeof(name) - len, "  \xE2\x97\x8F"); /* ● */
        double c = is_sel ? 0.95 : 0.62;
        label(cr, is_sel ? "Sans Bold 10" : "Sans 10", name, cx + PAD, oy + th + 2,
              cw - 2 * PAD, LABEL_H, PANGO_ALIGN_CENTER, c, c, c + 0.03);
    }

    /* barra de desplazamiento */
    int rows = (g->n + FILEGRID_COLS - 1) / FILEGRID_COLS;
    if (rows > FILEGRID_ROWS) {
        double area = h - HEADER_H;
        cairo_set_source_rgb(cr, 0.3, 0.32, 0.4);
        cairo_rectangle(cr, w - 5, HEADER_H + area * g->scroll / rows, 4,
                        area * FILEGRID_ROWS / rows);
        cairo_fill(cr);
    }
}
