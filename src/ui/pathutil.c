#include "pathutil.h"

#ifndef _WIN32

char *path_real(const char *path, char *out) {
    return realpath(path, out);
}

#else

#include <string.h>
#include <wchar.h>
#include <windows.h>

/* Las rutas van en la página de códigos del proceso, como en fopen(): UTF-8 en
 * slides.exe (lo pide su manifiesto, desde Windows 10 1903). */
char *path_real(const char *path, char *out) {
    wchar_t in[PATH_MAX], real[PATH_MAX + 8];
    if (!MultiByteToWideChar(CP_ACP, MB_ERR_INVALID_CHARS, path, -1, in, PATH_MAX)) return NULL;

    /* Sin permisos de lectura: basta para preguntar por el nombre. El indicador
     * BACKUP_SEMANTICS permite abrir carpetas. */
    HANDLE h = CreateFileW(in, 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
    if (h == INVALID_HANDLE_VALUE) return NULL;
    DWORD n = GetFinalPathNameByHandleW(h, real, PATH_MAX + 8, FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
    CloseHandle(h);
    if (n == 0 || n >= PATH_MAX + 8) return NULL;

    /* \\?\C:\x -> C:\x   \\?\UNC\servidor\x -> \\servidor\x */
    wchar_t *r = real;
    if (wcsncmp(r, L"\\\\?\\UNC\\", 8) == 0) {
        r += 6;
        r[0] = L'\\';
    } else if (wcsncmp(r, L"\\\\?\\", 4) == 0) {
        r += 4;
    }
    for (wchar_t *p = r; *p; p++)
        if (*p == L'\\') *p = L'/';

    /* Un nombre que no se puede escribir en esta página de códigos no vale: con un
     * sustituto señalaría a otro archivo. En UTF-8 no puede ocurrir. */
    BOOL lossy = FALSE;
    int utf8 = GetACP() == CP_UTF8;
    if (!WideCharToMultiByte(CP_ACP, utf8 ? 0 : WC_NO_BEST_FIT_CHARS, r, -1, out, PATH_MAX,
                             NULL, utf8 ? NULL : &lossy) || lossy)
        return NULL;
    return out;
}

#endif
