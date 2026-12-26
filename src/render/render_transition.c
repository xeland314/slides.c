#include "render_transition.h"
#include "render_util.h"
#include "../../slider.h"
#include <string.h>

/* Las dos diapositivas ya dibujadas: no cambian mientras dura la transición,
 * así que se dibujan una vez y cada fotograma solo las combina. */
static struct {
    cairo_surface_t *from, *to;
    const Slider *s;
    cairo_surface_type_t target;
    int from_idx, to_idx, w, h, hide_num;
    double font_scale;
    char font_family[64];
    Theme theme;
} tc;
static int rendering = 0;   /* 1 = slider_render llamado desde aquí */

void transition_cache_free(void) {
    if (rendering) return;
    if (tc.from) cairo_surface_destroy(tc.from);
    if (tc.to) cairo_surface_destroy(tc.to);
    tc.from = tc.to = NULL;
}

static int cache_matches(const Slider *s, int from_idx, int to_idx, cairo_t *cr, int w, int h) {
    return tc.from && tc.s == s && tc.from_idx == from_idx && tc.to_idx == to_idx &&
           tc.w == w && tc.h == h && tc.hide_num == s->hide_num &&
           tc.target == cairo_surface_get_type(cairo_get_target(cr)) &&
           tc.font_scale == s->font_scale &&
           strcmp(tc.font_family, s->font_family) == 0 &&
           theme_same_colors(&tc.theme, s->theme);
}

static void render_static(Slider *s, int idx, cairo_t *cr, int w, int h) {
    TransitionType saved_type = s->transition_type, saved = s->slides[idx].transition;
    s->transition_type = TRANS_NONE;
    s->slides[idx].transition = TRANS_NONE;
    slider_render(s, idx, cr, w, h, 0.0);
    s->slides[idx].transition = saved;
    s->transition_type = saved_type;
}

void slider_render_static(Slider *s, int idx, cairo_t *cr, int w, int h) {
    slider_render_step(s, idx, -1, cr, w, h);
}

void slider_render_step(Slider *s, int idx, int step, cairo_t *cr, int w, int h) {
    if (!s || idx < 0 || idx >= s->n_slides) return;
    Slide *sl = &s->slides[idx];
    int live = sl->step;
    sl->step = step < 0 || step > sl->npauses ? sl->npauses : step;
    int was = rendering;
    rendering = 1;   /* no tirar la cache de una transición en curso */
    SET_COLOR(cr, s->theme->bg);
    cairo_rectangle(cr, 0, 0, w, h);
    cairo_fill(cr);
    render_static(s, idx, cr, w, h);
    rendering = was;
    sl->step = live;
}

/* Dibuja ambas diapositivas en la cache. Devuelve 0 si no hay superficies. */
static int cache_fill(Slider *s, int from_idx, int to_idx, cairo_t *cr, int win_w, int win_h) {
    transition_cache_free();
    cairo_surface_t *target = cairo_get_target(cr);
    cairo_surface_t *sfc[2];
    int idx[2] = {from_idx, to_idx};
    for (int i = 0; i < 2; i++)
        sfc[i] = cairo_surface_create_similar(target, CAIRO_CONTENT_COLOR, win_w, win_h);

    rendering = 1;
    for (int i = 0; i < 2; i++) {
        cairo_t *c = cairo_create(sfc[i]);
        SET_COLOR(c, s->theme->bg);
        cairo_paint(c);
        render_static(s, idx[i], c, win_w, win_h);
        cairo_destroy(c);
    }
    rendering = 0;

    tc.from = sfc[0];
    tc.to = sfc[1];
    tc.s = s;
    tc.target = cairo_surface_get_type(target);
    tc.from_idx = from_idx;
    tc.to_idx = to_idx;
    tc.w = win_w;
    tc.h = win_h;
    tc.hide_num = s->hide_num;
    tc.font_scale = s->font_scale;
    strcpy(tc.font_family, s->font_family);
    tc.theme = *s->theme;
    return cairo_surface_status(tc.from) == CAIRO_STATUS_SUCCESS &&
           cairo_surface_status(tc.to) == CAIRO_STATUS_SUCCESS;
}

void do_transition(Slider *s, int from_idx, int to_idx, cairo_t *cr,
                   int win_w, int win_h, double progress) {
    if (from_idx == to_idx || from_idx < 0 || from_idx >= s->n_slides) {
        render_static(s, to_idx, cr, win_w, win_h);
        return;
    }

    if (!cache_matches(s, from_idx, to_idx, cr, win_w, win_h) &&
        !cache_fill(s, from_idx, to_idx, cr, win_w, win_h)) {
        transition_cache_free();
        render_static(s, to_idx, cr, win_w, win_h);
        return;
    }
    cairo_surface_t *sfc_from = tc.from, *sfc_to = tc.to;

    TransitionType tt = s->transition_type;
    if (tt == TRANS_NONE) tt = s->slides[to_idx].transition;

    double p = progress;
    if (p < 0.0) p = 0.0;
    if (p > 1.0) p = 1.0;

    switch (tt) {
    case TRANS_FADE: {
        cairo_set_source_surface(cr, sfc_from, 0, 0);
        cairo_paint(cr);
        cairo_set_source_surface(cr, sfc_to, 0, 0);
        cairo_paint_with_alpha(cr, p);
        break;
    }
    case TRANS_SLIDE_LEFT: {
        double ox = (1.0 - p) * win_w;
        cairo_set_source_surface(cr, sfc_from, -win_w + ox, 0);
        cairo_paint(cr);
        cairo_set_source_surface(cr, sfc_to, ox, 0);
        cairo_paint(cr);
        break;
    }
    case TRANS_SLIDE_RIGHT: {
        double ox = -(1.0 - p) * win_w;
        cairo_set_source_surface(cr, sfc_from, win_w + ox, 0);
        cairo_paint(cr);
        cairo_set_source_surface(cr, sfc_to, ox, 0);
        cairo_paint(cr);
        break;
    }
    case TRANS_SLIDE_UP: {
        double oy = (1.0 - p) * win_h;
        cairo_set_source_surface(cr, sfc_from, 0, -win_h + oy);
        cairo_paint(cr);
        cairo_set_source_surface(cr, sfc_to, 0, oy);
        cairo_paint(cr);
        break;
    }
    case TRANS_SLIDE_DOWN: {
        double oy = -(1.0 - p) * win_h;
        cairo_set_source_surface(cr, sfc_from, 0, win_h + oy);
        cairo_paint(cr);
        cairo_set_source_surface(cr, sfc_to, 0, oy);
        cairo_paint(cr);
        break;
    }
    default:
        cairo_set_source_surface(cr, sfc_to, 0, 0);
        cairo_paint(cr);
        break;
    }
}
