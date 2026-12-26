#include "remote_state.h"
#include "../core/internal.h"
#include "pathutil.h"
#include "presenter.h"
#include <glib.h>
#include <stdio.h>
#include <string.h>

static const char *base_name(const char *p) {
    const char *s = strrchr(p, '/');
#ifdef _WIN32
    const char *b = strrchr(p, '\\');
    if (b && (!s || b > s)) s = b;
#endif
    return s ? s + 1 : p;
}

// Texto del primer título de la diapositiva, sin marcas de énfasis
static void slide_heading(const Slide *sl, char *out, size_t n) {
    out[0] = '\0';
    for (int i = 0; i < sl->nlines; i++) {
        LineType ty = sl->lines[i].type;
        if (ty >= LINE_TITLE && ty <= LINE_H6) {
            // Quita énfasis y deja solo el texto de los enlaces [texto](url)
            size_t o = 0;
            for (const char *p = sl->lines[i].text; *p && o + 1 < n; p++) {
                if (*p == '*' || *p == '`' || *p == '_' || *p == '[')
                    continue;
                if (*p == ']' && p[1] == '(') {
                    const char *close = strchr(p, ')');
                    if (close) {
                        p = close;
                        continue;
                    }
                }
                out[o++] = *p;
            }
            out[o] = '\0';
            return;
        }
    }
}

void remote_status_json(const RemoteView *v, const char *root, const char *err, char *out, size_t n) {
    size_t o = 0;
    char real[PATH_MAX];
#define PUT(...) do { if (o < n) o += (size_t)snprintf(out + o, n - o, __VA_ARGS__); } while (0)
#define PUTSTR(str) do { if (o < n) o += remote_json_str(out + o, n - o, (str)); } while (0)
    if (err) {
        PUT("{\"ok\":false,\"error\":");
        PUTSTR(err);
        PUT(",");
    } else {
        PUT("{\"ok\":true,");
    }
    PUT("\"root\":");
    PUTSTR(root);
    PUT(",\"mode\":\"%s\",\"tabs\":[", v->mode);
    for (int i = 0; i < v->ntabs; i++) {
        if (i) PUT(",");
        PUTSTR(path_real(v->tabs[i], real) ? real : v->tabs[i]);
    }
    PUT("]");
    Slider *s = v->s;
    if (s) {
        int cnt = slider_get_count(s), cur = v->current;
        const char *fp = path_real(s->filepath, real) ? real : s->filepath;
        const char *notes = "";
        char heading[256] = "";
        if (cur >= 0 && cur < cnt) {
            slide_heading(&s->slides[cur], heading, sizeof(heading));
            if (s->slides[cur].notes) notes = s->slides[cur].notes;
        }
        PUT(",\"file\":");
        PUTSTR(fp);
        PUT(",\"name\":");
        PUTSTR(base_name(fp));
        PUT(",\"slide\":%d,\"count\":%d,\"step\":%d,\"steps\":%d,\"rev\":%u,\"title\":",
            cur, cnt, slider_step(s, cur), slider_steps(s, cur), presenter_rev(s, v->view_w, v->view_h));
        PUTSTR(heading);
        PUT(",\"notes\":");
        PUTSTR(notes);
    } else {
        PUT(",\"file\":null,\"slide\":0,\"count\":0");
    }
    PUT("}");
#undef PUT
#undef PUTSTR
    if (o >= n && n > 2) /* truncado: al menos JSON válido */
        snprintf(out, n, "{\"ok\":false,\"error\":\"respuesta demasiado grande\"}");
}

const char *remote_preview(int client, const RemoteView *v, const RemoteCmd *rc) {
    if (!v->s) return "no hay ninguna presentación abierta";
    if (rc->arg >= slider_get_count(v->s)) return "esa diapositiva no existe";
    unsigned char *jpg;
    size_t len = slider_preview_step_jpg(v->s, rc->arg, rc->step, v->view_w, v->view_h, rc->width, 80, &jpg);
    if (!len) return "no se pudo dibujar la miniatura";
    gchar *b64 = g_base64_encode(jpg, len);
    free(jpg);
    gchar *json = g_strdup_printf("{\"ok\":true,\"slide\":%d,\"rev\":%u,\"jpg\":\"%s\"}",
                                  rc->arg, presenter_rev(v->s, v->view_w, v->view_h), b64);
    remote_reply(client, json);
    g_free(json);
    g_free(b64);
    return NULL;
}
