#ifndef INTERNAL_H
#define INTERNAL_H

#include <cairo/cairo.h>
#include "theme.h"
#include <stdbool.h>

// ── Configuración de imagen vía <!-- img: key=val, ... --> ─────────────────────

typedef enum {
    IMG_FIT_NONE = 0,
    IMG_FIT_COVER,
    IMG_FIT_CONTAIN,
    IMG_FIT_FILL,
    IMG_FIT_BACKGROUND,     // fondo de toda la diapositiva, detrás del texto
} ImgFit;

typedef enum {
    IMG_ALIGN_CENTER = 0,
    IMG_ALIGN_LEFT,
    IMG_ALIGN_RIGHT,
} ImgAlign;

typedef enum {
    IMG_FLOAT_NONE = 0,
    IMG_FLOAT_LEFT,
    IMG_FLOAT_RIGHT,
} ImgFloat;

typedef enum {
    UNIT_UNSET = 0,
    UNIT_PX,
    UNIT_PCT,
} ImgUnit;

typedef struct {
    double  opacity;        // 1.0 = opaco
    double  rotate;         // grados
    int     active;         // 1 si se aplicó directiva img:
    ImgFit  fit;
    int     width;          // -1 = no seteado; >0 = px absolutos
    int     height;         // -1 = no seteado
    ImgUnit width_unit;     // UNIT_UNSET | UNIT_PX | UNIT_PCT
    ImgUnit height_unit;
    int     radius;         // 0 = sin bordes redondeados
    ImgAlign align;
    ImgFloat floating;      // columna lateral: el texto siguiente va al lado
    int         show_caption; // caption=true
    const char *caption;      // texto alternativo como pie; NULL si no se pide
} ImageConfig;

// ── Configuración ─────────────────────────────────────────────────────────────

#define WIN_W         1280
#define WIN_H         720
#define MARGIN_X      80.0
#define MARGIN_Y      60.0
#define MAX_SLIDES    256
#define MAX_LINES     128    // líneas por slide
#define MAX_LINE_LEN  1024
#define MAX_NOTES_LEN 4090   // bytes de notas por slide
#define MAX_COLS      16      // columnas por fila de tabla
#define MAX_IMG_CACHE 64
#define MAX_PAUSES    32      // <!-- pause --> por slide

// ── Auto-división para archivos sin separadores '---' ─────────────────────────
#define AUTOSPLIT_MAX_CONTENT 12   // líneas no vacías antes de buscar un corte en línea vacía
#define AUTOSPLIT_DENSE_SLACK 4    // margen extra para cortar listas/párrafos sin líneas vacías
#define AUTOSPLIT_HARD_LINES  (MAX_LINES - 4) // corte forzado (deja margen para cerrar ```)

// ── Definir COL_LABEL para el placeholder ────────────────────────────────────
#define COL_LABEL_R 0.55
#define COL_LABEL_G 0.65
#define COL_LABEL_B 0.90

// ── Transiciones ───────────────────────────────────────────────────────────────
#define TRANSITION_DEFAULT_MS 300
#define TRANSITION_MAX_MS     10000

typedef enum {
    TRANS_NONE,
    TRANS_FADE,
    TRANS_SLIDE_LEFT,
    TRANS_SLIDE_RIGHT,
    TRANS_SLIDE_UP,
    TRANS_SLIDE_DOWN,
} TransitionType;

// ── Tipos ─────────────────────────────────────────────────────────────────────

typedef enum {
    LINE_EMPTY,
    LINE_TITLE,       // # texto
    LINE_SUBTITLE,    // ## texto
    LINE_H3,          // ### texto
    LINE_H4,          // #### texto
    LINE_H5,          // ##### texto
    LINE_H6,          // ###### texto
    LINE_BODY,        // texto normal
    LINE_BULLET1,     // - texto
    LINE_BULLET2,     //   - texto (subviñeta)
    LINE_IMAGE,       // !ruta.png
    LINE_TABLE_ROW,   // | col | col | ...
    LINE_TABLE_SEP,   // | --- | --- | ... (separador de header)
    LINE_BLOCKQUOTE,  // > texto
    LINE_CODE_START,  // ```
    LINE_CODE_END,    // ```
    LINE_CODE,        // dentro de ```
    LINE_TASK_UNCHECKED, // - [ ] texto
    LINE_TASK_CHECKED,   // - [x] texto
    LINE_NUM_LIST,       // 1. o a) texto
} LineType;

