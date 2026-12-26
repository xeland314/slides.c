#include "remote.h"
#include "pathutil.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#ifdef _WIN32
#include <winsock2.h>
#include <afunix.h>
#include <windows.h>
#include <aclapi.h>
#include <sddl.h>
#define MSG_NOSIGNAL 0
#else
#include <errno.h>
#include <fcntl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/un.h>
#include <unistd.h>
#endif

#define REMOTE_LINE_MAX 4096
#define REMOTE_IO_TIMEOUT_MS 300

size_t remote_json_str(char *out, size_t n, const char *s) {
    size_t o = 0;
    if (n < 3) {
        if (n) out[0] = '\0';
        return 0;
    }
    out[o++] = '"';
    for (const unsigned char *p = (const unsigned char *)(s ? s : ""); *p; p++) {
        char esc[8];
        const char *add;
        if (*p == '"') add = "\\\"";
        else if (*p == '\\') add = "\\\\";
        else if (*p == '\n') add = "\\n";
        else if (*p == '\r') add = "\\r";
        else if (*p == '\t') add = "\\t";
        else if (*p < 0x20) {
            snprintf(esc, sizeof(esc), "\\u%04x", *p);
            add = esc;
        } else {
            esc[0] = (char)*p;
            esc[1] = '\0';
            add = esc;
        }
        size_t len = strlen(add);
        if (o + len + 2 > n) break; /* deja sitio para '"' y '\0' */
        memcpy(out + o, add, len);
        o += len;
    }
    out[o++] = '"';
    out[o] = '\0';
    return o;
}

static int has_md_ext(const char *p) {
    const char *dot = strrchr(p, '.');
    const char *slash = strrchr(p, '/');
    if (!dot || (slash && dot < slash)) return 0;
    return strcasecmp(dot, ".md") == 0 || strcasecmp(dot, ".markdown") == 0;
}

/* 1 si real está dentro de root. Ambas salen de path_real(), que en Windows da las
 * mayúsculas del disco: comparar exacto es correcto también allí (y necesario en
 * carpetas que las distinguen, donde "Charlas" y "charlas" son dos). */
static int inside_root(const char *real, const char *root) {
    size_t n = strlen(root);
    if (n == 0) return 0;
    if (strncmp(real, root, n) != 0) return 0;
    if (root[n - 1] == '/') return 1; /* root == "/" */
    return real[n] == '/';
}

RemoteCmdKind remote_parse(const char *line, const char *root, RemoteCmd *cmd) {
    memset(cmd, 0, sizeof(*cmd));
    cmd->kind = RC_INVALID;
    cmd->error = "comando desconocido";
    if (!line) return cmd->kind;

    while (*line == ' ' || *line == '\t') line++;
    char verb[16];
    size_t v = 0;
    while (line[v] && !isspace((unsigned char)line[v]) && v < sizeof(verb) - 1) {
        verb[v] = line[v];
        v++;
    }
    verb[v] = '\0';
    const char *arg = line + v;
    while (*arg == ' ' || *arg == '\t') arg++;
    /* Quita el salto de línea y espacios finales del argumento */
    char argbuf[PATH_MAX];
    snprintf(argbuf, sizeof(argbuf), "%s", arg);
    size_t al = strlen(argbuf);
    while (al > 0 && (argbuf[al - 1] == '\n' || argbuf[al - 1] == '\r' ||
                      argbuf[al - 1] == ' ' || argbuf[al - 1] == '\t'))
        argbuf[--al] = '\0';

    if (strcmp(verb, "status") == 0) cmd->kind = RC_STATUS;
    else if (strcmp(verb, "next") == 0) cmd->kind = RC_NEXT;
    else if (strcmp(verb, "prev") == 0) cmd->kind = RC_PREV;
    else if (strcmp(verb, "first") == 0) cmd->kind = RC_FIRST;
    else if (strcmp(verb, "last") == 0) cmd->kind = RC_LAST;
    else if (strcmp(verb, "goto") == 0) {
        char *end = NULL;
        long n = strtol(argbuf, &end, 10);
        if (al == 0 || !end || *end != '\0' || n < 0 || n > 1000000) {
            cmd->error = "goto espera un número de diapositiva (0-index)";
            return cmd->kind;
        }
        cmd->arg = (int)n;
        cmd->kind = RC_GOTO;
    } else if (strcmp(verb, "preview") == 0) {
        int slide, width, step = -1, used = 0, used3 = 0;
        int got = sscanf(argbuf, "%7d %7d%n %7d%n", &slide, &width, &used, &step, &used3);
        if (got == 3) used = used3;
        if (got < 2 || argbuf[used] != '\0' || slide < 0 || width <= 0 || (got == 3 && step < 0)) {
            cmd->error = "preview espera una diapositiva (0-index), un ancho en px y, opcional, una parte";
            return cmd->kind;
        }
        if (width < REMOTE_PREVIEW_MIN) width = REMOTE_PREVIEW_MIN;
        if (width > REMOTE_PREVIEW_MAX) width = REMOTE_PREVIEW_MAX;
        cmd->arg = slide;
        cmd->width = width;
        cmd->step = step;
        cmd->kind = RC_PREVIEW;
    } else if (strcmp(verb, "open") == 0) {
        if (al == 0) {
            cmd->error = "open espera una ruta";
            return cmd->kind;
        }
        char real[PATH_MAX];
        if (!path_real(argbuf, real)) {
            cmd->error = "el archivo no existe";
            return cmd->kind;
        }
        if (!root || !inside_root(real, root)) {
            cmd->error = "la ruta está fuera de la carpeta abierta";
            return cmd->kind;
        }
#ifdef _WIN32
        /* "notas.txt:x.md" es un flujo oculto de notas.txt, no un Markdown */
        if (strchr(real[1] == ':' ? real + 2 : real, ':')) {
            cmd->error = "ruta inválida";
            return cmd->kind;
        }
#endif
        if (!has_md_ext(real)) {
            cmd->error = "solo se pueden abrir archivos .md o .markdown";
            return cmd->kind;
        }
        snprintf(cmd->path, sizeof(cmd->path), "%s", real);
        cmd->kind = RC_OPEN;
    }
    if (cmd->kind != RC_INVALID) cmd->error = NULL;
    return cmd->kind;
}

