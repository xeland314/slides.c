#ifndef PATHUTIL_H
#define PATHUTIL_H

#include <limits.h>
#include <stdlib.h>

/* Ruta real de un archivo o carpeta existente: absoluta, sin `..` y con los enlaces
 * resueltos (en Windows también las uniones de carpetas y los nombres cortos 8.3,
 * con '/' como separador y las mayúsculas del disco). `out` debe tener al menos
 * PATH_MAX bytes. Devuelve NULL si no existe o no se puede saber. */
char *path_real(const char *path, char *out);

#endif
