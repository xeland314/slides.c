#ifndef REMOTE_STATE_H
#define REMOTE_STATE_H

#include "../../slider.h"
#include "remote.h"

/* Respuestas del control remoto, comunes a todos los backends. */

/* Lo que está enseñando la ventana principal */
typedef struct {
    const char *mode;           /* "presenter", "picker" o "files" */
    const char *const *tabs;    /* archivos abiertos */
    int ntabs;
    Slider *s;                  /* presentación activa, o NULL */
    int current;
    int view_w, view_h;         /* tamaño con el que se ven las diapositivas */
} RemoteView;

/* Estado en JSON, con {"ok":false,"error":...} si err no es NULL. Si no cabe en
 * out, escribe un error que sí es JSON válido. */
void remote_status_json(const RemoteView *v, const char *root, const char *err, char *out, size_t n);

/* Responde a `preview` con la miniatura JPG en base64. Devuelve NULL si fue bien, o
 * el mensaje de error (entonces no ha respondido). */
const char *remote_preview(int client, const RemoteView *v, const RemoteCmd *rc);

#endif
