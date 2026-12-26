#include "image_cache.h"
#include "../core/internal.h"
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_LINEAR
#include "../stb_image.h"

struct GifStream {
    unsigned char *data;       /* archivo completo, comprimido */
    int            size;
    int           *delays;     /* ms de cada fotograma */
    int            n_frames;
    int            total_ms;
    int            current;    /* fotograma en surface; -1 = ninguno */
    stbi__context  ctx;
    stbi__gif      dec;
};

static ImgCache      cache[MAX_IMG_CACHE];
static int           n_cache = 0;
static unsigned long tick = 0;

/* RGBA → ARGB32 premultiplicado. dst puede ser el propio src. */
static void rgba_to_argb(const unsigned char *src, unsigned char *dst, size_t pixels) {
    for (size_t i = 0; i < pixels; i++, src += 4, dst += 4) {
        uint32_t r = src[0], g = src[1], b = src[2], a = src[3];
        if (a != 255) {
            r = r * a / 255;
            g = g * a / 255;
            b = b * a / 255;
        }
        uint32_t px = a << 24 | r << 16 | g << 8 | b;
        memcpy(dst, &px, 4);
    }
}

/* Orientación EXIF (1-8) de un JPG: los móviles guardan la foto sin girar y la
 * anotan ahí. Devuelve 1 (sin cambios) si no hay o el archivo no es válido. */
static int exif_orientation(const char *path) {
    unsigned char hd[4], buf[4096];
    int result = 1;
    FILE *f = fopen(path, "rb");
    if (!f) return 1;
    if (fread(hd, 1, 2, f) != 2 || hd[0] != 0xFF || hd[1] != 0xD8) goto done;
    while (fread(hd, 1, 4, f) == 4 && hd[0] == 0xFF && hd[1] != 0xDA) {
        int len = (hd[2] << 8 | hd[3]) - 2;
        if (len < 0) break;
        if (hd[1] != 0xE1) {
            if (fseek(f, len, SEEK_CUR) != 0) break;
            continue;
        }
        /* La orientación está en el primer directorio, al principio del bloque */
        size_t n = fread(buf, 1, len < (int)sizeof(buf) ? (size_t)len : sizeof(buf), f);
        if (n < 14 || memcmp(buf, "Exif\0\0", 6) != 0) {
            if (fseek(f, len - (long)n, SEEK_CUR) != 0) break;
            continue;
        }
        const unsigned char *t = buf + 6;
        size_t tn = n - 6;
        int le = t[0] == 'I';
#define U16(o) (le ? t[o] | t[(o) + 1] << 8 : t[o] << 8 | t[(o) + 1])
        size_t ifd = le ? (size_t)t[4] | (size_t)t[5] << 8 | (size_t)t[6] << 16 | (size_t)t[7] << 24
                        : (size_t)t[7] | (size_t)t[6] << 8 | (size_t)t[5] << 16 | (size_t)t[4] << 24;
        if (ifd > tn || tn - ifd < 2) break;
        int entries = U16(ifd);
        for (int i = 0; i < entries; i++) {
            size_t e = ifd + 2 + (size_t)i * 12;
            if (e + 12 > tn) break;
            if (U16(e) == 0x0112) {
                int v = U16(e + 8);
                if (v >= 1 && v <= 8) result = v;
                break;
            }
        }
#undef U16
        break;
    }
done:
    fclose(f);
    return result;
}

/* Gira o refleja los píxeles según la orientación EXIF. Libera data y devuelve
 * el buffer nuevo; si no hay memoria, deja la imagen como estaba. */
static unsigned char *apply_orientation(unsigned char *data, int *w, int *h, int o) {
    int sw = *w, sh = *h, dw = o >= 5 ? sh : sw, dh = o >= 5 ? sw : sh;
    uint32_t *dst = o > 1 ? malloc((size_t)sw * sh * 4) : NULL;
    if (!dst) return data;
    const uint32_t *src = (const uint32_t *)data;
    for (int y = 0; y < sh; y++) {
        for (int x = 0; x < sw; x++) {
            int dx = x, dy = y;
            switch (o) {
            case 2: dx = sw - 1 - x; break;
            case 3: dx = sw - 1 - x; dy = sh - 1 - y; break;
            case 4: dy = sh - 1 - y; break;
            case 5: dx = y;          dy = x; break;
            case 6: dx = sh - 1 - y; dy = x; break;
            case 7: dx = sh - 1 - y; dy = sw - 1 - x; break;
            case 8: dx = y;          dy = sw - 1 - x; break;
            }
            dst[(size_t)dy * dw + dx] = *src++;
        }
    }
    stbi_image_free(data);
    *w = dw;
    *h = dh;
    return (unsigned char *)dst;
}

