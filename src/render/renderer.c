#include "../../slider.h"
#include "../core/internal.h"
#include "render_util.h"
#include "image_cache.h"
#include "render_links.h"
#include "render_table.h"
#include "render_code.h"
#include "render_transition.h"
#include "render_layout.h"
#include <pango/pangocairo.h>
#include <math.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

/* ── Layout cache: avoids create/destroy cycles per frame ─────────────── */
#define NUM_LAYOUTS 11
static PangoLayout *lcached[NUM_LAYOUTS] = {0};
static cairo_t     *lcached_cr = NULL;
static double       lcached_content_w = 0;
static char         lcached_fonts[10][128]; /* title,subtitle,body,bullet,num,code,h3,h4,h5,h6 */
static int          lcached_valid = 0;

void layouts_invalidate(void) {
    for (int i = 0; i < NUM_LAYOUTS; i++) {
        if (lcached[i]) { g_object_unref(lcached[i]); lcached[i] = NULL; }
    }
    lcached_valid = 0;
}

static void layouts_ensure(cairo_t *cr, Slider *s, double content_w) {
    char f_title[128], f_subtitle[128], f_body[128], f_bullet[128], f_num[128], f_code[128];
    char f_h3[128], f_h4[128], f_h5[128], f_h6[128];
    snprintf(f_title,    sizeof(f_title),    "%s Bold %d", s->font_family, (int)(44 * s->font_scale));
    snprintf(f_subtitle, sizeof(f_subtitle), "%s %d",      s->font_family, (int)(26 * s->font_scale));
    snprintf(f_body,     sizeof(f_body),     "%s %d",      s->font_family, (int)(20 * s->font_scale));
    snprintf(f_bullet,   sizeof(f_bullet),   "%s %d",      s->font_family, (int)(18 * s->font_scale));
    snprintf(f_num,      sizeof(f_num),      "%s %d",      s->font_family, (int)(13 * s->font_scale));
    snprintf(f_code,     sizeof(f_code),     "Monospace %d",             (int)(16 * s->font_scale));
    snprintf(f_h3,       sizeof(f_h3),       "%s Bold %d", s->font_family, (int)(22 * s->font_scale));
    snprintf(f_h4,       sizeof(f_h4),       "%s Bold %d", s->font_family, (int)(18 * s->font_scale));
    snprintf(f_h5,       sizeof(f_h5),       "%s %d",      s->font_family, (int)(16 * s->font_scale));
    snprintf(f_h6,       sizeof(f_h6),       "%s %d",      s->font_family, (int)(14 * s->font_scale));

    if (lcached_valid && lcached_cr == cr && lcached_content_w == content_w &&
        strcmp(lcached_fonts[0], f_title) == 0 && strcmp(lcached_fonts[1], f_subtitle) == 0 &&
        strcmp(lcached_fonts[2], f_body) == 0 && strcmp(lcached_fonts[3], f_bullet) == 0 &&
        strcmp(lcached_fonts[4], f_num) == 0 && strcmp(lcached_fonts[5], f_code) == 0 &&
        strcmp(lcached_fonts[6], f_h3) == 0 && strcmp(lcached_fonts[7], f_h4) == 0 &&
        strcmp(lcached_fonts[8], f_h5) == 0 && strcmp(lcached_fonts[9], f_h6) == 0) {
        return;
    }
    layouts_invalidate();
    lcached_cr = cr;
    lcached_content_w = content_w;
    strncpy(lcached_fonts[0], f_title,    127); lcached_fonts[0][127] = '\0';
    strncpy(lcached_fonts[1], f_subtitle, 127); lcached_fonts[1][127] = '\0';
    strncpy(lcached_fonts[2], f_body,     127); lcached_fonts[2][127] = '\0';
    strncpy(lcached_fonts[3], f_bullet,   127); lcached_fonts[3][127] = '\0';
    strncpy(lcached_fonts[4], f_num,      127); lcached_fonts[4][127] = '\0';
    strncpy(lcached_fonts[5], f_code,     127); lcached_fonts[5][127] = '\0';
    strncpy(lcached_fonts[6], f_h3,       127); lcached_fonts[6][127] = '\0';
    strncpy(lcached_fonts[7], f_h4,       127); lcached_fonts[7][127] = '\0';
    strncpy(lcached_fonts[8], f_h5,       127); lcached_fonts[8][127] = '\0';
    strncpy(lcached_fonts[9], f_h6,       127); lcached_fonts[9][127] = '\0';
    lcached[0]  = make_layout(cr, f_title,    content_w);
    lcached[1]  = make_layout(cr, f_subtitle, content_w);
    lcached[2]  = make_layout(cr, f_body,     content_w);
    lcached[3]  = make_layout(cr, f_body,     content_w - 30.0 * s->font_scale);
    lcached[4]  = make_layout(cr, f_bullet,   content_w - 60.0 * s->font_scale);
    lcached[5]  = make_layout(cr, f_num,      200.0 * s->font_scale);
    lcached[6]  = make_layout(cr, f_code,     content_w - 30.0 * s->font_scale);
    lcached[7]  = make_layout(cr, f_h3,       content_w);
    lcached[8]  = make_layout(cr, f_h4,       content_w);
    lcached[9]  = make_layout(cr, f_h5,       content_w);
    lcached[10] = make_layout(cr, f_h6,       content_w);
    lcached_valid = 1;
}

