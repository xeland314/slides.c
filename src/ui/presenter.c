#include "presenter.h"
#include "../core/internal.h"
#include "../render/render_util.h"
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define HEADER_H 64.0
#define FOOTER_H 30.0
#define PAD      20.0

static uint32_t fnv(uint32_t h, const void *data, size_t n) {
    const unsigned char *p = data;
    while (n--) h = (h ^ *p++) * 16777619u;
    return h;
}

unsigned presenter_rev(const Slider *s, int w, int h) {
    uint32_t r = 2166136261u;
    r = fnv(r, s->filepath, strlen(s->filepath));
    r = fnv(r, &s->last_mtime, sizeof(s->last_mtime));
    /* Los colores van seguidos detrás del nombre */
    r = fnv(r, &s->theme->bg, sizeof(Theme) - offsetof(Theme, bg));
    r = fnv(r, s->font_family, strlen(s->font_family));
    r = fnv(r, &s->font_scale, sizeof(s->font_scale));
    r = fnv(r, &s->hide_num, sizeof(s->hide_num));
    r = fnv(r, &w, sizeof(w));
    r = fnv(r, &h, sizeof(h));
    r &= 0x7fffffff;
    return r ? r : 1;
}

static PangoLayout *text(cairo_t *cr, const char *font, const char *str, double w) {
    PangoLayout *l = make_layout(cr, font, w);
    pango_layout_set_text(l, str, -1);
    return l;
}

/* align: 0 izquierda, 1 centro, 2 derecha, respecto a x */
static void label(cairo_t *cr, const char *font, const char *str, double x, double y, int align) {
    PangoLayout *l = text(cr, font, str, 0);
    int tw, th;
    pango_layout_get_pixel_size(l, &tw, &th);
    cairo_move_to(cr, x - tw * align / 2.0, y);
    pango_cairo_show_layout(cr, l);
    g_object_unref(l);
}

/* Miniatura con su rótulo, centrada en la zona. idx fuera de rango = "Fin";
 * step < 0 = diapositiva completa */
static void thumb(cairo_t *cr, Slider *s, int idx, int step, const char *name, double x, double y,
                  double w, double h, int view_w, int view_h, int active) {
    set_color(cr, 0.55, 0.55, 0.60);
    label(cr, "Sans Bold 10", name, x, y, 0);
    y += 22;
    h -= 22;
    if (w < 10 || h < 10) return;
    double k = w / view_w < h / view_h ? w / view_w : h / view_h;
    double tw = view_w * k, th = view_h * k;
    if (idx < slider_get_count(s)) {
        cairo_save(cr);
        cairo_translate(cr, x, y);
        cairo_scale(cr, k, k);
        cairo_rectangle(cr, 0, 0, view_w, view_h);
        cairo_clip(cr);
        slider_render_step(s, idx, step, cr, view_w, view_h);
        cairo_restore(cr);
    } else {
        set_color(cr, 0.10, 0.10, 0.13);
        cairo_rectangle(cr, x, y, tw, th);
        cairo_fill(cr);
        set_color(cr, 0.55, 0.55, 0.60);
        label(cr, "Sans 14", "Fin de la presentación", x + tw / 2, y + th / 2 - 12, 1);
    }
    cairo_rectangle(cr, x, y, tw, th);
    if (active) set_color(cr, 1.0, 0.84, 0.0);
    else set_color(cr, 0.30, 0.30, 0.35);
    cairo_set_line_width(cr, active ? 3 : 1);
    cairo_stroke(cr);
}

/* Notas con la letra más grande que quepa; si ni la menor cabe, se recortan */
static void notes(cairo_t *cr, const char *str, double x, double y, double w, double h) {
    set_color(cr, 0.55, 0.55, 0.60);
    label(cr, "Sans Bold 10", "NOTAS", x, y, 0);
    y += 22;
    h -= 22;
    if (w < 10 || h < 10) return;
    while (str && (*str == '\n' || *str == '\r')) str++;   // el comentario empieza en su propia línea
    int empty = !str || !*str;
    if (empty) str = "Sin notas en esta diapositiva";
    for (int pt = empty ? 14 : 24;; pt -= 2) {
        char font[32];
        snprintf(font, sizeof(font), "Sans %d", pt);
        PangoLayout *l = text(cr, font, str, w);
        pango_layout_set_spacing(l, 4 * PANGO_SCALE);
        if (pt <= 12) {
            pango_layout_set_height(l, (int)(h * PANGO_SCALE));
            pango_layout_set_ellipsize(l, PANGO_ELLIPSIZE_END);
        }
        int th;
        pango_layout_get_pixel_size(l, NULL, &th);
        if (th <= h || pt <= 12) {
            if (empty) set_color(cr, 0.45, 0.45, 0.50);
            else set_color(cr, 0.93, 0.93, 0.95);
            cairo_move_to(cr, x, y);
            pango_cairo_show_layout(cr, l);
            g_object_unref(l);
            return;
        }
        g_object_unref(l);
    }
}

