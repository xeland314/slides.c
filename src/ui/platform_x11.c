#include "platform.h"
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/cursorfont.h>
#include <cairo/cairo-xlib.h>
#include <locale.h>
#include <poll.h>
#include <string.h>

typedef struct {
  Window id; // None = cerrada
  cairo_surface_t *screen, *back;
  cairo_t *cr;
  int w, h;
} XWin;

static Display *disp;
static int scr;
static XWin wins[WIN_COUNT];
static Atom wm_delete, wm_state, fs_atom, net_name, utf8;
static Cursor hand_cursor;
// Entrada de texto UTF-8 (filtro del selector); si falla, XLookupString
static XIM xim;
static XIC xic;

static void surfaces_free(XWin *w) {
  if (w->cr) cairo_destroy(w->cr);
  if (w->back) cairo_surface_destroy(w->back);
  if (w->screen) cairo_surface_destroy(w->screen);
  w->cr = NULL;
  w->back = w->screen = NULL;
}

static void surfaces_create(XWin *w) {
  surfaces_free(w);
  w->screen = cairo_xlib_surface_create(disp, w->id, DefaultVisual(disp, scr), w->w, w->h);
  w->back = cairo_surface_create_similar(w->screen, CAIRO_CONTENT_COLOR, w->w, w->h);
}

static int x11_open(void) {
  setlocale(LC_CTYPE, "");
  disp = XOpenDisplay(NULL);
  if (!disp)
    return -1;
  scr = DefaultScreen(disp);
  wm_delete = XInternAtom(disp, "WM_DELETE_WINDOW", False);
  wm_state = XInternAtom(disp, "_NET_WM_STATE", False);
  fs_atom = XInternAtom(disp, "_NET_WM_STATE_FULLSCREEN", False);
  net_name = XInternAtom(disp, "_NET_WM_NAME", False);
  utf8 = XInternAtom(disp, "UTF8_STRING", False);
  hand_cursor = XCreateFontCursor(disp, XC_hand2);
  if (XSetLocaleModifiers("") != NULL)
    xim = XOpenIM(disp, NULL, NULL, NULL);
  return 0;
}

static void x11_close(void) {
  if (xim)
    XCloseIM(xim);
  XFreeCursor(disp, hand_cursor);
  XCloseDisplay(disp);
  xim = NULL;
  disp = NULL;
}

static int x11_win_open(WinId id, int w, int h) {
  XWin *win = &wins[id];
  // La principal, centrada; la del presentador, en una esquina
  int x = 40, y = 40;
  long events = KeyPressMask | StructureNotifyMask | ExposureMask;
  if (id == WIN_MAIN) {
    x = (DisplayWidth(disp, scr) - w) / 2;
    y = (DisplayHeight(disp, scr) - h) / 2;
    events |= ButtonPressMask | PointerMotionMask;
  }
  win->w = w;
  win->h = h;
  win->id = XCreateSimpleWindow(disp, RootWindow(disp, scr), x, y, w, h, 0, 0, 0);
  XSelectInput(disp, win->id, events);
  XSetWMProtocols(disp, win->id, &wm_delete, 1);
  XMapWindow(disp, win->id);
  if (id == WIN_MAIN && xim)
    xic = XCreateIC(xim, XNInputStyle, XIMPreeditNothing | XIMStatusNothing,
                    XNClientWindow, win->id, XNFocusWindow, win->id, NULL);
  surfaces_create(win);
  return 0;
}

static void x11_win_close(WinId id) {
  XWin *win = &wins[id];
  if (id == WIN_MAIN && xic) {
    XDestroyIC(xic);
    xic = NULL;
  }
  surfaces_free(win);
  XDestroyWindow(disp, win->id);
  win->id = None;
}

// Título en UTF-8 (_NET_WM_NAME) con respaldo ASCII en WM_NAME
static void x11_win_title(WinId id, const char *title) {
  XStoreName(disp, wins[id].id, "C-Slides");
  XChangeProperty(disp, wins[id].id, net_name, utf8, 8, PropModeReplace,
                  (const unsigned char *)title, (int)strlen(title));
}

