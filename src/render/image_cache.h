#ifndef IMAGE_CACHE_H
#define IMAGE_CACHE_H

#include <cairo/cairo.h>

/* Cache de imágenes para no recargarlas en cada dibujo. De los GIF solo se
 * guarda el archivo comprimido y el fotograma actual. Cada imagen recuerda qué
 * presentaciones la han dibujado y se libera cuando no queda ninguna. */

typedef struct GifStream GifStream;

typedef struct {
    char            *path;
    cairo_surface_t *surface;      /* imagen, o fotograma actual del GIF */
    GifStream       *gif;          /* NULL si es una imagen fija */
    const void     **owners;       /* presentaciones que la usan */
    int              n_owners;
    long long        mtime;
    unsigned long    last_access;  /* LRU (contador monótono) */
} ImgCache;

/* Devuelve la imagen o NULL si no se pudo cargar. owner es la presentación que
 * la pide; debe llamar a image_cache_release antes de desaparecer. */
ImgCache        *get_image_cache(const char *path, const void *owner);
/* Superficie que toca en time_ms. Sigue siendo de la cache: puede cambiar de
 * contenido en la siguiente llamada. */
cairo_surface_t *image_frame(ImgCache *img, double time_ms);
int              image_is_animated(const ImgCache *img);
void             image_cache_release(const void *owner);

#endif