// Ajusta los layouts de texto al ancho w sin volver a crearlos
static void layouts_set_width(Slider *s, double w) {
    static const double sangria[NUM_LAYOUTS] = { [3] = 30, [4] = 60, [6] = 30 };
    for (int i = 0; i < NUM_LAYOUTS; i++) {
        if (i == 5) continue;   // número de diapositiva: ancho fijo
        double lw = w - sangria[i] * s->font_scale;
        pango_layout_set_width(lcached[i], (int)((lw > 1 ? lw : 1) * PANGO_SCALE));
    }
}

/* ── Zonas laterales: logo fijo e imágenes con float= ────────────────────
 * Reservan ancho a los lados hasta su borde inferior; al pasarlo, el
 * contenido recupera el ancho completo. */
typedef struct {
    double left, right;   // ancho ocupado a cada lado, separación incluida
    double bottom;
} Floats;

#define FLOAT_MAX_FRAC 0.7   // como mucho, este trozo del ancho libre
#define FLOAT_DEF_FRAC 0.45  // si no se indica width ni height

static double cfg_len(int v, ImgUnit unit, double total) {
    return unit == UNIT_PCT ? total * v / 100.0 : (double)v;
}

/* Dibuja la imagen con su configuración en la zona (x, w) con alto libre
 * avail_h. Devuelve en out_x/out_w/out_h la posición y el tamaño que ocupa. */