static void render_body(cairo_t *cr, int w, int h, Slider *s, int current, int view_w, int view_h) {
    set_color(cr, 0.06, 0.06, 0.08);
    cairo_paint(cr);
    if (!s) {
        set_color(cr, 0.55, 0.55, 0.60);
        label(cr, "Sans 16", "No hay ninguna presentación abierta", w / 2.0, h / 2.0 - 12, 1);
        return;
    }
    double top = HEADER_H + PAD, area_h = h - top - FOOTER_H - PAD;
    double left_w = (w - 3 * PAD) * 0.45;
    double cur_h = (area_h - PAD) * 0.58, next_h = area_h - PAD - cur_h;
    int step = slider_step(s, current), more = step < slider_steps(s, current);
    thumb(cr, s, current, step, "AHORA", PAD, top, left_w, cur_h, view_w, view_h, 1);
    // Lo que saldrá al avanzar: otra parte de esta o la diapositiva siguiente
    thumb(cr, s, more ? current : current + 1, more ? step + 1 : -1, "SIGUIENTE", PAD, top + cur_h + PAD, left_w, next_h, view_w, view_h, 0);
    double nx = 2 * PAD + left_w;
    notes(cr, current < s->n_slides ? s->slides[current].notes : NULL, nx, top, w - nx - PAD, area_h);
    set_color(cr, 0.40, 0.40, 0.45);
    label(cr, "Sans 9", "← →  pasar      R  reiniciar el tiempo      P o Esc  cerrar esta ventana",
          w / 2.0, h - FOOTER_H + 4, 1);
}

void presenter_render(PresenterView *v, cairo_t *cr, int w, int h, Slider *s, int current,
                      int view_w, int view_h, double elapsed_ms, const char *clock) {
    unsigned rev = s ? presenter_rev(s, view_w, view_h) : 0;
    int step = slider_step(s, current), steps = slider_steps(s, current);
    if (!v->body || v->rev != rev || v->current != current || v->step != step || v->w != w || v->h != h) {
        presenter_free(v);
        v->body = cairo_surface_create_similar(cairo_get_target(cr), CAIRO_CONTENT_COLOR, w, h);
        cairo_t *c = cairo_create(v->body);
        render_body(c, w, h, s, current, view_w, view_h);
        cairo_destroy(c);
        v->rev = rev;
        v->current = current;
        v->step = step;
        v->w = w;
        v->h = h;
    }
    cairo_push_group(cr);   /* sin parpadeo entre el fondo y la cabecera */
    cairo_set_source_surface(cr, v->body, 0, 0);
    cairo_paint(cr);

    set_color(cr, 0.10, 0.10, 0.13);
    cairo_rectangle(cr, 0, 0, w, HEADER_H);
    cairo_fill(cr);
    long sec = (long)(elapsed_ms / 1000.0);
    char buf[64];
    if (sec >= 3600) snprintf(buf, sizeof(buf), "%ld:%02ld:%02ld", sec / 3600, sec / 60 % 60, sec % 60);
    else snprintf(buf, sizeof(buf), "%02ld:%02ld", sec / 60, sec % 60);
    set_color(cr, 1.0, 0.84, 0.0);
    label(cr, "Sans Bold 26", buf, PAD, 10, 0);
    set_color(cr, 0.93, 0.93, 0.95);
    if (s) {
        snprintf(buf, sizeof(buf), "%d / %d", current + 1, slider_get_count(s));
        label(cr, "Sans Bold 20", buf, w / 2.0, steps ? 6 : 15, 1);
        if (steps) {
            snprintf(buf, sizeof(buf), "parte %d de %d", step + 1, steps + 1);
            set_color(cr, 0.55, 0.55, 0.60);
            label(cr, "Sans 10", buf, w / 2.0, 42, 1);
        }
    }
    set_color(cr, 0.55, 0.55, 0.60);
    label(cr, "Sans 20", clock, w - PAD, 15, 2);
    cairo_pop_group_to_source(cr);
    cairo_paint(cr);
}

void presenter_free(PresenterView *v) {
    if (v->body) cairo_surface_destroy(v->body);
    v->body = NULL;
}