static cairo_surface_t *load_static(const char *path) {
    int w, h, c;
    unsigned char *data = stbi_load(path, &w, &h, &c, 4);
    if (!data) {
        fprintf(stderr, "No se pudo cargar imagen: %s (%s)\n", path, stbi_failure_reason());
        return NULL;
    }
    data = apply_orientation(data, &w, &h, exif_orientation(path));
    /* Se convierte en el sitio y la superficie se queda con el buffer de stb */
    rgba_to_argb(data, data, (size_t)w * h);
    cairo_surface_t *sf = cairo_image_surface_create_for_data(data, CAIRO_FORMAT_ARGB32, w, h, w * 4);
    static cairo_user_data_key_t key;
    if (cairo_surface_status(sf) != CAIRO_STATUS_SUCCESS ||
        cairo_surface_set_user_data(sf, &key, data, stbi_image_free) != CAIRO_STATUS_SUCCESS) {
        cairo_surface_destroy(sf);
        stbi_image_free(data);
        return NULL;
    }
    return sf;
}

/* ---------- GIF ---------- */

static void gif_rewind(GifStream *g) {
    free(g->dec.out);
    free(g->dec.background);
    free(g->dec.history);
    memset(&g->dec, 0, sizeof(g->dec));
    stbi__start_mem(&g->ctx, g->data, g->size);
    g->current = -1;
}

static void gif_free(GifStream *g) {
    if (!g) return;
    free(g->dec.out);
    free(g->dec.background);
    free(g->dec.history);
    free(g->data);
    free(g->delays);
    free(g);
}

/* Recorre los bloques sin descomprimir para contar fotogramas y leer sus
 * tiempos. Se detiene donde lo haría el decodificador de stb. */
static int gif_scan(GifStream *g) {
    stbi__context s;
    stbi__start_mem(&s, g->data, g->size);
    if (!stbi__gif_test(&s)) return 0;
    stbi__skip(&s, 10);                        /* firma, ancho y alto */
    int flags = stbi__get8(&s), delay = 0, cap = 0;
    stbi__skip(&s, 2);
    if (flags & 0x80) stbi__skip(&s, 3 * (2 << (flags & 7)));

    for (;;) {
        int len, tag = stbi__get8(&s);
        if (tag == 0x21) {
            if (stbi__get8(&s) == 0xF9) {      /* control: trae el retardo */
                len = stbi__get8(&s);
                if (len != 4) { stbi__skip(&s, len); continue; }
                stbi__get8(&s);
                delay = 10 * stbi__get16le(&s);
                stbi__get8(&s);
            }
        } else if (tag == 0x2C) {
            if (g->n_frames == cap) {
                cap = cap ? cap * 2 : 16;
                int *p = realloc(g->delays, cap * sizeof(int));
                if (!p) break;
                g->delays = p;
            }
            g->delays[g->n_frames++] = delay;
            if (g->total_ms <= INT_MAX - delay) g->total_ms += delay;
            stbi__skip(&s, 8);
            int lflags = stbi__get8(&s);
            if (lflags & 0x80) stbi__skip(&s, 3 * (2 << (lflags & 7)));
            stbi__skip(&s, 1);                 /* tamaño de código LZW */
        } else {
            break;                             /* fin, o archivo dañado */
        }
        while ((len = stbi__get8(&s)) != 0) stbi__skip(&s, len);
    }
    return g->n_frames > 0;
}

/* Decodifica el siguiente fotograma. Si está dañado, la animación se recorta ahí. */
static int gif_next(GifStream *g) {
    int comp;
    /* Sin "two_back": stb restaura entonces g->background, que es justo el
     * estado anterior al fotograma que hay que deshacer. */
    unsigned char *px = stbi__gif_load_next(&g->ctx, &g->dec, &comp, 4, NULL);
    if (px && px != (unsigned char *)&g->ctx) {
        g->current++;
        return 1;
    }
    g->n_frames = g->current + 1;
    g->total_ms = 0;
    for (int i = 0; i < g->n_frames; i++) g->total_ms += g->delays[i];
    return 0;
}

static void gif_show(ImgCache *img, int frame) {
    GifStream *g = img->gif;
    if (frame == g->current) return;
    if (frame < g->current) gif_rewind(g);
    while (g->current < frame) {
        if (gif_next(g)) continue;
        /* Fotograma dañado: se vuelve al último bueno */
        frame = g->n_frames - 1;
        if (frame < 0) return;
        gif_rewind(g);
    }
    cairo_surface_flush(img->surface);
    rgba_to_argb(g->dec.out, cairo_image_surface_get_data(img->surface),
                 (size_t)g->dec.w * g->dec.h);
    cairo_surface_mark_dirty(img->surface);
}