static void draw_image(cairo_t *cr, cairo_surface_t *sfc, const ImageConfig *cfg,
                       double x, double y, double w, double avail_h,
                       double *out_x, double *out_w, double *out_h) {
    static const ImageConfig def = { .opacity = 1.0, .width = -1, .height = -1 };
    if (!cfg || !cfg->active) cfg = &def;
    double iw = cairo_image_surface_get_width(sfc);
    double ih = cairo_image_surface_get_height(sfc);
    int floating = cfg->floating != IMG_FLOAT_NONE;
    double max_w = floating ? w * FLOAT_MAX_FRAC : w;
    double req_w = cfg->width  > 0 ? cfg_len(cfg->width,  cfg->width_unit,  w)       : 0;
    double req_h = cfg->height > 0 ? cfg_len(cfg->height, cfg->height_unit, avail_h) : 0;
    if (floating && req_w > max_w) req_w = max_w;

    double dw, dh;
    if (cfg->fit == IMG_FIT_COVER || cfg->fit == IMG_FIT_FILL) {
        // Sin float llenan toda la zona; con float, su columna
        dw = !floating ? w : req_w > 0 ? req_w : w * FLOAT_DEF_FRAC;
        dh = floating && req_h > 0 ? req_h : avail_h;
    } else if (req_w > 0 && req_h > 0) {
        dw = req_w; dh = req_h;
    } else if (req_h > 0) {
        dh = req_h; dw = iw * dh / ih;
        if (floating && dw > max_w) { dw = max_w; dh = ih * dw / iw; }
    } else if (req_w > 0) {
        dw = req_w; dh = ih * dw / iw;
        if (floating && dh > avail_h) { dh = avail_h; dw = iw * dh / ih; }
    } else {
        double lim = floating ? w * FLOAT_DEF_FRAC : w, scale = 1.0;
        if (iw > lim) scale = lim / iw;
        if (ih * scale > avail_h) scale = avail_h / ih;
        dw = iw * scale; dh = ih * scale;
    }
    *out_x = x; *out_w = dw; *out_h = dh;
    if (dw <= 0 || dh <= 0) return;   // no queda sitio

    if (cfg->floating == IMG_FLOAT_RIGHT) x += w - dw;
    else if (cfg->floating == IMG_FLOAT_NONE && cfg->align == IMG_ALIGN_RIGHT) x += w - dw;
    else if (cfg->floating == IMG_FLOAT_NONE && cfg->align == IMG_ALIGN_CENTER) x += (w - dw) / 2.0;
    *out_x = x;

    cairo_save(cr);
    cairo_translate(cr, x + dw / 2.0, y + dh / 2.0);
    int whole = cfg->fit == IMG_FIT_COVER || cfg->fit == IMG_FIT_FILL;
    if (cfg->rotate != 0.0 && !whole) cairo_rotate(cr, cfg->rotate * G_PI / 180.0);
    cairo_translate(cr, -dw / 2.0, -dh / 2.0);
    if (cfg->radius > 0 && (!whole || floating)) {
        double r = cfg->radius;
        cairo_new_sub_path(cr);
        cairo_arc(cr, dw - r, r, r, -G_PI_2, 0);
        cairo_arc(cr, dw - r, dh - r, r, 0, G_PI_2);
        cairo_arc(cr, r, dh - r, r, G_PI_2, G_PI);
        cairo_arc(cr, r, r, r, G_PI, 3 * G_PI_2);
        cairo_close_path(cr);
        cairo_clip(cr);
    } else if (cfg->fit == IMG_FIT_COVER) {
        cairo_rectangle(cr, 0, 0, dw, dh);
        cairo_clip(cr);
    }
    double sx = dw / iw, sy = dh / ih;
    if (cfg->fit == IMG_FIT_COVER) {
        sx = sy = sx > sy ? sx : sy;
        cairo_translate(cr, (dw - iw * sx) / 2.0, (dh - ih * sy) / 2.0);
    }
    cairo_scale(cr, sx, sy);
    cairo_set_source_surface(cr, sfc, 0, 0);
    if (cfg->fit == IMG_FIT_COVER)   // ya hay clip: sin borde difuminado al ampliar
        cairo_pattern_set_extend(cairo_get_source(cr), CAIRO_EXTEND_PAD);
    if (cfg->opacity < 1.0) cairo_paint_with_alpha(cr, cfg->opacity);
    else cairo_paint(cr);
    cairo_restore(cr);
}

static int is_background(const SlideLine *sl) {
    return sl->type == LINE_IMAGE && sl->img_cfg && sl->img_cfg->fit == IMG_FIT_BACKGROUND;
}

/* Fondo: la imagen con fit=background de la diapositiva o, si no tiene, la del
 * frontmatter. Cubre toda la superficie, detrás del contenido. */
static void draw_background(cairo_t *cr, Slider *s, Slide *slide, int win_w, int win_h, double time_ms) {
    const char *path = s->background;
    double opacity = s->background_opacity;
    for (int i = 0; i < slide->nlines; i++) {
        if (!is_background(&slide->lines[i])) continue;
        path = slide->lines[i].text;
        opacity = slide->lines[i].img_cfg->opacity;
        break;
    }
    if (!path[0]) return;
    ImgCache *img = get_image_cache(path, s);
    if (!img) {
        if (path == s->background) s->background[0] = '\0';   // avisar una sola vez
        return;
    }
    if (image_is_animated(img)) slide->has_anim = true;
    const ImageConfig cfg = { .active = 1, .fit = IMG_FIT_COVER, .opacity = opacity, .width = -1, .height = -1 };
    double x, w, h;
    draw_image(cr, image_frame(img, time_ms), &cfg, 0, 0, win_w, win_h, &x, &w, &h);
}

