#include "render_layout.h"
#include "image_cache.h"
#include "render_links.h"
#include "render_util.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

#define MAX_BUTTONS 5

typedef struct {
    cairo_t *cr;
    Slider  *s;
    double   w, h;
    double   u;        // unidad: 1/1080 del lado menor
} Canvas;

static void set_rgba(cairo_t *cr, uint32_t c, double a) {
    cairo_set_source_rgba(cr, COLOR_R(c), COLOR_G(c), COLOR_B(c), a);
}

static void rounded_rect(cairo_t *cr, double x, double y, double w, double h, double r) {
    cairo_new_sub_path(cr);
    cairo_arc(cr, x + w - r, y + r, r, -G_PI_2, 0);
    cairo_arc(cr, x + w - r, y + h - r, r, 0, G_PI_2);
    cairo_arc(cr, x + r, y + h - r, r, G_PI_2, G_PI);
    cairo_arc(cr, x + r, y + r, r, G_PI, 3 * G_PI_2);
    cairo_close_path(cr);
}

// Texto centrado de px píxeles de alto de letra; max_w <= 0 = una sola línea
static PangoLayout *text_new(const Canvas *c, const char *family, int bold, double px, double max_w) {
    PangoLayout *l = pango_cairo_create_layout(c->cr);
    PangoFontDescription *fd = pango_font_description_from_string(family);
    if (bold) pango_font_description_set_weight(fd, PANGO_WEIGHT_BOLD);
    pango_font_description_set_absolute_size(fd, px * PANGO_SCALE);
    pango_layout_set_font_description(l, fd);
    pango_font_description_free(fd);
    if (max_w > 0) pango_layout_set_width(l, (int)(max_w * PANGO_SCALE));
    pango_layout_set_wrap(l, PANGO_WRAP_WORD_CHAR);
    pango_layout_set_alignment(l, PANGO_ALIGN_CENTER);
    return l;
}

static void text_size(PangoLayout *l, double *w, double *h) {
    int tw, th;
    pango_layout_get_pixel_size(l, &tw, &th);
    if (w) *w = tw;
    if (h) *h = th;
}

/* Rejilla sutil y tres halos del color de acento */
static void draw_backdrop(const Canvas *c) {
    const Theme *t = c->s->theme;
    static const double orbs[3][4] = {   // x, y, radio (relativos) y opacidad
        {0.10, 0.12, 0.55, 0.22}, {0.92, 0.40, 0.45, 0.14}, {0.30, 1.00, 0.60, 0.16},
    };
    double side = c->w < c->h ? c->w : c->h;
    for (int i = 0; i < 3; i++) {
        double x = orbs[i][0] * c->w, y = orbs[i][1] * c->h, r = orbs[i][2] * side;
        cairo_pattern_t *p = cairo_pattern_create_radial(x, y, 0, x, y, r);
        double R = COLOR_R(t->accent), G = COLOR_G(t->accent), B = COLOR_B(t->accent);
        cairo_pattern_add_color_stop_rgba(p, 0.0, R, G, B, orbs[i][3]);
        cairo_pattern_add_color_stop_rgba(p, 0.5, R, G, B, orbs[i][3] * 0.35);
        cairo_pattern_add_color_stop_rgba(p, 1.0, R, G, B, 0);
        cairo_set_source(c->cr, p);
        cairo_paint(c->cr);
        cairo_pattern_destroy(p);
    }
    double step = 48.0 * c->u;
    set_rgba(c->cr, t->title, 0.06);
    cairo_set_line_width(c->cr, 1.0);
    for (double x = step; x < c->w; x += step) {
        cairo_move_to(c->cr, floor(x) + 0.5, 0);
        cairo_line_to(c->cr, floor(x) + 0.5, c->h);
    }
    for (double y = step; y < c->h; y += step) {
        cairo_move_to(c->cr, 0, floor(y) + 0.5);
        cairo_line_to(c->cr, c->w, floor(y) + 0.5);
    }
    cairo_stroke(c->cr);
}

