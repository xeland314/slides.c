#include "../../slider.h"
#include "../core/internal.h"
#include "render_util.h"
#include <stdlib.h>
#include <string.h>

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "../stb_image_write.h"

/* Dibuja la diapositiva para una vista de view_w x view_h, reducida a w x h.
 * Devuelve los píxeles RGB (malloc) o NULL. */
static unsigned char *render_rgb(Slider *s, int index, int step, int view_w, int view_h, int w, int h) {
    if (!s || index < 0 || index >= s->n_slides || w <= 0 || h <= 0) return NULL;
    cairo_surface_t *sfc = cairo_image_surface_create(CAIRO_FORMAT_RGB24, w, h);
    cairo_t *cr = cairo_create(sfc);
    if (view_w != w || view_h != h)
        cairo_scale(cr, (double)w / view_w, (double)h / view_h);
    slider_render_step(s, index, step, cr, view_w, view_h);
    cairo_surface_flush(sfc);

    unsigned char *data = cairo_image_surface_get_data(sfc);
    unsigned char *rgb = data ? malloc((size_t)w * h * 3) : NULL;
    if (rgb) {
        int stride = cairo_image_surface_get_stride(sfc);
        for (int y = 0; y < h; y++) {
            for (int x = 0; x < w; x++) {
                size_t si = (size_t)y * stride + x * 4;
                size_t di = ((size_t)y * w + x) * 3;
                rgb[di + 0] = data[si + 2];
                rgb[di + 1] = data[si + 1];
                rgb[di + 2] = data[si + 0];
            }
        }
    }
    cairo_destroy(cr);
    cairo_surface_destroy(sfc);
    return rgb;
}

int slider_export_jpg(Slider *s, int index, const char *path, int w, int h, int quality) {
    unsigned char *rgb = render_rgb(s, index, -1, w, h, w, h);
    if (!rgb) return -1;
    int ok = stbi_write_jpg(path, w, h, 3, rgb, quality);
    free(rgb);
    return ok ? 0 : -1;
}

typedef struct {
    unsigned char *data;
    size_t len, cap;
    int failed;
} Buffer;

static void buffer_write(void *ctx, void *data, int size) {
    Buffer *b = ctx;
    if (b->failed || size <= 0) return;
    if (b->len + (size_t)size > b->cap) {
        size_t cap = b->cap ? b->cap * 2 : 32 * 1024;
        while (cap < b->len + (size_t)size) cap *= 2;
        unsigned char *p = realloc(b->data, cap);
        if (!p) { b->failed = 1; return; }
        b->data = p;
        b->cap = cap;
    }
    memcpy(b->data + b->len, data, (size_t)size);
    b->len += (size_t)size;
}

size_t slider_preview_jpg(Slider *s, int index, int view_w, int view_h, int out_w,
                          int quality, unsigned char **out) {
    return slider_preview_step_jpg(s, index, -1, view_w, view_h, out_w, quality, out);
}

size_t slider_preview_step_jpg(Slider *s, int index, int step, int view_w, int view_h, int out_w,
                               int quality, unsigned char **out) {
    *out = NULL;
    if (view_w <= 0 || view_h <= 0 || out_w <= 0) return 0;
    int out_h = (int)((double)out_w * view_h / view_w + 0.5);
    if (out_h < 1) out_h = 1;
    unsigned char *rgb = render_rgb(s, index, step, view_w, view_h, out_w, out_h);
    if (!rgb) return 0;
    Buffer b = {0};
    int ok = stbi_write_jpg_to_func(buffer_write, &b, out_w, out_h, 3, rgb, quality);
    free(rgb);
    if (!ok || b.failed) {
        free(b.data);
        return 0;
    }
    *out = b.data;
    return b.len;
}