/* Logo del frontmatter, arriba a la derecha en todas las diapositivas */
static void draw_logo(cairo_t *cr, Slider *s, double content_w, double time_ms, Floats *fl) {
    if (!s->logo[0]) return;
    ImgCache *img = get_image_cache(s->logo, s);
    if (!img) {           // ya se avisó por stderr: no repetirlo en cada fotograma
        s->logo[0] = '\0';
        return;
    }
    cairo_surface_t *sfc = image_frame(img, time_ms);
    double iw = cairo_image_surface_get_width(sfc);
    double ih = cairo_image_surface_get_height(sfc);
    double h = s->logo_height > 0 ? s->logo_height : 60.0 * s->font_scale;
    double w = iw * h / ih;
    if (w > content_w * 0.4) { w = content_w * 0.4; h = ih * w / iw; }
    double top = MARGIN_Y + (s->logo_height > 0 ? 0.0 : 8.0 * s->font_scale);
    cairo_save(cr);
    cairo_translate(cr, MARGIN_X + content_w - w, top);
    cairo_scale(cr, w / iw, h / ih);
    cairo_set_source_surface(cr, sfc, 0, 0);
    cairo_paint(cr);
    cairo_restore(cr);
    fl->right = w + 30.0 * s->font_scale;
    fl->bottom = top + h;
}

