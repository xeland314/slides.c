#ifndef REMOTE_H
#define REMOTE_H

#include <limits.h>
#include <stddef.h>

/* Control remoto local (--remote): un socket Unix con un protocolo de una línea
 * por conexión. El puente (remote/server, en Go) lo traduce a HTTP para el móvil.
 *
 *   status          → estado actual en JSON
 *   next | prev | first | last
 *   goto N          → diapositiva N (0-index)
 *   open RUTA       → abre RUTA (.md/.markdown dentro de la carpeta raíz)
 *   preview N W [P] → JPG de la diapositiva N (0-index) con W px de ancho, en
 *                     base64; completa o, con P, tras P pausas: {"ok":true,"slide":N,"rev":R,"jpg":"..."}
 *
 * `rev` cambia cuando cambia el aspecto de la presentación (archivo, recarga,
 * tema...): sirve para saber si una miniatura guardada sigue siendo válida.
 *
 * En una diapositiva con <!-- pause -->, next y prev pasan antes por sus partes:
 * el estado da `step` (pausas ya pasadas) y `steps` (pausas en total).
 *
 * Toda respuesta es una sola línea JSON: {"ok":true,...} o {"ok":false,"error":"..."}.
 * En Windows también es un socket Unix; necesita Windows 10 1903 o posterior. */

#define REMOTE_PREVIEW_MIN 80
#define REMOTE_PREVIEW_MAX 1280

typedef enum {
    RC_INVALID = 0,
    RC_STATUS,
    RC_NEXT,
    RC_PREV,
    RC_FIRST,
    RC_LAST,
    RC_GOTO,
    RC_OPEN,
    RC_PREVIEW,
} RemoteCmdKind;

typedef struct {
    RemoteCmdKind kind;
    int  arg;                 /* RC_GOTO, RC_PREVIEW: diapositiva */
    int  width;               /* RC_PREVIEW: ancho en px, ya limitado */
    int  step;                /* RC_PREVIEW: pausas ya pasadas; -1 = completa */
    char path[PATH_MAX];      /* RC_OPEN: ruta real ya validada */
    const char *error;        /* RC_INVALID: motivo */
} RemoteCmd;

typedef struct {
    int  fd;                  /* socket de escucha, -1 si desactivado */
    char sock_path[108];
    char root[PATH_MAX];      /* carpeta raíz permitida (ruta real) */
} Remote;

/* Ruta por defecto: $XDG_RUNTIME_DIR/c-slides.sock o /tmp/c-slides-<uid>.sock; en
 * Windows, %LOCALAPPDATA%\c-slides\c-slides.sock */
void remote_default_path(char *out, size_t n);

/* Abre el socket. sock_path NULL = ruta por defecto. root debe existir.
 * Devuelve 0 si escucha, -1 si falla (mensaje en stderr). */
int  remote_open(Remote *r, const char *sock_path, const char *root);
void remote_close(Remote *r);

/* Interpreta una línea de comando. Valida que la ruta de `open` exista, sea un
 * .md/.markdown y esté dentro de root. Devuelve cmd->kind. */
RemoteCmdKind remote_parse(const char *line, const char *root, RemoteCmd *cmd);

/* Acepta una conexión pendiente (no bloquea) y lee su comando. Devuelve el fd del
 * cliente (>= 0) con *cmd relleno, o -1 si no había nada. El llamador ejecuta el
 * comando y responde con remote_reply(), que cierra la conexión. */
int  remote_accept(Remote *r, RemoteCmd *cmd);
void remote_reply(int client, const char *json_line);

/* Escribe s como cadena JSON (con comillas) en out; devuelve los bytes escritos. */
size_t remote_json_str(char *out, size_t n, const char *s);

#endif
