#ifndef IMAGE_CACHE_H
#define IMAGE_CACHE_H

#include <cairo/cairo.h>

/* Cache de imágenes para no recargarlas en cada dibujo. De los GIF solo se
 * guarda el archivo comprimido y el fotograma actual. */

typedef struct GifStream GifStream;

typedef struct {
    char            *path;
    cairo_surface_t *surface;      /* imagen, o fotograma actual del GIF */
    GifStream       *gif;          /* NULL si es una imagen fija */
    unsigned long    last_access;  /* LRU (contador monótono) */
} ImgCache;

/* Devuelve la imagen o NULL si no se pudo cargar */
ImgCache        *get_image_cache(const char *path);
/* Superficie que toca en time_ms. Sigue siendo de la cache: puede cambiar de
 * contenido en la siguiente llamada. */
cairo_surface_t *image_frame(ImgCache *img, double time_ms);
int              image_is_animated(const ImgCache *img);
void             img_cache_free_all(void);

#endif