/* ── Canal: lo único que cambia entre POSIX y Windows ─────────────────────────── */

#ifndef _WIN32

void remote_default_path(char *out, size_t n) {
    const char *rt = getenv("XDG_RUNTIME_DIR");
    if (rt && rt[0])
        snprintf(out, n, "%s/c-slides.sock", rt);
    else
        snprintf(out, n, "/tmp/c-slides-%u.sock", (unsigned)getuid());
}

/* Escucha en r->sock_path, solo para el usuario dueño. Devuelve 0 si fue bien. */
static int channel_listen(Remote *r) {
    struct sockaddr_un addr;
    memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    snprintf(addr.sun_path, sizeof(addr.sun_path), "%s", r->sock_path);

    /* ¿Socket antiguo? Si alguien responde, hay otra instancia: no lo pisamos */
    struct stat st;
    if (lstat(r->sock_path, &st) == 0) {
        if (!S_ISSOCK(st.st_mode)) {
            fprintf(stderr, "[remote] %s existe y no es un socket\n", r->sock_path);
            return -1;
        }
        int probe = socket(AF_UNIX, SOCK_STREAM, 0);
        if (probe >= 0) {
            int busy = connect(probe, (struct sockaddr *)&addr, sizeof(addr)) == 0;
            close(probe);
            if (busy) {
                fprintf(stderr, "[remote] Ya hay otra instancia escuchando en %s\n", r->sock_path);
                return -1;
            }
        }
        unlink(r->sock_path);
    }

    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) {
        perror("[remote] socket");
        return -1;
    }
    /* Solo el usuario dueño puede conectarse */
    mode_t old = umask(0177);
    int rc = bind(fd, (struct sockaddr *)&addr, sizeof(addr));
    umask(old);
    if (rc != 0 || listen(fd, 8) != 0) {
        perror("[remote] bind/listen");
        close(fd);
        return -1;
    }
    int fl = fcntl(fd, F_GETFL, 0);
    fcntl(fd, F_SETFL, fl | O_NONBLOCK);
    fcntl(fd, F_SETFD, FD_CLOEXEC);
    r->fd = fd;
    return 0;
}

static void channel_unlink(const char *path) { unlink(path); }
static void sock_close(int fd) { close(fd); }

/* Siguiente conexión pendiente, o -1. El cliente es local, pero uno lento no debe
 * congelar la ventana: lee y escribe con límite de tiempo. */