// Línea recién analizada por parse_line(): buffers fijos, vive solo en la pila
typedef struct {
    LineType type;
    char     text[MAX_LINE_LEN];  // contenido sin prefijo
    char     marker[16];          // indicador de lista (1., a), etc)
    // Para tablas: columnas parseadas (malloc)
    char     (*cols)[256];  // NULL except LINE_TABLE_ROW
    int      ncols;
    const ImageConfig *img_cfg;   // NULL except LINE_IMAGE (no es dueño)
    char     alt[256];            // LINE_IMAGE: descripción de ![descripción](ruta)
} ParsedLine;

// Línea almacenada en una diapositiva: todo apunta a la arena del Slider
typedef struct {
    const char        *text;     // contenido sin prefijo; nunca NULL
    const char        *marker;   // indicador de lista; "" si no es LINE_NUM_LIST
    const char       **cols;     // NULL salvo en LINE_TABLE_ROW
    const ImageConfig *img_cfg;  // NULL salvo en LINE_IMAGE con directiva img:
    LineType           type;
    int                ncols;
} SlideLine;

// Diseños especiales: <!-- slide-type: cover | end -->
typedef enum {
    LAYOUT_MARKDOWN = 0,
    LAYOUT_COVER,
    LAYOUT_END,
} SlideLayout;

// Campos "clave: valor" de una diapositiva cover/end; NULL si no se indican
typedef struct {
    const char *category;   // categoria: (cover)
    const char *icon;       // icono: emoji o ruta de imagen (cover)
    const char *desc;       // descripcion: (end)
    const char *buttons;    // botones: textos separados por comas (end)
    const char *handle;     // handle: usuario o web, al pie
} LayoutFields;

typedef struct {
    SlideLine *lines;       // nlines elementos (malloc, crece al cargar)
    char      *notes;       // NULL si no hay notas (malloc)
    int        nlines;
    int        cap_lines;
    // <!-- pause -->: con step < npauses solo se ven las líneas anteriores a
    // pauses[step]. Al cargar step == npauses: completa, como al exportar.
    int        npauses;
    int        step;
    short      pauses[MAX_PAUSES];
    TransitionType transition;
    SlideLayout  layout;
    LayoutFields fields;
    bool       has_anim;
} Slide;

// Bloques de memoria para los textos: se liberan todos a la vez
typedef struct ArenaBlock ArenaBlock;

struct Slider {
    Slide *slides;         // n_slides elementos (malloc, crece al cargar)
    int   n_slides;
    int   cap_slides;
    ArenaBlock *arena;
    const Theme *theme;
    Theme  theme_storage;  // mutable copy for color overrides
    char  font_family[64];
    double font_scale;
    char  filepath[512];
    long long last_mtime;
    // Transient transition state (set by backend before render)
    int transition_from;
    TransitionType transition_type;
    int hide_num;    // 1 = ocultar número de slide y barra de progreso
    int kiosk_interval_ms; // 0 = disabled; auto-advance interval in milliseconds
    int transition_ms;     // duración de las transiciones (0 = corte instantáneo)
    int transition_ms_cli; // 1 = fijada con --transition-ms: se conserva al recargar
    int auto_split;        // 1 = se aplicó auto-división (archivo sin separadores '---')
    char logo[512];        // imagen fija arriba a la derecha; "" = sin logo
    int logo_height;       // px; 0 = proporcional a font_scale
    char background[512];  // imagen de fondo de todas las diapositivas; "" = sin fondo
    double background_opacity;
};

// Lee una duración en ms ("500" o "500ms", de 0 a TRANSITION_MAX_MS).
// Devuelve 0 y no toca *out si no es válida.
int parse_transition_ms(const char *str, int *out);

// ── Navegación (navigate.c) ───────────────────────────────────────────────────
// *cur es la diapositiva actual del llamador; dejan preparada la transición.

// Pausas ya pasadas y pausas totales de una diapositiva
int  slider_step(const struct Slider *s, int index);
int  slider_steps(const struct Slider *s, int index);
void slider_set_step(struct Slider *s, int index, int step);
// Va a target (limitado al rango) y la deja en su primera parte
void slider_goto(struct Slider *s, int *cur, int target);
// Siguiente/anterior: primero dentro de la diapositiva. Devuelven 0 en el tope.
int  slider_advance(struct Slider *s, int *cur);
int  slider_retreat(struct Slider *s, int *cur);

#endif // INTERNAL_H