void slider_render(Slider *s, int index, cairo_t *cr, int win_w, int win_h, double time_ms) {
    if (!s || index < 0 || index >= s->n_slides) return;

    TransitionType trans_type = s->transition_type;
    if (trans_type == TRANS_NONE) trans_type = s->slides[index].transition;
    double trans_ms = s->transition_ms;

    if (trans_type != TRANS_NONE && time_ms < trans_ms && s->transition_from != index) {
        double progress = time_ms / trans_ms;
        progress = progress * progress * (3.0 - 2.0 * progress);
        do_transition(s, s->transition_from, index, cr, win_w, win_h, progress);
        links_clear();   // a mitad de transición nada es clicable
        return;
    }
    transition_cache_free();

    if (s->transition_type != TRANS_NONE && time_ms >= trans_ms) {
        s->transition_type = TRANS_NONE;
    }

    Slide *slide = &s->slides[index];
    double content_w = win_w - MARGIN_X * 2.0;

    slide->has_anim = false;
    links_set_color(s->theme->bullet);

    layouts_ensure(cr, s, content_w);
    PangoLayout *lay_title    = lcached[0];
    PangoLayout *lay_subtitle = lcached[1];
    PangoLayout *lay_body     = lcached[2];
    PangoLayout *lay_bullet   = lcached[3];
    PangoLayout *lay_bullet2  = lcached[4];
    PangoLayout *lay_num      = lcached[5];
    PangoLayout *lay_code     = lcached[6];
    PangoLayout *lay_h3       = lcached[7];
    PangoLayout *lay_h4       = lcached[8];
    PangoLayout *lay_h5       = lcached[9];
    PangoLayout *lay_h6       = lcached[10];

    draw_background(cr, s, slide, win_w, win_h, time_ms);

    if (slide->layout != LAYOUT_MARKDOWN) {
        Floats none = {0};
        draw_logo(cr, s, content_w, time_ms, &none);
        render_layout(cr, s, slide, win_w, win_h);
        return;
    }

    double y = MARGIN_Y;
    double cur_w = content_w;   // ancho al que están ajustados los layouts
    Floats fl = {0};
    draw_logo(cr, s, content_w, time_ms, &fl);
    double logo_bottom = fl.bottom;
    // Lo que hay tras la próxima pausa aún no se dibuja; lo anterior no se mueve
    int shown = slide->step < slide->npauses ? slide->pauses[slide->step] : slide->nlines;
    int i = 0;
    while (i < shown) {
        const SlideLine *sl = &slide->lines[i];
        if (y >= fl.bottom) fl.left = fl.right = 0;
        double x0 = MARGIN_X + fl.left;
        double cw = content_w - fl.left - fl.right;
        if (cw != cur_w) { layouts_set_width(s, cw); cur_w = cw; }
        switch (sl->type) {
        case LINE_EMPTY: y += 12.0 * s->font_scale; i++; break;
        case LINE_TITLE:
            SET_COLOR(cr, s->theme->title);
            y += render_pango(cr, lay_title, sl->text, x0, y);
            // La línea pasa por debajo del logo; sin nada al lado, ocupa todo el ancho
            if (y < logo_bottom) y = logo_bottom;
            if (y + 8.0 * s->font_scale >= fl.bottom) { x0 = MARGIN_X; cw = content_w; }
            SET_COLOR(cr, s->theme->accent);
            cairo_set_line_width(cr, 2.5 * s->font_scale);
            cairo_move_to(cr, x0, y + 8.0 * s->font_scale);
            cairo_line_to(cr, x0 + cw, y + 8.0 * s->font_scale);
            cairo_stroke(cr);
            y += 22.0 * s->font_scale; i++; break;
        case LINE_SUBTITLE:
            SET_COLOR(cr, s->theme->sub);
            y += render_pango(cr, lay_subtitle, sl->text, x0, y);
            y += 14.0 * s->font_scale; i++; break;
        case LINE_H3:
            SET_COLOR(cr, s->theme->title);
            y += render_pango(cr, lay_h3, sl->text, x0, y);
            y += 12.0 * s->font_scale; i++; break;
        case LINE_H4:
            SET_COLOR(cr, s->theme->sub);
            y += render_pango(cr, lay_h4, sl->text, x0, y);
            y += 10.0 * s->font_scale; i++; break;
        case LINE_H5:
            SET_COLOR(cr, s->theme->body);
            y += render_pango(cr, lay_h5, sl->text, x0, y);
            y += 8.0 * s->font_scale; i++; break;
        case LINE_H6:
            SET_COLOR(cr, s->theme->body);
            y += render_pango(cr, lay_h6, sl->text, x0, y);
            y += 6.0 * s->font_scale; i++; break;
        case LINE_BODY:
            SET_COLOR(cr, s->theme->body);
            y += render_pango(cr, lay_body, sl->text, x0, y);
            y += 8.0 * s->font_scale; i++; break;
        case LINE_BLOCKQUOTE: {
            double b_x = x0 + 10.0 * s->font_scale;
            double t_x = b_x + 25.0 * s->font_scale;
            SET_COLOR(cr, s->theme->accent);
            cairo_set_line_width(cr, 4.0 * s->font_scale);
            if (cw < content_w)   // que no invada la imagen lateral
                pango_layout_set_width(lay_body, (int)((cw - 35.0 * s->font_scale) * PANGO_SCALE));
            layout_set_md(lay_body, sl->text);
            int tw, th;
            pango_layout_get_pixel_size(lay_body, &tw, &th);
            cairo_move_to(cr, b_x, y);
            cairo_line_to(cr, b_x, y + (double)th);
            cairo_stroke(cr);
            SET_COLOR(cr, s->theme->sub);
            layout_show_md(cr, lay_body, sl->text, t_x, y);
            if (cw < content_w) pango_layout_set_width(lay_body, (int)(cw * PANGO_SCALE));
            y += (double)th + 12.0 * s->font_scale;
            i++; break;
        }
        case LINE_BULLET1: {
            layout_set_md(lay_bullet, sl->text);

            PangoLayoutIter *iter = pango_layout_get_iter(lay_bullet);
            PangoRectangle logical_rect;
            pango_layout_iter_get_line_extents(iter, NULL, &logical_rect);
            pango_layout_iter_free(iter);
            double line_h = (double)logical_rect.height / PANGO_SCALE;
            double bullet_y = y + line_h / 2.0;

            SET_COLOR(cr, s->theme->bullet);
            cairo_arc(cr, x0 + 8.0 * s->font_scale, bullet_y, 4.0 * s->font_scale, 0, 2 * M_PI);
            cairo_fill(cr);

            SET_COLOR(cr, s->theme->body);
            int tw, th;
            pango_layout_get_pixel_size(lay_bullet, &tw, &th);
            layout_show_md(cr, lay_bullet, sl->text, x0 + 22.0 * s->font_scale, y);
            y += (double)th + 6.0 * s->font_scale;
            i++; break;
        }
        case LINE_NUM_LIST:
            SET_COLOR(cr, s->theme->bullet);
            render_pango(cr, lay_bullet, sl->marker, x0 + 2.0 * s->font_scale, y);
            SET_COLOR(cr, s->theme->body);
            y += render_pango(cr, lay_bullet, sl->text, x0 + 40.0 * s->font_scale, y) + 6.0 * s->font_scale;
            i++; break;
        case LINE_TASK_UNCHECKED:
        case LINE_TASK_CHECKED: {
            layout_set_md(lay_bullet, sl->text);

            PangoLayoutIter *iter = pango_layout_get_iter(lay_bullet);
            PangoRectangle logical_rect;
            pango_layout_iter_get_line_extents(iter, NULL, &logical_rect);
            pango_layout_iter_free(iter);
            double line_h = (double)logical_rect.height / PANGO_SCALE;
            double center_y = y + line_h / 2.0;

            double sz = 18.0 * s->font_scale;
            double bx = x0 + 2.0 * s->font_scale;
            double by = center_y - sz / 2.0;

            SET_COLOR(cr, s->theme->accent);
            cairo_set_line_width(cr, 1.5 * s->font_scale);
            cairo_rectangle(cr, bx, by, sz, sz);
            cairo_stroke(cr);
            if (sl->type == LINE_TASK_CHECKED) {
                cairo_move_to(cr, bx + 4.0 * s->font_scale, by + 9.0 * s->font_scale);
                cairo_line_to(cr, bx + 8.0 * s->font_scale, by + 13.0 * s->font_scale);
                cairo_line_to(cr, bx + 14.0 * s->font_scale, by + 5.0 * s->font_scale);
                cairo_stroke(cr);
            }

            SET_COLOR(cr, s->theme->body);
            int tw, th;
            pango_layout_get_pixel_size(lay_bullet, &tw, &th);
            layout_show_md(cr, lay_bullet, sl->text, x0 + 30.0 * s->font_scale, y);
            y += (double)th + 6.0 * s->font_scale;
            i++; break;
        }
        case LINE_BULLET2: {
            layout_set_md(lay_bullet2, sl->text);

            PangoLayoutIter *iter = pango_layout_get_iter(lay_bullet2);
            PangoRectangle logical_rect;
            pango_layout_iter_get_line_extents(iter, NULL, &logical_rect);
            pango_layout_iter_free(iter);
            double line_h = (double)logical_rect.height / PANGO_SCALE;
            double bullet_y = y + line_h / 2.0;

            double bx = x0 + 38.0 * s->font_scale;
            SET_COLOR(cr, s->theme->accent);
            cairo_move_to(cr, bx, bullet_y - 4.0 * s->font_scale);
            cairo_line_to(cr, bx + 4.0 * s->font_scale, bullet_y);
            cairo_line_to(cr, bx, bullet_y + 4.0 * s->font_scale);
            cairo_line_to(cr, bx - 4.0 * s->font_scale, bullet_y);
            cairo_close_path(cr); cairo_fill(cr);

            SET_COLOR(cr, s->theme->body);
            int tw, th;
            pango_layout_get_pixel_size(lay_bullet2, &tw, &th);
            layout_show_md(cr, lay_bullet2, sl->text, x0 + 52.0 * s->font_scale, y);
            y += (double)th + 4.0 * s->font_scale;
            i++; break;
        }
        case LINE_IMAGE: {
            if (is_background(sl)) {   // ya dibujada; tampoco cuentan las vacías que la siguen
                i++;
                while (i < shown && slide->lines[i].type == LINE_EMPTY) i++;
                break;
            }
            ImgCache *imgc = get_image_cache(sl->text, s);
            if (imgc) {
                if (image_is_animated(imgc)) slide->has_anim = true;

                cairo_surface_t *img_sfc = image_frame(imgc, time_ms);

                double avail_h = win_h - y - MARGIN_Y - 40.0 * s->font_scale;
                const ImageConfig *cfg = sl->img_cfg;
                const char *caption = cfg ? cfg->caption : NULL;
                if (caption) avail_h -= 32.0 * s->font_scale;   // sitio para una línea de pie
                if (avail_h < 0) avail_h = 0;
                double dx, dw, dh;
                draw_image(cr, img_sfc, cfg, x0, y, cw, avail_h, &dx, &dw, &dh);
                if (caption && dw > 0 && dh > 0) {
                    // Centrado bajo la imagen, con el ancho que permita la zona
                    double cx = dx + dw / 2.0, half = cx - x0;
                    if (x0 + cw - cx < half) half = x0 + cw - cx;
                    pango_layout_set_width(lay_h5, (int)(2.0 * half * PANGO_SCALE));
                    pango_layout_set_alignment(lay_h5, PANGO_ALIGN_CENTER);
                    SET_COLOR(cr, s->theme->sub);
                    dh += 6.0 * s->font_scale;
                    dh += render_pango(cr, lay_h5, caption, cx - half, y + dh);
                    pango_layout_set_alignment(lay_h5, PANGO_ALIGN_LEFT);
                    pango_layout_set_width(lay_h5, (int)(cw * PANGO_SCALE));
                }
                if (cfg && cfg->floating != IMG_FLOAT_NONE) {
                    // No avanza: lo siguiente se coloca al lado
                    if (dw > 0 && dh > 0) {
                        double ocupa = dw + 30.0 * s->font_scale;
                        if (cfg->floating == IMG_FLOAT_LEFT) fl.left += ocupa;
                        else fl.right += ocupa;
                        if (y + dh > fl.bottom) fl.bottom = y + dh;
                    }
                } else {
                    y += dh + 14.0 * s->font_scale;
                }
            } else {
                set_color(cr, 0.15, 0.18, 0.38); cairo_rectangle(cr, x0, y, cw, 80.0 * s->font_scale); cairo_fill(cr);
                set_color(cr, COL_LABEL_R, COL_LABEL_G, COL_LABEL_B);
                char msg[MAX_LINE_LEN + 32]; snprintf(msg, sizeof(msg), "\u26a0 No se encontr\u00f3: %s", sl->text);
                render_pango(cr, lay_body, msg, x0 + 10.0 * s->font_scale, y + 28.0 * s->font_scale);
                y += 94.0 * s->font_scale;
            }
            i++; break;
        }
        case LINE_TABLE_ROW:
        case LINE_TABLE_SEP: {
            int j = i;
            while (j < slide->nlines && (slide->lines[j].type == LINE_TABLE_ROW || slide->lines[j].type == LINE_TABLE_SEP)) j++;
            y += render_table(cr, lay_body, s, (SlideLine *)slide->lines, i, j - i, shown - i, x0, y, cw) + 14.0 * s->font_scale;
            i = j; break;
        }
        case LINE_CODE_START: {
            int j = i;
            while (j < slide->nlines && slide->lines[j].type != LINE_CODE_END) j++;
            if (j < slide->nlines) j++;
            y += render_code_block(cr, lay_code, s, (SlideLine *)slide->lines, i, j - i, x0, y, cw) + 14.0 * s->font_scale;
            i = j; break;
        }
        default: i++; break;
        }
    }
    if (cur_w != content_w) layouts_set_width(s, content_w);   // la caché se reutiliza
    if (!s->hide_num) {
        char num_buf[32]; snprintf(num_buf, sizeof(num_buf), "%d / %d", index + 1, s->n_slides);
        SET_COLOR(cr, s->theme->num);
        pango_layout_set_width(lay_num, (int)(200.0 * s->font_scale * PANGO_SCALE)); pango_layout_set_alignment(lay_num, PANGO_ALIGN_RIGHT);
        render_pango(cr, lay_num, num_buf, win_w - MARGIN_X - 200.0 * s->font_scale, win_h - 32.0 * s->font_scale);
        double prog = (s->n_slides > 1) ? (double)index / (s->n_slides - 1) : 1.0;
        set_color(cr, COLOR_R(s->theme->bg)*1.5, COLOR_G(s->theme->bg)*1.5, COLOR_B(s->theme->bg)*1.5); cairo_rectangle(cr, 0, win_h - 4, win_w, 4); cairo_fill(cr);
        SET_COLOR(cr, s->theme->accent); cairo_rectangle(cr, 0, win_h - 4, win_w * prog, 4); cairo_fill(cr);
    }
}
