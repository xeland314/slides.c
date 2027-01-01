#include "../../slider.h"
#include "internal.h"
#include "../render/render_util.h"
#include "../render/image_cache.h"
#include "../render/render_transition.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <stddef.h>

// Trim in-place (modifica el buffer)
static char *trim(char *s) {
    while (*s == ' ' || *s == '\t') s++;
    char *end = s + strlen(s) - 1;
    while (end > s && (*end == ' ' || *end == '\t' ||
                       *end == '\r' || *end == '\n'))
        *end-- = '\0';
    return s;
}

// Parsea "| A | B | C |" → cols[] y devuelve ncols
static int parse_table_row(const char *line, char cols[][256], int max_cols) {
    int n = 0;
    const char *p = line;
    while (*p && n < max_cols) {
        // Avanzar hasta '|'
        while (*p && *p != '|') p++;
        if (!*p) break;
        p++; // saltar '|'
        // Leer hasta el siguiente '|'
        const char *start = p;
        while (*p && *p != '|') p++;
        // Copiar y trim
        int len = (int)(p - start);
        if (len >= 255) len = 255;
        strncpy(cols[n], start, len);
        cols[n][len] = '\0';
        char *t = trim(cols[n]);
        if (t != cols[n]) memmove(cols[n], t, strlen(t) + 1);
        // Ignorar columnas vacías al inicio/final (artefactos del '|' externo)
        if (strlen(cols[n]) > 0) n++;
    }
    return n;
}

static int is_table_sep2(const char *line) {
    // Toda la línea compuesta de |, -, :, espacio
    const char *p = line;
    int has_dash = 0;
    for (; *p; p++) {
        if (*p == '-') has_dash = 1;
        else if (*p != '|' && *p != ':' && *p != ' ' && *p != '\t')
            return 0;
    }
    return has_dash;
}