// Etiqueta con borde, en mayúsculas y con las letras separadas
static void draw_badge(const Canvas *c, const char *text) {
    double px = 24.0 * c->u, tw, th;
    PangoLayout *l = text_new(c, c->s->font_family, 1, px, 0);
    char *up = g_utf8_strup(text, -1);
    pango_layout_set_text(l, up, -1);
    g_free(up);
    PangoAttrList *at = pango_attr_list_new();
    pango_attr_list_insert(at, pango_attr_letter_spacing_new((int)(px * 0.18 * PANGO_SCALE)));
    pango_layout_set_attributes(l, at);
    pango_attr_list_unref(at);
    text_size(l, &tw, &th);
    double bw = tw + 2.4 * px, bh = th + 1.0 * px, x = (c->w - bw) / 2, y = 0.09 * c->h;
    rounded_rect(c->cr, x, y, bw, bh, bh / 2);
    set_rgba(c->cr, c->s->theme->accent, 0.12);
    cairo_fill_preserve(c->cr);
    set_rgba(c->cr, c->s->theme->accent, 0.9);
    cairo_set_line_width(c->cr, 2.0 * c->u);
    cairo_stroke(c->cr);
    cairo_move_to(c->cr, x + (bw - tw) / 2, y + (bh - th) / 2);
    pango_cairo_show_layout(c->cr, l);
    g_object_unref(l);
}

static void draw_handle(const Canvas *c, const char *text) {
    double th;
    PangoLayout *l = text_new(c, "Monospace", 0, 26.0 * c->u, c->w * 0.8);
    pango_layout_set_text(l, text, -1);
    text_size(l, NULL, &th);
    SET_COLOR(c->cr, c->s->theme->num);
    cairo_move_to(c->cr, c->w * 0.1, c->h * 0.93 - th);
    pango_cairo_show_layout(c->cr, l);
    g_object_unref(l);
}

// Círculo de diámetro d con el emoji, o con la imagen recortada
static void draw_icon(const Canvas *c, const char *icon, double y, double d) {
    double cx = c->w / 2, cy = y + d / 2;
    cairo_t *cr = c->cr;
    ImgCache *img = strchr(icon, '.') ? get_image_cache(icon, c->s) : NULL;
    cairo_save(cr);
    cairo_new_sub_path(cr);
    cairo_arc(cr, cx, cy, d / 2, 0, 2 * G_PI);
    set_rgba(cr, c->s->theme->accent, 0.15);
    if (img) {
        cairo_surface_t *sfc = image_frame(img, 0);
        double iw = cairo_image_surface_get_width(sfc), ih = cairo_image_surface_get_height(sfc);
        double k = d / (iw < ih ? iw : ih);
        cairo_fill_preserve(cr);
        cairo_clip(cr);
        cairo_translate(cr, cx - iw * k / 2, cy - ih * k / 2);
        cairo_scale(cr, k, k);
        cairo_set_source_surface(cr, sfc, 0, 0);
        cairo_paint(cr);
    } else {
        double tw, th;
        cairo_fill(cr);
        PangoLayout *l = text_new(c, c->s->font_family, 1, d * 0.5, 0);
        pango_layout_set_text(l, strchr(icon, '.') ? "?" : icon, -1);
        text_size(l, &tw, &th);
        SET_COLOR(cr, c->s->theme->accent);
        cairo_move_to(cr, cx - tw / 2, cy - th / 2);
        pango_cairo_show_layout(cr, l);
        g_object_unref(l);
    }
    cairo_restore(cr);
    set_rgba(cr, c->s->theme->accent, 0.8);
    cairo_set_line_width(cr, 3.0 * c->u);
    cairo_new_sub_path(cr);
    cairo_arc(cr, cx, cy, d / 2, 0, 2 * G_PI);
    cairo_stroke(cr);
}

// Fila de botones centrada; devuelve su alto. Con draw=0 solo mide.
static double buttons_row(const Canvas *c, const char *list, double y, int draw) {
    char buf[MAX_LINE_LEN];
    snprintf(buf, sizeof(buf), "%s", list);
    PangoLayout *l[MAX_BUTTONS];
    double w[MAX_BUTTONS], th = 0, px = 28.0 * c->u, gap = 20.0 * c->u, total = 0;
    int n = 0;
    for (char *p = buf, *next; p && n < MAX_BUTTONS; p = next) {
        next = strchr(p, ',');
        if (next) *next++ = '\0';
        p = g_strstrip(p);
        if (!*p) continue;
        l[n] = text_new(c, c->s->font_family, 1, px, 0);
        pango_layout_set_text(l[n], p, -1);
        double t;
        text_size(l[n], &w[n], &t);
        if (t > th) th = t;
        total += w[n] + 2.4 * px + (n ? gap : 0);
        n++;
    }
    double bh = th + 1.2 * px, x = (c->w - total) / 2;
    for (int i = 0; i < n; i++) {
        double bw = w[i] + 2.4 * px;
        if (draw) {
            rounded_rect(c->cr, x, y, bw, bh, 14.0 * c->u);
            set_rgba(c->cr, c->s->theme->accent, 0.15);
            cairo_fill_preserve(c->cr);
            set_rgba(c->cr, c->s->theme->accent, 0.7);
            cairo_set_line_width(c->cr, 2.0 * c->u);
            cairo_stroke(c->cr);
            SET_COLOR(c->cr, c->s->theme->title);
            cairo_move_to(c->cr, x + 1.2 * px, y + (bh - th) / 2);
            pango_cairo_show_layout(c->cr, l[i]);
        }
        x += bw + gap;
        g_object_unref(l[i]);
    }
    return n ? bh : 0;
}

