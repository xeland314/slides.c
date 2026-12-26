#ifndef PLATFORM_H
#define PLATFORM_H

#include <cairo/cairo.h>

/* Ventanas y eventos para backend_unix.c. Cada plataforma (platform_x11.c,
 * platform_wayland.c) rellena una tabla Platform; la lógica es común. */

typedef enum { WIN_MAIN = 0, WIN_PRESENTER, WIN_COUNT } WinId;

typedef enum {
    UI_NONE = 0,
    UI_KEY,         /* key, ctrl, shift, text */
    UI_BUTTON,      /* button, x, y */
    UI_MOTION,      /* x, y */
    UI_RESIZE,      /* w, h */
    UI_EXPOSE,      /* hay que volver a dibujar */
    UI_FULLSCREEN,  /* on: el escritorio cambió el estado por su cuenta */
    UI_CLOSE,       /* el usuario cierra la ventana */
} UiEventType;

typedef struct {
    UiEventType type;
    WinId win;
    unsigned key;       /* keysym sin modificadores (UK_*) */
    int ctrl, shift;
    char text[64];      /* UTF-8 tecleado; "" si no produce texto */
    int button;         /* UB_* */
    int x, y, w, h;
    int on;
} UiEvent;

/* La rueda llega como botones 4 (arriba) y 5 (abajo), como en X11 */
enum { UB_LEFT = 1, UB_MIDDLE = 2, UB_RIGHT = 3, UB_WHEEL_UP = 4, UB_WHEEL_DOWN = 5 };

/* Keysyms: los valores son los mismos en X11 y en xkbcommon */
enum {
    UK_space = 0x20, UK_plus = 0x2b, UK_minus = 0x2d, UK_0 = 0x30, UK_1 = 0x31, UK_9 = 0x39,
    UK_equal = 0x3d, UK_underscore = 0x5f,
    UK_a = 0x61, UK_f = 0x66, UK_h = 0x68, UK_n = 0x6e, UK_o = 0x6f, UK_p = 0x70,
    UK_q = 0x71, UK_r = 0x72, UK_t = 0x74, UK_w = 0x77,
    UK_ISO_Left_Tab = 0xfe20,
    UK_BackSpace = 0xff08, UK_Tab = 0xff09, UK_Return = 0xff0d, UK_Escape = 0xff1b,
    UK_Home = 0xff50, UK_Left = 0xff51, UK_Up = 0xff52, UK_Right = 0xff53, UK_Down = 0xff54,
    UK_Prior = 0xff55, UK_Next = 0xff56, UK_End = 0xff57,
    UK_KP_Enter = 0xff8d, UK_KP_Up = 0xff97, UK_KP_Down = 0xff99, UK_KP_Prior = 0xff9a,
    UK_KP_Next = 0xff9b, UK_KP_Add = 0xffab, UK_KP_Subtract = 0xffad,
    UK_F11 = 0xffc8,
};

typedef struct {
    const char *name;
    int  (*open)(void);                                   /* 0 = OK */
    void (*close)(void);
    int  (*win_open)(WinId id, int w, int h);             /* 0 = OK */
    void (*win_close)(WinId id);
    void (*win_title)(WinId id, const char *utf8);
    void (*fullscreen)(int on);                           /* solo WIN_MAIN */
    void (*cursor_hand)(int on);                          /* solo WIN_MAIN */
    /* Contexto para dibujar el fotograma entero, o NULL si la ventana aún no
     * admite otro (entonces se reintenta tras wait). Se muestra con end. */
    cairo_t *(*begin)(WinId id);
    void (*end)(WinId id);
    int  (*next_event)(UiEvent *ev);                      /* 0 = no hay más */
    /* Duerme hasta que haya eventos, algo que leer en fd (-1 = ninguno) o pasen ms */
    void (*wait)(int fd, int ms);
} Platform;

extern const Platform platform_x11;
extern const Platform platform_wayland;

#endif