static int load_gif(ImgCache *img, const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) { fprintf(stderr, "No se pudo abrir GIF: %s\n", path); return 0; }
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);

    GifStream *g = calloc(1, sizeof(*g));
    if (g && size > 0 && size <= INT_MAX) g->data = malloc(size);
    int ok = g && g->data && fread(g->data, 1, size, f) == (size_t)size;
    fclose(f);
    if (ok) {
        g->size = (int)size;
        ok = gif_scan(g);
        gif_rewind(g);
        ok = ok && gif_next(g);
    }
    if (ok) {
        img->surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, g->dec.w, g->dec.h);
        ok = cairo_surface_status(img->surface) == CAIRO_STATUS_SUCCESS;
    }
    if (!ok) {
        const char *why = stbi_failure_reason();
        fprintf(stderr, "Error cargando GIF: %s (%s)\n", path, why ? why : "no es un GIF");
        if (img->surface) cairo_surface_destroy(img->surface);
        img->surface = NULL;
        gif_free(g);
        return 0;
    }
    img->gif = g;
    gif_rewind(g);
    gif_show(img, 0);
    return 1;
}

/* ---------- cache ---------- */

static void entry_free(ImgCache *c) {
    if (c->surface) cairo_surface_destroy(c->surface);
    gif_free(c->gif);
    free(c->owners);
    free(c->path);
    memset(c, 0, sizeof(*c));
}

static int add_owner(ImgCache *c, const void *owner) {
    const void **p = realloc(c->owners, (c->n_owners + 1) * sizeof(*p));
    if (!p) return 0;
    c->owners = p;
    p[c->n_owners++] = owner;
    return 1;
}

static long long file_mtime(const char *path) {
    struct stat st;
    return stat(path, &st) == 0 ? (long long)st.st_mtime : 0;
}

/* Carga la imagen en img (superficie, GIF y fecha). Devuelve 0 si falla. */
static int load_image(ImgCache *img, const char *path) {
    size_t len = strlen(path);
    img->mtime = file_mtime(path);
    if (len > 4 && strcasecmp(path + len - 4, ".gif") == 0) load_gif(img, path);
    else img->surface = load_static(path);
    return img->surface != NULL;
}

ImgCache *get_image_cache(const char *path, const void *owner) {
    for (int i = 0; i < n_cache; i++) {
        ImgCache *c = &cache[i];
        if (strcmp(c->path, path) != 0) continue;
        c->last_access = ++tick;
        for (int k = 0; k < c->n_owners; k++)
            if (c->owners[k] == owner) return c;
        /* Presentación nueva o recargada: puede que la imagen haya cambiado */
        if (file_mtime(path) != c->mtime) {
            ImgCache img = {0};
            if (load_image(&img, path)) {
                cairo_surface_destroy(c->surface);
                gif_free(c->gif);
                c->surface = img.surface;
                c->gif = img.gif;
                c->mtime = img.mtime;
            }
        }
        return add_owner(c, owner) ? c : NULL;
    }

    ImgCache img = {0};
    if (!load_image(&img, path)) return NULL;
    img.path = strdup(path);
    if (!img.path || !add_owner(&img, owner)) { entry_free(&img); return NULL; }
    img.last_access = ++tick;

    int slot = n_cache;
    if (n_cache < MAX_IMG_CACHE) {
        n_cache++;
    } else {                     /* llena: se reutiliza la menos usada */
        slot = 0;
        for (int i = 1; i < n_cache; i++)
            if (cache[i].last_access < cache[slot].last_access) slot = i;
        entry_free(&cache[slot]);
    }
    cache[slot] = img;
    return &cache[slot];
}

void image_cache_release(const void *owner) {
    for (int i = n_cache - 1; i >= 0; i--) {
        ImgCache *c = &cache[i];
        for (int k = 0; k < c->n_owners; k++)
            if (c->owners[k] == owner) {
                c->owners[k] = c->owners[--c->n_owners];
                break;
            }
        if (c->n_owners == 0) {
            entry_free(c);
            cache[i] = cache[--n_cache];
        }
    }
}

int image_is_animated(const ImgCache *img) {
    return img->gif && img->gif->n_frames > 1;
}

cairo_surface_t *image_frame(ImgCache *img, double time_ms) {
    GifStream *g = img->gif;
    if (g && g->n_frames > 1) {
        int frame = 0;
        if (g->total_ms > 0) {
            int t = (int)time_ms % g->total_ms, acc = 0;
            for (int k = 0; k < g->n_frames; k++) {
                acc += g->delays[k];
                if (acc > t) { frame = k; break; }
            }
        }
        gif_show(img, frame);
    }
    return img->surface;
}