static int sock_accept(int fd) {
    int c;
    do c = accept(fd, NULL, NULL);
    while (c < 0 && errno == EINTR);
    if (c < 0) return -1; /* EAGAIN: nada pendiente */
    fcntl(c, F_SETFD, FD_CLOEXEC);
    struct timeval tv = {0, REMOTE_IO_TIMEOUT_MS * 1000};
    setsockopt(c, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    setsockopt(c, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
    return c;
}

#else /* _WIN32: también son sockets Unix, desde Windows 10 1803 */

/* Los SOCKET de Windows caben en 32 bits: Remote.fd los guarda como int */

void remote_default_path(char *out, size_t n) {
    const char *dir = getenv("LOCALAPPDATA");
    snprintf(out, n, "%s\\c-slides\\c-slides.sock", dir ? dir : ".");
}

static void channel_unlink(const char *path) { DeleteFileA(path); }
static void sock_close(int fd) { closesocket((SOCKET)fd); }

static int win_fail(const char *what, unsigned long code) {
    fprintf(stderr, "[remote] %s: error %lu de Windows\n", what, code);
    return -1;
}

/* El equivalente a 0600: solo el usuario actual, sin heredar los permisos de la
 * carpeta. Conectarse exige poder escribir en el archivo del socket. */
static int only_owner(const char *path) {
    HANDLE token = NULL, h = INVALID_HANDLE_VALUE;
    union { TOKEN_USER user; char bytes[sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE]; } u;
    char *sid = NULL, sddl[256];
    PSECURITY_DESCRIPTOR sd = NULL;
    PACL dacl = NULL;
    BOOL present = FALSE, defaulted;
    DWORD n, err = ERROR_ACCESS_DENIED;
    if (OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token) &&
        GetTokenInformation(token, TokenUser, &u, sizeof(u), &n) &&
        ConvertSidToStringSidA(u.user.User.Sid, &sid)) {
        snprintf(sddl, sizeof(sddl), "D:P(A;;FA;;;%s)", sid);
        /* OPEN_REPARSE_POINT: abre el propio socket, que no es un archivo normal */
        h = CreateFileA(path, READ_CONTROL | WRITE_DAC, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                        NULL, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS, NULL);
        if (h != INVALID_HANDLE_VALUE &&
            ConvertStringSecurityDescriptorToSecurityDescriptorA(sddl, SDDL_REVISION_1, &sd, NULL) &&
            GetSecurityDescriptorDacl(sd, &present, &dacl, &defaulted) && present && dacl)
            err = SetSecurityInfo(h, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION,
                                  NULL, NULL, dacl, NULL);
        else
            err = GetLastError();
    } else {
        err = GetLastError();
    }
    if (sd) LocalFree(sd);
    if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
    if (sid) LocalFree(sid);
    if (token) CloseHandle(token);
    return err == ERROR_SUCCESS ? 0 : win_fail("No se pudo proteger el socket", err);
}

/* Escucha en r->sock_path, solo para el usuario dueño. Devuelve 0 si fue bien. */
static int channel_listen(Remote *r) {
    /* El protocolo va en UTF-8 y las rutas en la página de códigos del proceso */
    if (GetACP() != CP_UTF8) {
        fprintf(stderr, "[remote] El control remoto necesita Windows 10 1903 o posterior\n");
        return -1;
    }
    static int started = 0;
    WSADATA wsa;
    if (!started && WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return win_fail("WSAStartup", GetLastError());
    started = 1;

    char def[PATH_MAX];
    remote_default_path(def, sizeof(def));
    if (strcmp(def, r->sock_path) == 0) {   /* la carpeta por defecto puede no existir aún */
        *strrchr(def, '\\') = '\0';
        CreateDirectoryA(def, NULL);
    }

    struct sockaddr_un addr;
    memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    snprintf(addr.sun_path, sizeof(addr.sun_path), "%s", r->sock_path);

    /* ¿Socket antiguo? Si alguien responde, hay otra instancia: no lo pisamos */
    WIN32_FIND_DATAA fd;
    HANDLE f = FindFirstFileA(r->sock_path, &fd);
    if (f != INVALID_HANDLE_VALUE) {
        FindClose(f);
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) || fd.dwReserved0 != IO_REPARSE_TAG_AF_UNIX) {
            fprintf(stderr, "[remote] %s existe y no es un socket\n", r->sock_path);
            return -1;
        }
        SOCKET probe = socket(AF_UNIX, SOCK_STREAM, 0);
        if (probe != INVALID_SOCKET) {
            int busy = connect(probe, (struct sockaddr *)&addr, sizeof(addr)) == 0;
            closesocket(probe);
            if (busy) {
                fprintf(stderr, "[remote] Ya hay otra instancia escuchando en %s\n", r->sock_path);
                return -1;
            }
        }
        DeleteFileA(r->sock_path);
    }

    SOCKET s = socket(AF_UNIX, SOCK_STREAM, 0);
    if (s == INVALID_SOCKET) return win_fail("socket", WSAGetLastError());
    SetHandleInformation((HANDLE)s, HANDLE_FLAG_INHERIT, 0);
    if (bind(s, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
        win_fail("bind", WSAGetLastError());
        closesocket(s);
        return -1;
    }
    /* Los permisos, antes de escuchar: hasta entonces nadie puede conectarse */
    u_long nonblock = 1;
    int rc = only_owner(r->sock_path);
    if (rc == 0 && (listen(s, 8) != 0 || ioctlsocket(s, FIONBIO, &nonblock) != 0))
        rc = win_fail("listen", WSAGetLastError());
    if (rc != 0) {
        closesocket(s);
        DeleteFileA(r->sock_path);
        return -1;
    }
    r->fd = (int)s;
    return 0;
}

/* Siguiente conexión pendiente, o -1. El cliente es local, pero uno lento no debe
 * congelar la ventana: lee y escribe con límite de tiempo. */
static int sock_accept(int fd) {
    SOCKET c = accept((SOCKET)fd, NULL, NULL);
    if (c == INVALID_SOCKET) return -1;
    u_long nonblock = 0;    /* hereda el modo del socket de escucha */
    ioctlsocket(c, FIONBIO, &nonblock);
    DWORD ms = REMOTE_IO_TIMEOUT_MS;
    setsockopt(c, SOL_SOCKET, SO_RCVTIMEO, (const char *)&ms, sizeof(ms));
    setsockopt(c, SOL_SOCKET, SO_SNDTIMEO, (const char *)&ms, sizeof(ms));
    return (int)c;
}

#endif

/* ── Común ─────────────────────────────────────────────────────────────────────── */

int remote_open(Remote *r, const char *sock_path, const char *root) {
    memset(r, 0, sizeof(*r));
    r->fd = -1;
    if (!root || !path_real(root, r->root)) {
        fprintf(stderr, "[remote] Carpeta raíz inválida: %s\n", root ? root : "(null)");
        return -1;
    }
    if (sock_path && sock_path[0]) {
        if (strlen(sock_path) >= sizeof(r->sock_path)) {
            fprintf(stderr, "[remote] Ruta de socket demasiado larga\n");
            return -1;
        }
        snprintf(r->sock_path, sizeof(r->sock_path), "%s", sock_path);
    } else {
        remote_default_path(r->sock_path, sizeof(r->sock_path));
    }
    if (channel_listen(r) != 0) return -1;
    fprintf(stderr, "[remote] Escuchando en %s (carpeta: %s)\n", r->sock_path, r->root);
    return 0;
}

void remote_close(Remote *r) {
    if (r->fd >= 0) {
        sock_close(r->fd);
        channel_unlink(r->sock_path);
    }
    r->fd = -1;
}

int remote_accept(Remote *r, RemoteCmd *cmd) {
    if (r->fd < 0) return -1;
    for (;;) {
        int c = sock_accept(r->fd);
        if (c < 0) return -1;

        char line[REMOTE_LINE_MAX];
        size_t len = 0;
        while (len < sizeof(line) - 1) {
            ssize_t k = recv(c, line + len, sizeof(line) - 1 - len, 0);
            if (k <= 0) break;
            len += (size_t)k;
            if (memchr(line, '\n', len)) break;
        }
        line[len] = '\0';
        char *nl = strchr(line, '\n');
        if (nl) *nl = '\0';
        if (len == 0) {
            sock_close(c);
            continue;
        }
        remote_parse(line, r->root, cmd);
        return c;
    }
}

void remote_reply(int client, const char *json_line) {
    if (client < 0) return;
    size_t len = strlen(json_line);
    size_t off = 0;
    while (off < len) {
        ssize_t k = send(client, json_line + off, len - off, MSG_NOSIGNAL);
        if (k <= 0) break;
        off += (size_t)k;
    }
    send(client, "\n", 1, MSG_NOSIGNAL);
    sock_close(client);
}