// Marca de lista sin su '.' o ')': número, una letra o un romano corto (iv, XII).
// Otras palabras cortas no lo son: "Sr. García" es un párrafo.
static int is_list_marker(const char *s, size_t n) {
    if (n == 0 || n > 3) return 0;
    if (strspn(s, "0123456789") >= n || strspn(s, "ivxIVX") >= n) return 1;
    return n == 1 && ((*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z'));
}

void parse_line(const char *raw, ParsedLine *out) {
    char buf[MAX_LINE_LEN];
    strncpy(buf, raw, MAX_LINE_LEN - 1);
    buf[MAX_LINE_LEN - 1] = '\0';
    // Quitar \r\n
    char *p = buf + strlen(buf) - 1;
    while (p >= buf && (*p == '\r' || *p == '\n')) *p-- = '\0';

    out->ncols = 0;
    out->cols = NULL;
    out->img_cfg = NULL;
    out->alt[0] = '\0';

    // Línea vacía
    char *s = buf;
    while (*s == ' ' || *s == '\t') s++;
    if (*s == '\0') { out->type = LINE_EMPTY; out->text[0] = '\0'; return; }

    // Títulos: ###### … # (orden descendente para evitar falsos positivos)
    if (strncmp(s, "###### ", 7) == 0) {
        out->type = LINE_H6;
        strncpy(out->text, s + 7, MAX_LINE_LEN - 1);
        return;
    }
    if (strncmp(s, "##### ", 6) == 0) {
        out->type = LINE_H5;
        strncpy(out->text, s + 6, MAX_LINE_LEN - 1);
        return;
    }
    if (strncmp(s, "#### ", 5) == 0) {
        out->type = LINE_H4;
        strncpy(out->text, s + 5, MAX_LINE_LEN - 1);
        return;
    }
    if (strncmp(s, "### ", 4) == 0) {
        out->type = LINE_H3;
        strncpy(out->text, s + 4, MAX_LINE_LEN - 1);
        return;
    }
    if (strncmp(s, "## ", 3) == 0) {
        out->type = LINE_SUBTITLE;
        strncpy(out->text, s + 3, MAX_LINE_LEN - 1);
        return;
    }
    if (strncmp(s, "# ", 2) == 0) {
        out->type = LINE_TITLE;
        strncpy(out->text, s + 2, MAX_LINE_LEN - 1);
        return;
    }
    // Blockquote
    if (strncmp(s, "> ", 2) == 0) {
        out->type = LINE_BLOCKQUOTE;
        strncpy(out->text, s + 2, MAX_LINE_LEN - 1);
        return;
    }
    // Imagen
    if (s[0] == '!') {
        out->type = LINE_IMAGE;
        strncpy(out->text, s + 1, MAX_LINE_LEN - 1);
        // Soportamos tanto !ruta.png como ![alt](ruta.png "título opcional")
        char *mid = s[1] == '[' ? strstr(s, "](") : NULL;
        if (mid) {
            char *url = mid + 2, *end = url;
            for (int depth = 0; *end; end++) {      // admite paréntesis en la ruta
                if (*end == '(') depth++;
                else if (*end == ')' && depth-- == 0) break;
            }
            if (*end) {
                snprintf(out->alt, sizeof(out->alt), "%.*s", (int)(mid - s - 2), s + 2);
                *end = '\0';
                char *title = strstr(url, " \"");
                if (title) *title = '\0';
                strncpy(out->text, trim(url), MAX_LINE_LEN - 1);
            }
        }
        return;
    }
    // Tabla separadora
    if (s[0] == '|' && is_table_sep2(s)) {
        out->type = LINE_TABLE_SEP;
        out->text[0] = '\0';
        return;
    }
    // Tabla fila
    if (s[0] == '|') {
        out->type = LINE_TABLE_ROW;
        strncpy(out->text, s, MAX_LINE_LEN - 1);
        char tmp[MAX_COLS][256];
        memset(tmp, 0, sizeof(tmp));
        int n = parse_table_row(s, tmp, MAX_COLS);
        if (n > 0) {
            out->cols = malloc(n * sizeof(char[256]));
            if (out->cols) memcpy(out->cols, tmp, n * sizeof(char[256]));
        }
        out->ncols = n;
        return;
    }
    // Checkbox (Task List)
    if (strncmp(s, "- [ ] ", 6) == 0) {
        out->type = LINE_TASK_UNCHECKED;
        strncpy(out->text, s + 6, MAX_LINE_LEN - 1);
        return;
    }
    if (strncmp(s, "- [x] ", 6) == 0 || strncmp(s, "- [X] ", 6) == 0) {
        out->type = LINE_TASK_CHECKED;
        strncpy(out->text, s + 6, MAX_LINE_LEN - 1);
        return;
    }

    // Listas numeradas/letras: (1. a) i. etc)
    char *dot = strpbrk(s, ".)");
    if (dot && is_list_marker(s, dot - s) && (dot[1] == ' ' || dot[1] == '\t')) {
        out->type = LINE_NUM_LIST;
        size_t marker_len = dot - s + 1;
        memcpy(out->marker, s, marker_len);
        out->marker[marker_len] = '\0';
        strncpy(out->text, trim(dot + 1), MAX_LINE_LEN - 1);
        return;
    }

    // Viñeta; con sangría de dos espacios o más, o un tabulador, subviñeta
    if (strncmp(s, "- ", 2) == 0) {
        out->type = s - buf >= 2 || buf[0] == '\t' ? LINE_BULLET2 : LINE_BULLET1;
        strncpy(out->text, s + 2, MAX_LINE_LEN - 1);
        return;
    }
    // Párrafo normal
    out->type = LINE_BODY;
    strncpy(out->text, s, MAX_LINE_LEN - 1);
}

static void img_config_reset(ImageConfig *cfg) {
    cfg->opacity = 1.0;
    cfg->rotate = 0.0;
    cfg->active = 0;
    cfg->fit = IMG_FIT_NONE;
    cfg->width = -1;
    cfg->height = -1;
    cfg->width_unit = UNIT_UNSET;
    cfg->height_unit = UNIT_UNSET;
    cfg->radius = 0;
    cfg->align = IMG_ALIGN_CENTER;
    cfg->floating = IMG_FLOAT_NONE;
    cfg->show_caption = 0;
    cfg->caption = NULL;
}

// "0.4" o "40%" → 0.4, limitado a 0–1
static double parse_opacity(const char *val) {
    double v = atof(val);
    if (strchr(val, '%')) v /= 100.0;
    return v < 0.0 ? 0.0 : v > 1.0 ? 1.0 : v;
}

static int parse_img_config(const char *raw, ImageConfig *cfg) {
    // raw points right after "img:" — parse key=value pairs separated by commas
    const char *p = raw;
    while (*p == ' ') p++;
    while (*p && *p != '>' && *p != '-') {
        // Skip leading whitespace
        while (*p == ' ') p++;
        if (!*p || *p == '>' || *p == '-') break;

        // Read key
        char key[32];
        int ki = 0;
        while (*p && *p != '=' && *p != ',' && *p != ' ' && *p != '>' && ki < 31)
            key[ki++] = *p++;
        key[ki] = '\0';
        // Trim trailing spaces from key
        while (ki > 0 && key[ki-1] == ' ') key[--ki] = '\0';

        if (*p != '=') { // Malformed, skip to next comma
            while (*p && *p != ',') p++;
            if (*p == ',') p++;
            continue;
        }
        p++; // skip '='

        // Read value
        char val[64];
        int vi = 0;
        // Allow '-' as first char (negative numbers), then stop at '-' for HTML comment boundaries
        if (*p == '-') val[vi++] = *p++;
        while (*p && *p != ',' && *p != '>' && *p != '-' && *p != ' ' && vi < 63)
            val[vi++] = *p++;
        val[vi] = '\0';

        // Trim trailing spaces
        while (vi > 0 && val[vi-1] == ' ') val[--vi] = '\0';

        // Apply key=value
        if (strcmp(key, "fit") == 0) {
            if (strcmp(val, "cover") == 0) cfg->fit = IMG_FIT_COVER;
            else if (strcmp(val, "contain") == 0) cfg->fit = IMG_FIT_CONTAIN;
            else if (strcmp(val, "fill") == 0) cfg->fit = IMG_FIT_FILL;
            else if (strcmp(val, "background") == 0) cfg->fit = IMG_FIT_BACKGROUND;
            cfg->active = 1;
        } else if (strcmp(key, "width") == 0) {
            cfg->width = atoi(val);
            cfg->width_unit = strchr(val, '%') ? UNIT_PCT : UNIT_PX;
            cfg->active = 1;
        } else if (strcmp(key, "height") == 0) {
            cfg->height = atoi(val);
            cfg->height_unit = strchr(val, '%') ? UNIT_PCT : UNIT_PX;
            cfg->active = 1;
        } else if (strcmp(key, "opacity") == 0) {
            cfg->opacity = parse_opacity(val);
            cfg->active = 1;
        } else if (strcmp(key, "radius") == 0) {
            cfg->radius = atoi(val);
            if (cfg->radius < 0) cfg->radius = 0;
            cfg->active = 1;
        } else if (strcmp(key, "rotate") == 0) {
            cfg->rotate = atof(val);
            cfg->active = 1;
        } else if (strcmp(key, "align") == 0) {
            if (strcmp(val, "left") == 0) cfg->align = IMG_ALIGN_LEFT;
            else if (strcmp(val, "right") == 0) cfg->align = IMG_ALIGN_RIGHT;
            else cfg->align = IMG_ALIGN_CENTER;
            cfg->active = 1;
        } else if (strcmp(key, "caption") == 0) {
            cfg->show_caption = strcmp(val, "false") != 0 && strcmp(val, "no") != 0;
            cfg->active = 1;
        } else if (strcmp(key, "float") == 0) {
            if (strcmp(val, "left") == 0) cfg->floating = IMG_FLOAT_LEFT;
            else if (strcmp(val, "right") == 0) cfg->floating = IMG_FLOAT_RIGHT;
            else cfg->floating = IMG_FLOAT_NONE;
            cfg->active = 1;
        }

        // Skip commas
        while (*p == ' ' || *p == ',') p++;
    }
    return cfg->active;
}

static void theme_assign(Slider *s, const Theme *t);

// Quita las comillas dobles de un valor YAML ("valor" → valor)
static char *yaml_unquote(char *v) {
    if (v[0] != '"') return v;
    size_t len = strlen(v);
    if (len > 1 && v[len - 1] == '"') v[len - 1] = '\0';
    return v + 1;
}

static int file_exists(const char *path) {
    struct stat st;
    return stat(path, &st) == 0;
}

// Ruta de una imagen: relativa a la carpeta del .md y, si ahí no existe, a la
// carpeta actual (como en versiones anteriores). Si no existe en ninguna queda
// como se escribió, para que el aviso sea legible.
static void resolve_asset(const Slider *s, const char *ref, char *out, size_t n) {
    const char *base = s->filepath, *slash = strrchr(base, '/');
#ifdef _WIN32
    const char *back = strrchr(base, '\\');
    if (back && (!slash || back > slash)) slash = back;
    int absolute = ref[0] == '/' || ref[0] == '\\' || (ref[0] && ref[1] == ':');
#else
    int absolute = ref[0] == '/';
#endif
    snprintf(out, n, "%s", ref);
    if (!ref[0] || absolute || !slash) return;
    snprintf(out, n, "%.*s/%s", (int)(slash - base), base, ref);
    if (!file_exists(out)) snprintf(out, n, "%s", ref);
}

// Claves de primer nivel del frontmatter: cierran el bloque colors:
static int is_frontmatter_key(const char *key) {
    static const char *const keys[] = {
        "theme", "palette", "font", "font-family", "scale", "font-scale",
        "transition-ms", "autosplit", "colors", "logo", "logo-height",
        "background", "background-opacity",
    };
    for (size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); i++)
        if (strcmp(key, keys[i]) == 0) return 1;
    return 0;
}

// ── Auto-división de diapositivas ─────────────────────────────────────────────
// Solo se activa si el archivo no tiene separadores '---' fuera de bloques de código.

typedef struct {
    int      active;                       // 1 = auto-división aplicada
    int      count;                        // líneas no vacías en la diapositiva actual
    int      pending_break;                // línea vacía vista con count >= límite
    int      at_start;                     // diapositiva recién creada: descartar vacías
    int      has_heading;                  // hay un H1/H2 previo
    LineType last_type;                    // tipo de la última línea almacenada
    LineType last_content;                 // tipo de la última línea no vacía
    char     heading[MAX_LINE_LEN];        // texto del último H1/H2
    char     fence_lang[MAX_LINE_LEN];     // info del bloque ``` abierto
} AutoSplit;

// ── Memoria del modelo ────────────────────────────────────────────────────────

#define ARENA_BLOCK 4096

struct ArenaBlock {
    ArenaBlock *next;
    size_t used, cap;
    _Alignas(double) char data[];
};

static void *arena_alloc(Slider *s, size_t size, size_t align) {
    ArenaBlock *b = s->arena;
    size_t at = b ? (b->used + align - 1) & ~(align - 1) : 0;
    if (!b || at + size > b->cap) {
        size_t cap = ARENA_BLOCK - sizeof(ArenaBlock);
        if (cap < size) cap = size;
        b = malloc(sizeof(ArenaBlock) + cap);
        if (!b) return NULL;
        b->next = s->arena;
        b->cap = cap;
        s->arena = b;
        at = 0;
    }
    b->used = at + size;
    return b->data + at;
}

static const char *arena_str(Slider *s, const char *str) {
    if (!*str) return "";
    size_t n = strlen(str) + 1;
    char *p = arena_alloc(s, n, 1);
    return p ? memcpy(p, str, n) : "";
}

// Asegura que exista la diapositiva i (vacía). Invalida los punteros a Slide.
static int slides_reserve(Slider *s, int i) {
    if (i < s->cap_slides) return 1;
    int cap = s->cap_slides ? s->cap_slides * 2 : 8;
    Slide *p = realloc(s->slides, cap * sizeof(Slide));
    if (!p) return 0;
    memset(p + s->cap_slides, 0, (cap - s->cap_slides) * sizeof(Slide));
    s->slides = p;
    s->cap_slides = cap;
    return 1;
}

// Añade txt a las notas (o las sustituye si append es 0); do_trim recorta espacios.
static void notes_put(Slide *sl, const char *txt, int len, int append, int do_trim) {
    int cur = append && sl->notes ? (int)strlen(sl->notes) : 0;
    if (cur + len < MAX_NOTES_LEN) {
        char *p = realloc(sl->notes, cur + len + 1);
        if (!p) return;
        memcpy(p + cur, txt, len);
        p[cur + len] = '\0';
        sl->notes = p;
    }
    if (do_trim && sl->notes) {
        char *t = trim(sl->notes);
        if (t != sl->notes) memmove(sl->notes, t, strlen(t) + 1);
    }
}

static void parsedline_free(ParsedLine *ln) {
    free(ln->cols);
    ln->cols = NULL;
}

// Compacta ln en la arena y la añade a sl (libera ln). Devuelve 0 si no cabe.
static int slide_store(Slider *s, Slide *sl, ParsedLine *ln, AutoSplit *as) {
    if (sl->nlines >= MAX_LINES) {
        parsedline_free(ln);
        return 0;
    }
    if (sl->nlines >= sl->cap_lines) {
        int cap = sl->cap_lines ? sl->cap_lines * 2 : 8;
        SlideLine *p = realloc(sl->lines, cap * sizeof(SlideLine));
        if (!p) { parsedline_free(ln); return 0; }
        sl->lines = p;
        sl->cap_lines = cap;
    }
    SlideLine *out = &sl->lines[sl->nlines++];
    *out = (SlideLine){ .type = ln->type };
    if (ln->type == LINE_IMAGE) {
        char path[MAX_LINE_LEN + sizeof(s->filepath)];
        resolve_asset(s, ln->text, path, sizeof(path));
        out->text = arena_str(s, path);
    } else {
        out->text = arena_str(s, ln->text);
    }
    out->marker = arena_str(s, ln->marker);
    if (ln->cols && ln->ncols > 0) {
        out->cols = arena_alloc(s, ln->ncols * sizeof(char *), sizeof(char *));
        if (out->cols) {
            out->ncols = ln->ncols;
            for (int c = 0; c < ln->ncols; c++) out->cols[c] = arena_str(s, ln->cols[c]);
        }
    }
    if (ln->img_cfg) {
        ImageConfig *cfg = arena_alloc(s, sizeof(*cfg), _Alignof(ImageConfig));
        if (cfg) {
            *cfg = *ln->img_cfg;
            if (cfg->show_caption && ln->alt[0]) cfg->caption = arena_str(s, ln->alt);
        }
        out->img_cfg = cfg;
    }
    parsedline_free(ln);
    if (ln->type != LINE_EMPTY) {
        as->count++;
        as->at_start = 0;
        as->last_content = ln->type;
    }
    as->last_type = ln->type;
    return 1;
}

// Guarda "clave: valor" de una diapositiva cover/end. Lo que no se reconoce no se
// muestra: se avisa para que no desaparezca sin explicación.
static void layout_field(Slider *s, Slide *sl, char *t, const char *path, int num) {
    static const struct { const char *key; size_t off; } fields[] = {
        {"categoria",   offsetof(LayoutFields, category)},
        {"categoría",   offsetof(LayoutFields, category)},
        {"icono",       offsetof(LayoutFields, icon)},
        {"descripcion", offsetof(LayoutFields, desc)},
        {"descripción", offsetof(LayoutFields, desc)},
        {"botones",     offsetof(LayoutFields, buttons)},
        {"handle",      offsetof(LayoutFields, handle)},
    };
    char *colon = strchr(t, ':');
    if (colon) {
        *colon = '\0';
        const char *key = trim(t);
        for (size_t i = 0; i < sizeof(fields) / sizeof(fields[0]); i++) {
            if (strcmp(key, fields[i].key) != 0) continue;
            const char *val = yaml_unquote(trim(colon + 1));
            const char **slot = (const char **)((char *)&sl->fields + fields[i].off);
            // El icono es una ruta si tiene extensión; si no, texto (emoji)
            char file[MAX_LINE_LEN + sizeof(s->filepath)];
            if (slot == &sl->fields.icon && strchr(val, '.')) {
                resolve_asset(s, val, file, sizeof(file));
                val = file;
            }
            *slot = arena_str(s, val);
            return;
        }
        *colon = ':';
    }
    fprintf(stderr, "\033[1;33m[LINTER WARNING] Slide %d en %s: '%s' no se usa en una diapositiva cover/end\033[0m\n",
            num, path, t);
}

// Quita las pausas que no muestran nada nuevo: sin contenido entre dos o al
// final, y todas en cover/end, que se dibujan de una vez.
static void pauses_clean(Slide *sl) {
    int kept = 0;
    for (int i = 0; i < sl->npauses && sl->layout == LAYOUT_MARKDOWN; i++) {
        int end = i + 1 < sl->npauses ? sl->pauses[i + 1] : sl->nlines;
        int shows = 0;
        for (int l = sl->pauses[i]; l < end && !shows; l++) {
            const SlideLine *ln = &sl->lines[l];
            // El fondo se ve desde el principio
            shows = ln->type != LINE_EMPTY &&
                    !(ln->type == LINE_IMAGE && ln->img_cfg && ln->img_cfg->fit == IMG_FIT_BACKGROUND);
        }
        if (shows) sl->pauses[kept++] = sl->pauses[i];
    }
    sl->npauses = sl->step = kept;
}

// Crea la diapositiva automática siguiente a la actual. Devuelve 0 si se alcanzó MAX_SLIDES.
static int autosplit_nueva(Slider *s, int *n, AutoSplit *as, const char *subtitulo) {
    if (*n + 1 >= MAX_SLIDES || !slides_reserve(s, *n + 1)) return 0;
    (*n)++;
    Slide *sl = &s->slides[*n];
    as->count = 0;
    as->pending_break = 0;
    as->last_type = LINE_EMPTY;
    as->last_content = LINE_EMPTY;
    if (subtitulo) {
        ParsedLine ln;
        memset(&ln, 0, sizeof(ln));
        ln.type = LINE_SUBTITLE;
        strncpy(ln.text, subtitulo, MAX_LINE_LEN - 1);
        slide_store(s, sl, &ln, as);
    }
    as->at_start = 1;
    return 1;
}

// Decide si ln debe abrir una diapositiva nueva antes de almacenarse.
// Devuelve 0 si la línea debe descartarse (línea vacía al inicio de una auto-diapositiva).
static int autosplit_antes(Slider *s, int *n, AutoSplit *as, const ParsedLine *ln, int in_code) {
    LineType ty = ln->type;
    int es_tabla = (ty == LINE_TABLE_ROW || ty == LINE_TABLE_SEP);
    int cont_tabla = es_tabla && (as->last_type == LINE_TABLE_ROW || as->last_type == LINE_TABLE_SEP);

    if (!in_code && (ty == LINE_TITLE || ty == LINE_SUBTITLE)) {
        strncpy(as->heading, ln->text, MAX_LINE_LEN - 1);
        as->has_heading = 1;
    }

    if (ty == LINE_EMPTY && as->at_start) return 0;

    // Corte forzado (último recurso): cierra y reabre el bloque de código si hace falta.
    // La valla de cierre cabe en el margen; cortar ahí dejaría un bloque vacío detrás.
    if (s->slides[*n].nlines >= AUTOSPLIT_HARD_LINES && ty != LINE_CODE_END && *n + 1 < MAX_SLIDES) {
        ParsedLine ln2;
        if (in_code) {
            memset(&ln2, 0, sizeof(ln2));
            ln2.type = LINE_CODE_END;
            slide_store(s, &s->slides[*n], &ln2, as);
        }
        autosplit_nueva(s, n, as, NULL);
        if (in_code) {
            memset(&ln2, 0, sizeof(ln2));
            ln2.type = LINE_CODE_START;
            strncpy(ln2.text, as->fence_lang, MAX_LINE_LEN - 1);
            slide_store(s, &s->slides[*n], &ln2, as);
        }
        if (ty == LINE_EMPTY) return 0;
    }

    // Títulos H1/H2: inician diapositiva si la actual ya tiene contenido.
    // Excepción: un H2 justo después de un H1 (portada título + subtítulo) se queda junto.
    int h2_tras_h1 = (ty == LINE_SUBTITLE && as->count == 1 && as->last_content == LINE_TITLE);
    if (!in_code && (ty == LINE_TITLE || ty == LINE_SUBTITLE) && as->count > 0 && !h2_tras_h1) {
        autosplit_nueva(s, n, as, NULL);
    }

    // Corte por longitud: se prefiere una línea vacía como punto de corte
    if (!in_code) {
        if (ty == LINE_EMPTY) {
            if (as->count >= AUTOSPLIT_MAX_CONTENT) as->pending_break = 1;
        } else if (((as->pending_break && as->count >= AUTOSPLIT_MAX_CONTENT) ||
                    // Bloques densos sin líneas vacías (listas largas): cortar en un
                    // elemento de primer nivel tras un margen extra
                    (as->count >= AUTOSPLIT_MAX_CONTENT + AUTOSPLIT_DENSE_SLACK &&
                     (ty == LINE_BULLET1 || ty == LINE_NUM_LIST || ty == LINE_BODY ||
                      ty == LINE_TASK_CHECKED || ty == LINE_TASK_UNCHECKED ||
                      ty == LINE_BLOCKQUOTE || ty == LINE_IMAGE))) &&
                   ty != LINE_BULLET2 && !cont_tabla) {
            char sub[MAX_LINE_LEN + 16];
            if (as->has_heading) {
                snprintf(sub, sizeof(sub), "%s (cont.)", as->heading);
                autosplit_nueva(s, n, as, sub);
            } else {
                autosplit_nueva(s, n, as, NULL);
            }
        }
    }
    return 1;
}

int parse_transition_ms(const char *str, int *out) {
    char *end;
    long v = strtol(str, &end, 10);
    if (end == str) return 0;
    if (strcmp(end, "ms") == 0) end += 2;
    if (*end || v < 0 || v > TRANSITION_MAX_MS) return 0;
    *out = (int)v;
    return 1;
}

Slider* slider_load(const char *path) {
    struct stat st;
    long long mtime = 0;
    if (stat(path, &st) == 0) {
        mtime = (long long)st.st_mtime;
    }
    
    // Binario: en modo texto, ftell/fseek no son fiables en Windows con finales
    // LF (descuadraba el frontmatter). Los '\r' se recortan al leer cada línea.
    FILE *fp = fopen(path, "rb");
    if (!fp) { fprintf(stderr, "No se pudo abrir: %s\n", path); return NULL; }

    // Evitar cargar archivos vacíos durante escritura temporal
    fseek(fp, 0, SEEK_END);
    long size = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    if (size <= 0) {
        fprintf(stderr, "\033[1;33m[LINTER WARNING] Archivo vacio: %s\033[0m\n", path);
        fclose(fp);
        return NULL;
    }

    Slider *s = calloc(1, sizeof(Slider));
    if (!s) { fclose(fp); return NULL; }
    theme_assign(s, theme_default());
    strncpy(s->font_family, "Inter", sizeof(s->font_family) - 1);
    s->font_scale = 1.0;
    s->background_opacity = 1.0;
    s->transition_ms = TRANSITION_DEFAULT_MS;
    strncpy(s->filepath, path, sizeof(s->filepath) - 1);
    s->last_mtime = mtime;

    char line[MAX_LINE_LEN];
    char trimmed[MAX_LINE_LEN] = {0};  // el último byte nunca se escribe
    int autosplit_pref = 1;   // frontmatter autosplit: auto|true|on|yes (1) o false|off|no (0)

    // Parse Frontmatter si el archivo empieza con "---"
    if (fgets(line, sizeof(line), fp)) {
        strncpy(trimmed, line, MAX_LINE_LEN - 1);
        char *t = trim(trimmed);
        if (strcmp(t, "---") == 0) {
            int in_colors = 0;
            while (fgets(line, sizeof(line), fp)) {
                strncpy(trimmed, line, MAX_LINE_LEN - 1);
                t = trim(trimmed);
                if (strcmp(t, "---") == 0) {
                    break;
                }
                char *colon = strchr(t, ':');
                if (colon) {
                    *colon = '\0';
                    char *key = trim(t);
                    char *val = trim(colon + 1);
                    int indented = line[0] == ' ' || line[0] == '\t';
                    if (in_colors && (indented || !is_frontmatter_key(key))) {
                        slider_set_color(s, key, yaml_unquote(val));
                        continue;
                    }
                    in_colors = 0;
                    if (strcmp(key, "theme") == 0 || strcmp(key, "palette") == 0) {
                        theme_assign(s, theme_find(val));
                    } else if (strcmp(key, "font") == 0 || strcmp(key, "font-family") == 0) {
                        strncpy(s->font_family, val, sizeof(s->font_family) - 1);
                        s->font_family[sizeof(s->font_family) - 1] = '\0';
                    } else if (strcmp(key, "scale") == 0 || strcmp(key, "font-scale") == 0) {
                        double sc = atof(val);
                        if (sc > 0.1) s->font_scale = sc;
                    } else if (strcmp(key, "transition-ms") == 0) {
                        if (!parse_transition_ms(val, &s->transition_ms))
                            fprintf(stderr, "\033[1;33m[LINTER WARNING] %s: transition-ms inválido '%s' (0-%d); se usa %d\033[0m\n",
                                    path, val, TRANSITION_MAX_MS, s->transition_ms);
                    } else if (strcmp(key, "autosplit") == 0) {
                        autosplit_pref = !(strcmp(val, "false") == 0 ||
                                           strcmp(val, "off") == 0 ||
                                           strcmp(val, "no") == 0);
                    } else if (strcmp(key, "colors") == 0 && val[0] == '\0') {
                        in_colors = 1;
                    } else if (strcmp(key, "logo") == 0) {
                        resolve_asset(s, yaml_unquote(val), s->logo, sizeof(s->logo));
                    } else if (strcmp(key, "background") == 0) {
                        resolve_asset(s, yaml_unquote(val), s->background, sizeof(s->background));
                    } else if (strcmp(key, "background-opacity") == 0) {
                        s->background_opacity = parse_opacity(val);
                    } else if (strcmp(key, "logo-height") == 0) {
                        int h = atoi(val);
                        if (h > 0) s->logo_height = h;
                    }
                }
            }
        } else {
            rewind(fp);
        }
    }

    // Pre-escaneo desde la posición donde empieza el bucle principal:
    // ¿hay separadores '---' fuera de bloques de código?
    int has_sep = 0;
    {
        long pos = ftell(fp);
        int scan_fence = 0;
        while (!has_sep && fgets(line, sizeof(line), fp)) {
            strncpy(trimmed, line, MAX_LINE_LEN - 1);
            char *pt = trim(trimmed);
            if (strncmp(pt, "```", 3) == 0) scan_fence = !scan_fence;
            else if (!scan_fence && strcmp(pt, "---") == 0) has_sep = 1;
        }
        fseek(fp, pos, SEEK_SET);
    }

    AutoSplit as;
    memset(&as, 0, sizeof(as));
    if (!slides_reserve(s, 0)) { fclose(fp); slider_free(s); return NULL; }
    as.active = autosplit_pref && !has_sep;

    int n = 0;
    int in_code = 0;
    int in_notes = 0;
    ImageConfig pending_img_cfg;
    img_config_reset(&pending_img_cfg);

    while (fgets(line, sizeof(line), fp)) {
        strncpy(trimmed, line, MAX_LINE_LEN - 1);
        char *t = trim(trimmed);
        
        if (!in_code && strcmp(t, "---") == 0) {
            if (n + 1 >= MAX_SLIDES || !slides_reserve(s, n + 1)) {
                fprintf(stderr, "\033[1;33m[LINTER WARNING] %s tiene más de %d slides. Los demás no se mostrarán.\033[0m\n", path, n + 1);
                break;
            }
            n++;
            in_notes = 0;
            continue;
        }

        // Notes parsing
        if (!in_code) {
            if (in_notes) {
                char *end = strstr(line, "-->");
                if (end) {
                    notes_put(&s->slides[n], line, (int)(end - line), 1, 1);
                    in_notes = 0;
                } else {
                    notes_put(&s->slides[n], line, (int)strlen(line), 1, 0);
                }
                continue;
            } else {
                char *start = strstr(line, "<!--");
                if (start) {
                    char *dir = start + 4;
                    while (*dir == ' ') dir++;
                    if (strncmp(t, "<!--", 4) == 0 && strncmp(dir, "slide-type:", 11) == 0) {
                        char val[16] = "";
                        sscanf(dir + 11, " %15[a-z]", val);
                        SlideLayout lay = strcmp(val, "cover") == 0 ? LAYOUT_COVER
                                        : strcmp(val, "end") == 0 ? LAYOUT_END : LAYOUT_MARKDOWN;
                        if (lay == LAYOUT_MARKDOWN && strcmp(val, "markdown") != 0)
                            fprintf(stderr, "\033[1;33m[LINTER WARNING] Slide %d en %s: slide-type '%s' desconocido (cover, end)\033[0m\n",
                                    n + 1, path, val);
                        s->slides[n].layout = lay;
                        continue;
                    }

                    if (strncmp(t, "<!--", 4) == 0 && strncmp(dir, "pause", 5) == 0 &&
                        strncmp(dir + 5 + strspn(dir + 5, " "), "-->", 3) == 0) {
                        Slide *cur = &s->slides[n];
                        if (cur->npauses < MAX_PAUSES)
                            cur->pauses[cur->npauses++] = (short)cur->nlines;
                        else
                            fprintf(stderr, "\033[1;33m[LINTER WARNING] Slide %d en %s: más de %d pausas; las demás se ignoran\033[0m\n",
                                    n + 1, path, MAX_PAUSES);
                        continue;
                    }

                    // Check for transition directive first
                    char *trans_indicator = strstr(start, "transition:");
                    if (trans_indicator) {
                        char *val_start = trans_indicator + 11;
                        while (*val_start == ' ') val_start++;
                        char val[32];
                        int vi = 0;
                        while (*val_start && *val_start != ' ' && *val_start != '>' && vi < 31) {
                            val[vi++] = *val_start++;
                        }
                        val[vi] = '\0';
                        Slide *cur = &s->slides[n];
                        if (strcmp(val, "fade") == 0) cur->transition = TRANS_FADE;
                        else if (strcmp(val, "slide-left") == 0) cur->transition = TRANS_SLIDE_LEFT;
                        else if (strcmp(val, "slide-right") == 0) cur->transition = TRANS_SLIDE_RIGHT;
                        else if (strcmp(val, "slide-up") == 0) cur->transition = TRANS_SLIDE_UP;
                        else if (strcmp(val, "slide-down") == 0) cur->transition = TRANS_SLIDE_DOWN;
                        else if (strcmp(val, "none") == 0) cur->transition = TRANS_NONE;
                        continue;
                    }

                    char *img_indicator = strstr(start, "img:");
                    if (img_indicator) {
                        parse_img_config(img_indicator + 4, &pending_img_cfg);
                        continue;
                    }

                    char *notes_indicator = strstr(start, "notes:");
                    if (!notes_indicator) notes_indicator = strstr(start, "note:");
                    if (!notes_indicator) notes_indicator = strstr(start, "NOTES:");
                    if (!notes_indicator) notes_indicator = strstr(start, "NOTE:");
                    
                    if (notes_indicator) {
                        char *content_start = notes_indicator;
                        if (strncmp(content_start, "notes:", 6) == 0 || strncmp(content_start, "NOTES:", 6) == 0) {
                            content_start += 6;
                        } else {
                            content_start += 5;
                        }
                        char *end = strstr(content_start, "-->");
                        if (end) {
                            notes_put(&s->slides[n], content_start, (int)(end - content_start), 1, 1);
                        } else {
                            notes_put(&s->slides[n], content_start, (int)strlen(content_start), 0, 0);
                            in_notes = 1;
                        }
                        continue;
                    }
                }
            }
        }

        // cover/end: solo títulos, imágenes de fondo y campos "clave: valor"
        if (s->slides[n].layout != LAYOUT_MARKDOWN && t[strspn(t, "\r\n")] && t[0] != '!' &&
            strncmp(t, "# ", 2) != 0 && strncmp(t, "## ", 3) != 0) {
            layout_field(s, &s->slides[n], t, path, n + 1);
            continue;
        }

        // Code block triple backticks
        if (strncmp(t, "```", 3) == 0) {
            ParsedLine fence;
            memset(&fence, 0, sizeof(fence));
            if (!in_code) {
                fence.type = LINE_CODE_START;
                strncpy(fence.text, t + 3, MAX_LINE_LEN - 1);
                strncpy(as.fence_lang, t + 3, MAX_LINE_LEN - 1);
            } else {
                fence.type = LINE_CODE_END;
            }
            if (as.active) autosplit_antes(s, &n, &as, &fence, in_code);
            // Aunque la valla no quepa: si no, el resto del archivo quedaría como código
            slide_store(s, &s->slides[n], &fence, &as);
            in_code = !in_code;
            continue;
        }

        // Línea de contenido (o línea de código dentro de ```)
        ParsedLine ln;
        memset(&ln, 0, sizeof(ln));
        if (in_code) {
            ln.type = LINE_CODE;
            char *p = line + strlen(line) - 1;
            while (p >= line && (*p == '\r' || *p == '\n')) *p-- = '\0';
            strncpy(ln.text, line, MAX_LINE_LEN - 1);
        } else {
            parse_line(line, &ln);
        }
        if (as.active && !autosplit_antes(s, &n, &as, &ln, in_code)) {
            parsedline_free(&ln);
            continue;
        }
        Slide *cur = &s->slides[n];
        if (cur->nlines < MAX_LINES) {
            ImageConfig cfg;
            // Aplicar configuración img: pendiente a la siguiente imagen
            if (!in_code && pending_img_cfg.active) {
                if (ln.type == LINE_IMAGE) {
                    cfg = pending_img_cfg;
                    ln.img_cfg = &cfg;
                    img_config_reset(&pending_img_cfg);
                } else if (ln.type != LINE_EMPTY) {
                    img_config_reset(&pending_img_cfg);
                }
            }
            slide_store(s, cur, &ln, &as);
            if (cur->nlines >= MAX_LINES - 1) {
                fprintf(stderr, "\033[1;33m[LINTER WARNING] Slide %d en %s tiene demasiadas líneas (> %d). Algunas líneas no se mostrarán.\033[0m\n", n + 1, path, MAX_LINES);
            }
        } else {
            parsedline_free(&ln);
        }
    }

    if (in_code) {
        fprintf(stderr, "\033[1;31m[LINTER WARNING] Bloque de código sin cerrar al final de %s\033[0m\n", path);
    }

    s->n_slides = n + 1;
    if (as.active) {
        s->auto_split = 1;
        fprintf(stderr, "[slides] Auto-división: %d slide(s) generados (el archivo no tiene separadores '---')\n", s->n_slides);
    }
    // Trim de notas final y ajuste de cada diapositiva a su tamaño real
    for (int idx = 0; idx < s->n_slides; idx++) {
        Slide *sl = &s->slides[idx];
        if (sl->notes) notes_put(sl, "", 0, 1, 1);
        pauses_clean(sl);
        if (sl->nlines > 0 && sl->nlines < sl->cap_lines) {
            SlideLine *p = realloc(sl->lines, sl->nlines * sizeof(SlideLine));
            if (p) { sl->lines = p; sl->cap_lines = sl->nlines; }
        }
    }

    // Warn if the file had no meaningful content
    int content_lines = 0;
    for (int idx = 0; idx < s->n_slides; idx++) {
        for (int li = 0; li < s->slides[idx].nlines; li++) {
            if (s->slides[idx].lines[li].type != LINE_EMPTY)
                content_lines++;
        }
    }
    if (content_lines == 0) {
        fprintf(stderr, "\033[1;33m[LINTER WARNING] %s: sin contenido de diapositivas\033[0m\n", path);
    }

    fclose(fp);
    return s;
}

void slider_free(Slider *s) {
    if (!s) return;
    for (int i = 0; i < s->cap_slides; i++) {
        free(s->slides[i].lines);
        free(s->slides[i].notes);
    }
    free(s->slides);
    for (ArenaBlock *b = s->arena, *next; b; b = next) {
        next = b->next;
        free(b);
    }
    layouts_invalidate();
    transition_cache_free();
    image_cache_release(s);
    free(s);
}

int slider_get_count(Slider *s) {
    return s ? s->n_slides : 0;
}

static void theme_assign(Slider *s, const Theme *t) {
    if (t) {
        s->theme_storage = *t;
        s->theme = &s->theme_storage;
    }
}

void slider_set_theme(Slider *s, const char *theme_name) {
    if (s) theme_assign(s, theme_find(theme_name));
}

static uint32_t parse_hex_color(const char *hex) {
    if (!hex || hex[0] != '#') return 0;
    unsigned int ri, gi, bi;
    if (sscanf(hex + 1, "%2x%2x%2x", &ri, &gi, &bi) != 3) return 0;
    return (ri << 16) | (gi << 8) | bi;
}

void slider_set_color(Slider *s, const char *key, const char *hex) {
    if (!s || !key || !hex) return;
    uint32_t c = parse_hex_color(hex);
    if (!c && strcmp(hex, "#000000") != 0) return;
    if (strcmp(key, "bg") == 0) {
        s->theme_storage.bg = c;
    } else if (strcmp(key, "title") == 0) {
        s->theme_storage.title = c;
    } else if (strcmp(key, "sub") == 0 || strcmp(key, "subtitle") == 0) {
        s->theme_storage.sub = c;
    } else if (strcmp(key, "body") == 0 || strcmp(key, "text") == 0) {
        s->theme_storage.body = c;
    } else if (strcmp(key, "bullet") == 0) {
        s->theme_storage.bullet = c;
    } else if (strcmp(key, "accent") == 0) {
        s->theme_storage.accent = c;
        s->theme_storage.bullet = c;
    } else if (strcmp(key, "num") == 0 || strcmp(key, "number") == 0) {
        s->theme_storage.num = c;
    } else if (strcmp(key, "table-hdr") == 0) {
        s->theme_storage.table_hdr = c;
    } else if (strcmp(key, "table-row") == 0) {
        s->theme_storage.table_row = c;
    } else if (strcmp(key, "table-alt") == 0) {
        s->theme_storage.table_alt = c;
    } else if (strcmp(key, "table-bdr") == 0) {
        s->theme_storage.table_bdr = c;
    } else if (strcmp(key, "code-bg") == 0) {
        s->theme_storage.code_bg = c;
    } else if (strcmp(key, "code-txt") == 0) {
        s->theme_storage.code_txt = c;
    } else if (strcmp(key, "code-kw") == 0) {
        s->theme_storage.code_kw = c;
    } else if (strcmp(key, "code-com") == 0) {
        s->theme_storage.code_com = c;
    } else if (strcmp(key, "code-str") == 0) {
        s->theme_storage.code_str = c;
    } else if (strcmp(key, "code-sym") == 0) {
        s->theme_storage.code_sym = c;
    }
}

void slider_set_font_family(Slider *s, const char *font_family) {
    if (s && font_family) {
        strncpy(s->font_family, font_family, sizeof(s->font_family) - 1);
        s->font_family[sizeof(s->font_family) - 1] = '\0';
    }
}

void slider_set_font_scale(Slider *s, double font_scale) {
    if (s && font_scale > 0.1) s->font_scale = font_scale;
}

const char* slider_get_theme_name(Slider *s) {
    return (s && s->theme) ? s->theme->name : "unknown";
}

const char* slider_get_font_family(Slider *s) {
    return s ? s->font_family : "sans";
}

double slider_get_font_scale(Slider *s) {
    return s ? s->font_scale : 1.0;
}

void slider_print_notes(Slider *s, int index) {
    if (!s || index < 0 || index >= s->n_slides) return;
    Slide *slide = &s->slides[index];
    
    // Limpiar terminal usando secuencias ANSI estándar (compatible multiplataforma)
    printf("\033[H\033[2J\033[3J");
    fflush(stdout);
    
    printf("\033[1;36m=== NOTAS DEL PRESENTADOR (Slide %d / %d) ===\033[0m\n\n", index + 1, s->n_slides);
    if (slide->notes && slide->notes[0]) {
        printf("%s\n", slide->notes);
    } else {
        printf("\033[3;90m(Sin notas para esta diapositiva)\033[0m\n");
    }
    printf("\n\033[1;30m----------------------------------------\033[0m\n");
    fflush(stdout);
}

// ── Test accessor functions ──────────────────────────────────────────────────

int slider_test_get_transition(Slider *s, int slide_idx) {
    if (!s || slide_idx < 0 || slide_idx >= s->n_slides) return -1;
    return (int)s->slides[slide_idx].transition;
}

const char* slider_test_get_notes(Slider *s, int slide_idx) {
    if (!s || slide_idx < 0 || slide_idx >= s->n_slides) return "";
    return s->slides[slide_idx].notes ? s->slides[slide_idx].notes : "";
}

int slider_test_get_nlines(Slider *s, int slide_idx) {
    if (!s || slide_idx < 0 || slide_idx >= s->n_slides) return 0;
    return s->slides[slide_idx].nlines;
}

int slider_test_get_line_type(Slider *s, int slide_idx, int line_idx) {
    if (!s || slide_idx < 0 || slide_idx >= s->n_slides) return -1;
    Slide *sl = &s->slides[slide_idx];
    if (line_idx < 0 || line_idx >= sl->nlines) return -1;
    return (int)sl->lines[line_idx].type;
}

const char* slider_test_get_line_text(Slider *s, int slide_idx, int line_idx) {
    if (!s || slide_idx < 0 || slide_idx >= s->n_slides) return "";
    Slide *sl = &s->slides[slide_idx];
    if (line_idx < 0 || line_idx >= sl->nlines) return "";
    return sl->lines[line_idx].text;
}

const char* slider_test_get_line_marker(Slider *s, int slide_idx, int line_idx) {
    if (!s || slide_idx < 0 || slide_idx >= s->n_slides) return "";
    Slide *sl = &s->slides[slide_idx];
    if (line_idx < 0 || line_idx >= sl->nlines) return "";
    return sl->lines[line_idx].marker;
}

int slider_test_get_line_ncols(Slider *s, int slide_idx, int line_idx) {
    if (!s || slide_idx < 0 || slide_idx >= s->n_slides) return 0;
    Slide *sl = &s->slides[slide_idx];
    if (line_idx < 0 || line_idx >= sl->nlines) return 0;
    return sl->lines[line_idx].ncols;
}

const char* slider_test_get_line_col(Slider *s, int slide_idx, int line_idx, int col_idx) {
    if (!s || slide_idx < 0 || slide_idx >= s->n_slides) return "";
    Slide *sl = &s->slides[slide_idx];
    if (line_idx < 0 || line_idx >= sl->nlines) return "";
    SlideLine *ln = &sl->lines[line_idx];
    if (!ln->cols || col_idx < 0 || col_idx >= ln->ncols) return "";
    return ln->cols[col_idx];
}

int slider_test_get_line_has_img_cfg(Slider *s, int slide_idx, int line_idx) {
    if (!s || slide_idx < 0 || slide_idx >= s->n_slides) return 0;
    Slide *sl = &s->slides[slide_idx];
    if (line_idx < 0 || line_idx >= sl->nlines) return 0;
    return sl->lines[line_idx].img_cfg ? 1 : 0;
}

int slider_test_get_img_cfg_active(Slider *s, int slide_idx, int line_idx) {
    if (!s || slide_idx < 0 || slide_idx >= s->n_slides) return 0;
    Slide *sl = &s->slides[slide_idx];
    if (line_idx < 0 || line_idx >= sl->nlines) return 0;
    if (!sl->lines[line_idx].img_cfg) return 0;
    return sl->lines[line_idx].img_cfg->active;
}

double slider_test_get_img_cfg_opacity(Slider *s, int slide_idx, int line_idx) {
    if (!s || slide_idx < 0 || slide_idx >= s->n_slides) return 0.0;
    Slide *sl = &s->slides[slide_idx];
    if (line_idx < 0 || line_idx >= sl->nlines) return 0.0;
    if (!sl->lines[line_idx].img_cfg) return 0.0;
    return sl->lines[line_idx].img_cfg->opacity;
}

double slider_test_get_img_cfg_rotate(Slider *s, int slide_idx, int line_idx) {
    if (!s || slide_idx < 0 || slide_idx >= s->n_slides) return 0.0;
    Slide *sl = &s->slides[slide_idx];
    if (line_idx < 0 || line_idx >= sl->nlines) return 0.0;
    if (!sl->lines[line_idx].img_cfg) return 0.0;
    return sl->lines[line_idx].img_cfg->rotate;
}

int slider_test_get_img_cfg_fit(Slider *s, int slide_idx, int line_idx) {
    if (!s || slide_idx < 0 || slide_idx >= s->n_slides) return -1;
    Slide *sl = &s->slides[slide_idx];
    if (line_idx < 0 || line_idx >= sl->nlines) return -1;
    if (!sl->lines[line_idx].img_cfg) return -1;
    return (int)sl->lines[line_idx].img_cfg->fit;
}

int slider_test_get_img_cfg_width(Slider *s, int slide_idx, int line_idx) {
    if (!s || slide_idx < 0 || slide_idx >= s->n_slides) return -2;
    Slide *sl = &s->slides[slide_idx];
    if (line_idx < 0 || line_idx >= sl->nlines) return -2;
    if (!sl->lines[line_idx].img_cfg) return -2;
    return sl->lines[line_idx].img_cfg->width;
}

int slider_test_get_img_cfg_height(Slider *s, int slide_idx, int line_idx) {
    if (!s || slide_idx < 0 || slide_idx >= s->n_slides) return -2;
    Slide *sl = &s->slides[slide_idx];
    if (line_idx < 0 || line_idx >= sl->nlines) return -2;
    if (!sl->lines[line_idx].img_cfg) return -2;
    return sl->lines[line_idx].img_cfg->height;
}

int slider_test_get_img_cfg_width_unit(Slider *s, int slide_idx, int line_idx) {
    if (!s || slide_idx < 0 || slide_idx >= s->n_slides) return -1;
    Slide *sl = &s->slides[slide_idx];
    if (line_idx < 0 || line_idx >= sl->nlines) return -1;
    if (!sl->lines[line_idx].img_cfg) return -1;
    return (int)sl->lines[line_idx].img_cfg->width_unit;
}

int slider_test_get_img_cfg_height_unit(Slider *s, int slide_idx, int line_idx) {
    if (!s || slide_idx < 0 || slide_idx >= s->n_slides) return -1;
    Slide *sl = &s->slides[slide_idx];
    if (line_idx < 0 || line_idx >= sl->nlines) return -1;
    if (!sl->lines[line_idx].img_cfg) return -1;
    return (int)sl->lines[line_idx].img_cfg->height_unit;
}

int slider_test_get_img_cfg_radius(Slider *s, int slide_idx, int line_idx) {
    if (!s || slide_idx < 0 || slide_idx >= s->n_slides) return -2;
    Slide *sl = &s->slides[slide_idx];
    if (line_idx < 0 || line_idx >= sl->nlines) return -2;
    if (!sl->lines[line_idx].img_cfg) return -2;
    return sl->lines[line_idx].img_cfg->radius;
}

int slider_test_get_layout(Slider *s, int slide_idx) {
    if (!s || slide_idx < 0 || slide_idx >= s->n_slides) return -1;
    return (int)s->slides[slide_idx].layout;
}

int slider_test_get_img_cfg_float(Slider *s, int slide_idx, int line_idx) {
    if (!slider_test_get_line_has_img_cfg(s, slide_idx, line_idx)) return -1;
    return (int)s->slides[slide_idx].lines[line_idx].img_cfg->floating;
}

const char *slider_test_get_logo(Slider *s) {
    return s ? s->logo : "";
}

int slider_test_get_img_cfg_align(Slider *s, int slide_idx, int line_idx) {
    if (!s || slide_idx < 0 || slide_idx >= s->n_slides) return -1;
    Slide *sl = &s->slides[slide_idx];
    if (line_idx < 0 || line_idx >= sl->nlines) return -1;
    if (!sl->lines[line_idx].img_cfg) return -1;
    return (int)sl->lines[line_idx].img_cfg->align;
}

int slider_test_get_transition_type(Slider *s) {
    return s ? (int)s->transition_type : -1;
}

int slider_test_get_transition_from(Slider *s) {
    return s ? s->transition_from : -1;
}

void slider_test_set_transition_type(Slider *s, int type) {
    if (s) s->transition_type = (TransitionType)type;
}

void slider_test_set_transition_from(Slider *s, int from) {
    if (s) s->transition_from = from;
}

const char* slider_test_get_filepath(Slider *s) {
    return s ? s->filepath : "";
}

long long slider_test_get_mtime(Slider *s) {
    return s ? s->last_mtime : 0;
}

int slider_test_get_hide_num(Slider *s) {
    return s ? s->hide_num : -1;
}

int slider_test_get_kiosk_interval(Slider *s) {
    return s ? s->kiosk_interval_ms : -1;
}

int slider_test_get_transition_ms(Slider *s) {
    return s ? s->transition_ms : -1;
}

int slider_test_get_auto_split(Slider *s) {
    return s ? s->auto_split : -1;
}

int slider_test_get_line_has_anim(Slider *s, int slide_idx) {
    if (!s || slide_idx < 0 || slide_idx >= s->n_slides) return 0;
    return s->slides[slide_idx].has_anim ? 1 : 0;
}
