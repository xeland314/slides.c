#ifndef PATHUTIL_H
#define PATHUTIL_H

#include <limits.h>
#include <stdlib.h>

#ifdef _WIN32
#include <io.h>
#endif

/* Ruta absoluta y normalizada de un archivo o carpeta existente. `out` debe
 * tener al menos PATH_MAX bytes. Devuelve NULL si no existe.
 * MinGW no trae realpath: se usa _fullpath, con '/' como separador. */
static inline char *path_real(const char *path, char *out) {
#ifdef _WIN32
    if (!_fullpath(out, path, PATH_MAX) || _access(out, 0) != 0) return NULL;
    for (char *p = out; *p; p++)
        if (*p == '\\') *p = '/';
    return out;
#else
    return realpath(path, out);
#endif
}

#endif