static int has_background(const Slider *s, const Slide *sl) {
    if (s->background[0]) return 1;
    for (int i = 0; i < sl->nlines; i++)
        if (sl->lines[i].img_cfg && sl->lines[i].img_cfg->fit == IMG_FIT_BACKGROUND) return 1;
    return 0;
}

static const char *first_text(const Slide *sl, LineType ty) {
    for (int i = 0; i < sl->nlines; i++)
        if (sl->lines[i].type == ty) return sl->lines[i].text;
    return "";
}

void render_layout(cairo_t *cr, Slider *s, const Slide *slide, int w, int h) {
    const LayoutFields *f = &slide->fields;
    int end = slide->layout == LAYOUT_END;
    Canvas c = { cr, s, w, h, (w < h ? w : h) / 1080.0 };
    if (!has_background(s, slide)) draw_backdrop(&c);
    if (f->category && *f->category) draw_badge(&c, f->category);
    if (f->handle && *f->handle) draw_handle(&c, f->handle);

    // En el cierre, "Gracias / por leer" son dos líneas
    char title[MAX_LINE_LEN];
    snprintf(title, sizeof(title), "%s", first_text(slide, LINE_TITLE));
    char *cut = end ? strstr(title, " / ") : NULL;
    if (cut) memmove(cut + 1, cut + 3, strlen(cut + 3) + 1);
    if (cut) *cut = '\n';
    const char *sub = first_text(slide, LINE_SUBTITLE);
    const char *desc = f->desc ? f->desc : "";
    const char *icon = !end && f->icon && *f->icon ? f->icon : NULL;
    const char *btn = end && f->buttons ? f->buttons : "";

    // Bloque central: si no cabe entre la etiqueta y el pie, se reduce la letra
    double top = 0.19 * h, avail = 0.68 * h, text_w = 0.84 * w;
    for (double k = s->font_scale;; k *= 0.9) {
        double u = c.u * k, gap = 28.0 * u, total = 0, th = 0, sh = 0, dh = 0;
        PangoLayout *lt = text_new(&c, s->font_family, 1, (end ? 128.0 : 92.0) * u, text_w);
        PangoLayout *ls = text_new(&c, s->font_family, 0, 42.0 * u, text_w);
        PangoLayout *ld = text_new(&c, s->font_family, 0, 34.0 * u, text_w * 0.8);
        layout_set_md(lt, title);
        layout_set_md(ls, sub);
        layout_set_md(ld, desc);
        double icon_d = icon ? 180.0 * c.u : 0;
        double bh = *btn ? buttons_row(&c, btn, 0, 0) : 0;
        if (icon) total += icon_d + gap;
        if (*title) { text_size(lt, NULL, &th); total += th; }
        if (*sub) { text_size(ls, NULL, &sh); total += sh + gap; }
        if (*desc) { text_size(ld, NULL, &dh); total += dh + gap; }
        if (bh > 0) total += bh + 1.6 * gap;

        int done = total <= avail || k < 0.2;
        if (done) {
            double y = top + (avail - total) / 2;
            if (y < top) y = top;
            if (icon) { draw_icon(&c, icon, y, icon_d); y += icon_d + gap; }
            SET_COLOR(cr, s->theme->title);
            cairo_move_to(cr, (w - text_w) / 2, y);
            pango_cairo_show_layout(cr, lt);
            y += th;
            if (*sub) {
                y += gap;
                SET_COLOR(cr, s->theme->sub);
                cairo_move_to(cr, (w - text_w) / 2, y);
                pango_cairo_show_layout(cr, ls);
                y += sh;
            }
            if (*desc) {
                y += gap;
                SET_COLOR(cr, s->theme->body);
                cairo_move_to(cr, (w - text_w * 0.8) / 2, y);
                pango_cairo_show_layout(cr, ld);
                y += dh;
            }
            if (bh > 0) buttons_row(&c, btn, y + 1.6 * gap, 1);
        }
        g_object_unref(lt);
        g_object_unref(ls);
        g_object_unref(ld);
        if (done) break;
    }
}