static void x11_fullscreen(int on) {
  XEvent ev = {0};
  ev.type = ClientMessage;
  ev.xclient.window = wins[WIN_MAIN].id;
  ev.xclient.message_type = wm_state;
  ev.xclient.format = 32;
  ev.xclient.data.l[0] = on;
  ev.xclient.data.l[1] = (long)fs_atom;
  XSendEvent(disp, RootWindow(disp, scr), False,
             SubstructureNotifyMask | SubstructureRedirectMask, &ev);
}

static void x11_cursor_hand(int on) {
  if (on)
    XDefineCursor(disp, wins[WIN_MAIN].id, hand_cursor);
  else
    XUndefineCursor(disp, wins[WIN_MAIN].id);
  XFlush(disp);
}

static cairo_t *x11_begin(WinId id) {
  XWin *w = &wins[id];
  w->cr = cairo_create(w->back);
  return w->cr;
}

static void x11_end(WinId id) {
  XWin *w = &wins[id];
  cairo_destroy(w->cr);
  w->cr = NULL;
  cairo_t *flip = cairo_create(w->screen);
  cairo_set_source_surface(flip, w->back, 0, 0);
  cairo_paint(flip);
  cairo_destroy(flip);
  XFlush(disp);
}

static void key_event(XKeyEvent *k, UiEvent *out) {
  out->type = UI_KEY;
  out->key = (unsigned)XLookupKeysym(k, 0);
  out->ctrl = (k->state & ControlMask) != 0;
  out->shift = (k->state & ShiftMask) != 0;
  int len;
  Status st;
  if (xic && out->win == WIN_MAIN)
    len = Xutf8LookupString(xic, k, out->text, sizeof(out->text) - 1, NULL, &st);
  else
    len = XLookupString(k, out->text, sizeof(out->text) - 1, NULL, NULL);
  // Si no cabe, len es el tamaño necesario y el texto no es válido
  out->text[len > 0 && len < (int)sizeof(out->text) ? len : 0] = '\0';
}

static int x11_next_event(UiEvent *out) {
  while (XPending(disp)) {
    XEvent ev;
    XNextEvent(disp, &ev);
    if (XFilterEvent(&ev, None))
      continue;
    memset(out, 0, sizeof(*out));
    int id = 0;
    while (id < WIN_COUNT && (wins[id].id == None || wins[id].id != ev.xany.window))
      id++;
    if (id == WIN_COUNT)
      continue; // eventos rezagados de una ventana ya cerrada
    XWin *w = &wins[id];
    out->win = (WinId)id;
    switch (ev.type) {
    case KeyPress:
      key_event(&ev.xkey, out);
      return 1;
    case ButtonPress:
      out->type = UI_BUTTON;
      out->button = (int)ev.xbutton.button;
      out->x = ev.xbutton.x;
      out->y = ev.xbutton.y;
      return 1;
    case MotionNotify:
      out->type = UI_MOTION;
      out->x = ev.xmotion.x;
      out->y = ev.xmotion.y;
      return 1;
    case ConfigureNotify:
      if (ev.xconfigure.width == w->w && ev.xconfigure.height == w->h)
        continue;
      out->type = UI_RESIZE;
      out->w = w->w = ev.xconfigure.width;
      out->h = w->h = ev.xconfigure.height;
      surfaces_create(w);
      return 1;
    case Expose:
      out->type = UI_EXPOSE;
      return 1;
    case ClientMessage:
      if ((Atom)ev.xclient.data.l[0] != wm_delete)
        continue;
      out->type = UI_CLOSE;
      return 1;
    }
  }
  return 0;
}

static void x11_wait(int fd, int ms) {
  if (XPending(disp))
    return;
  struct pollfd pfd[2] = {{.fd = ConnectionNumber(disp), .events = POLLIN},
                          {.fd = fd, .events = POLLIN}};
  poll(pfd, fd >= 0 ? 2 : 1, ms);
}

const Platform platform_x11 = {
    .name = "x11",
    .open = x11_open,
    .close = x11_close,
    .win_open = x11_win_open,
    .win_close = x11_win_close,
    .win_title = x11_win_title,
    .fullscreen = x11_fullscreen,
    .cursor_hand = x11_cursor_hand,
    .begin = x11_begin,
    .end = x11_end,
    .next_event = x11_next_event,
    .wait = x11_wait,
};
