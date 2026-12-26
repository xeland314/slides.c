// Ventanas nativas de Wayland: wl_shm + cairo, xdg-shell y xkbcommon. Si el
// escritorio no pone barra de título (GNOME), se dibuja una propia.
#include "platform.h"
#include "xdg-decoration-client-protocol.h"
#include "xdg-shell-client-protocol.h"
#include <errno.h>
#include <fcntl.h>
#include <locale.h>
#include <pango/pangocairo.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#include <wayland-client.h>
#include <wayland-cursor.h>
#include <xkbcommon/xkbcommon-compose.h>
#include <xkbcommon/xkbcommon.h>

#define N_BUFFERS 3
#define BAR_H 32      // barra de título propia
#define BAR_BTN_W 36
#define EDGE 6        // borde sensible para redimensionar con la barra propia
#define MIN_W 320
#define MIN_H 200
#define QUEUE 256
#define MAX_OUTPUTS 16
#define TOUCHPAD_STEP 40.0 // recorrido en el touchpad que equivale a un paso de rueda
#define DOUBLE_CLICK_MS 400

typedef struct {
  struct wl_buffer *buf;
  cairo_surface_t *sfc;
  void *data;
  size_t size;
  int w, h, scale, busy;
} Buffer;

typedef struct {
  struct wl_surface *surface; // NULL = cerrada
  struct xdg_surface *xsurface;
  struct xdg_toplevel *toplevel;
  struct zxdg_toplevel_decoration_v1 *deco;
  struct wl_callback *frame; // pendiente: el escritorio aún no quiere otro
  Buffer bufs[N_BUFFERS];
  Buffer *cur;
  cairo_t *cr;
  int w, h;             // contenido, en unidades lógicas
  int float_w, float_h; // tamaño fuera de maximizado / pantalla completa
  int next_w, next_h;   // último configure, con la barra incluida; 0 = a elegir
  int next_full, next_max;
  int configured, full, maximized;
  int own_bar; // el escritorio no decora la ventana
  struct wl_surface *bar;
  struct wl_subsurface *bar_sub;
  Buffer bar_bufs[N_BUFFERS];
  int bar_dirty;
  unsigned outputs; // salidas en las que está (bits)
  char title[700];
} WlWin;

typedef struct {
  struct wl_output *out;
  uint32_t name;
  int scale;
} Output;

static struct wl_display *dpy;
static struct wl_registry *registry;
static struct wl_compositor *compositor;
static struct wl_subcompositor *subcompositor;
static struct wl_shm *shm;
static struct xdg_wm_base *wm_base;
static struct zxdg_decoration_manager_v1 *deco_mgr;
static struct wl_seat *seat;
static uint32_t seat_name;
static struct wl_pointer *pointer;
static struct wl_keyboard *keyboard;
static Output outputs[MAX_OUTPUTS];
static WlWin wins[WIN_COUNT];
static int broken; // conexión perdida

static struct {
  WlWin *win;
  int on_bar;
  double x, y;
  uint32_t serial; // del último enter
  int hand;        // lo pide la aplicación
  const char *shown;
  struct wl_cursor_theme *theme;
  int theme_scale;
  struct wl_surface *surface;
  int steps; // rueda, acumulado hasta wl_pointer.frame
  double smooth;
  double last_bar_click;
} ptr;

static struct {
  WlWin *win;
  struct xkb_context *ctx;
  struct xkb_keymap *map;
  struct xkb_state *state;
  struct xkb_compose_state *compose;
  int rate, delay; // repetición: teclas por segundo y espera inicial en ms
  uint32_t held;   // tecla que se repite; 0 = ninguna
  double next;
  UiEvent repeat;
} kb;

// ── Cola de eventos ──────────────────────────────────────────────────────────

static UiEvent queue[QUEUE];
static int q_head, q_len;

static double now_ms(void) {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec / 1000000.0;
}

static WinId win_id(const WlWin *w) { return (WinId)(w - wins); }

static void push(UiEvent ev) {
  if (q_len > 0) { // solo interesa la última posición y el último tamaño
    UiEvent *last = &queue[(q_head + q_len - 1) % QUEUE];
    if (last->type == ev.type && last->win == ev.win &&
        (ev.type == UI_MOTION || ev.type == UI_RESIZE || ev.type == UI_EXPOSE)) {
      *last = ev;
      return;
    }
  }
  if (q_len < QUEUE)
    queue[(q_head + q_len++) % QUEUE] = ev;
}

static void push_simple(WlWin *w, UiEventType type) {
  push((UiEvent){.type = type, .win = win_id(w)});
}

static void connection_lost(void) {
  if (broken)
    return;
  broken = 1;
  fprintf(stderr, "[slides] Se perdió la conexión con Wayland: %s\n",
          strerror(wl_display_get_error(dpy)));
  push((UiEvent){.type = UI_CLOSE, .win = WIN_MAIN});
}

// ── Buffers de memoria compartida ────────────────────────────────────────────

static void buffer_release(void *data, struct wl_buffer *buf) {
  (void)buf;
  ((Buffer *)data)->busy = 0;
}
static const struct wl_buffer_listener buffer_listener = {.release = buffer_release};

static void buffer_free(Buffer *b) {
  if (b->sfc)
    cairo_surface_destroy(b->sfc);
  if (b->buf)
    wl_buffer_destroy(b->buf);
  if (b->data)
    munmap(b->data, b->size);
  memset(b, 0, sizeof(*b));
}

static int shm_file(size_t size) {
  static unsigned n;
  char name[64];
  snprintf(name, sizeof(name), "/c-slides-%ld-%u", (long)getpid(), n++);
  int fd = shm_open(name, O_RDWR | O_CREAT | O_EXCL, 0600);
  if (fd < 0)
    return -1;
  shm_unlink(name);
  if (ftruncate(fd, (off_t)size) != 0) {
    close(fd);
    return -1;
  }
  return fd;
}

// Buffer libre de w x h (lógico) a esa escala, o NULL si están todos en uso
static Buffer *buffer_get(Buffer *bufs, int w, int h, int scale, int alpha) {
  Buffer *b = NULL;
  for (int i = 0; i < N_BUFFERS; i++) {
    if (bufs[i].busy)
      continue;
    if (bufs[i].buf && bufs[i].w == w && bufs[i].h == h && bufs[i].scale == scale)
      return &bufs[i];
    if (!b)
      b = &bufs[i];
  }
  if (!b)
    return NULL;
  buffer_free(b);
  int pw = w * scale, ph = h * scale;
  cairo_format_t fmt = alpha ? CAIRO_FORMAT_ARGB32 : CAIRO_FORMAT_RGB24;
  int stride = cairo_format_stride_for_width(fmt, pw);
  size_t size = (size_t)stride * (size_t)ph;
  int fd = shm_file(size);
  if (fd < 0) {
    perror("[slides] memoria compartida");
    return NULL;
  }
  void *data = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
  if (data == MAP_FAILED) {
    close(fd);
    return NULL;
  }
  struct wl_shm_pool *pool = wl_shm_create_pool(shm, fd, (int32_t)size);
  b->buf = wl_shm_pool_create_buffer(pool, 0, pw, ph, stride,
                                     alpha ? WL_SHM_FORMAT_ARGB8888 : WL_SHM_FORMAT_XRGB8888);
  wl_shm_pool_destroy(pool);
  close(fd);
  wl_buffer_add_listener(b->buf, &buffer_listener, b);
  b->data = data;
  b->size = size;
  b->w = w;
  b->h = h;
  b->scale = scale;
  b->sfc = cairo_image_surface_create_for_data(data, fmt, pw, ph, stride);
  cairo_surface_set_device_scale(b->sfc, scale, scale);
  return b;
}

// ── Escala de las salidas ────────────────────────────────────────────────────

static int win_scale(const WlWin *w) {
  int scale = 1;
  for (int i = 0; i < MAX_OUTPUTS; i++)
    if (outputs[i].out && (w->outputs & 1u << i) && outputs[i].scale > scale)
      scale = outputs[i].scale;
  return scale;
}

static void output_scale(void *data, struct wl_output *o, int32_t scale) {
  (void)o;
  ((Output *)data)->scale = scale;
  for (int i = 0; i < WIN_COUNT; i++)
    if (wins[i].surface) {
      wins[i].bar_dirty = 1;
      push_simple(&wins[i], UI_EXPOSE);
    }
}
static void output_geometry(void *d, struct wl_output *o, int32_t x, int32_t y, int32_t pw,
                            int32_t ph, int32_t sub, const char *make, const char *model,
                            int32_t tr) {
  (void)d, (void)o, (void)x, (void)y, (void)pw, (void)ph, (void)sub, (void)make, (void)model, (void)tr;
}
static void output_mode(void *d, struct wl_output *o, uint32_t f, int32_t w, int32_t h, int32_t r) {
  (void)d, (void)o, (void)f, (void)w, (void)h, (void)r;
}
static void output_done(void *d, struct wl_output *o) { (void)d, (void)o; }
static const struct wl_output_listener output_listener = {
    .geometry = output_geometry, .mode = output_mode, .done = output_done, .scale = output_scale};

static void surface_output(WlWin *w, struct wl_output *o, int enter) {
  int before = win_scale(w);
  for (int i = 0; i < MAX_OUTPUTS; i++)
    if (o && outputs[i].out == o)
      w->outputs = enter ? w->outputs | 1u << i : w->outputs & ~(1u << i);
  if (win_scale(w) != before) {
    w->bar_dirty = 1;
    push_simple(w, UI_EXPOSE);
  }
}
static void surface_enter(void *data, struct wl_surface *s, struct wl_output *o) {
  (void)s;
  surface_output(data, o, 1);
}
static void surface_leave(void *data, struct wl_surface *s, struct wl_output *o) {
  (void)s;
  surface_output(data, o, 0);
}
static const struct wl_surface_listener surface_listener = {.enter = surface_enter,
                                                            .leave = surface_leave};

// ── Barra de título propia ───────────────────────────────────────────────────

static int bar_visible(const WlWin *w) { return w->own_bar && !w->full; }

static void bar_draw(WlWin *w) {
  Buffer *b = buffer_get(w->bar_bufs, w->w, BAR_H, win_scale(w), 0);
  if (!b)
    return; // se reintenta con el siguiente fotograma
  cairo_t *cr = cairo_create(b->sfc);
  cairo_set_source_rgb(cr, 0.12, 0.12, 0.15);
  cairo_paint(cr);

  PangoLayout *l = pango_cairo_create_layout(cr);
  PangoFontDescription *fd = pango_font_description_from_string("Sans Bold 10");
  pango_layout_set_font_description(l, fd);
  pango_font_description_free(fd);
  int text_w = w->w - 2 * (3 * BAR_BTN_W + 8), th; // centrado aunque los botones estén a un lado
  if (text_w > 0) {
    pango_layout_set_width(l, text_w * PANGO_SCALE);
    pango_layout_set_alignment(l, PANGO_ALIGN_CENTER);
    pango_layout_set_ellipsize(l, PANGO_ELLIPSIZE_MIDDLE);
    pango_layout_set_text(l, w->title, -1);
    pango_layout_get_pixel_size(l, NULL, &th);
    cairo_set_source_rgb(cr, 0.85, 0.85, 0.88);
    cairo_move_to(cr, 3 * BAR_BTN_W + 8, (BAR_H - th) / 2.0);
    pango_cairo_show_layout(cr, l);
  }
  g_object_unref(l);

  cairo_set_source_rgb(cr, 0.75, 0.75, 0.80);
  cairo_set_line_width(cr, 1.5);
  double y = BAR_H / 2.0, r = 5.0;
  double x = w->w - 2.5 * BAR_BTN_W; // minimizar
  cairo_move_to(cr, x - r, y + r);
  cairo_line_to(cr, x + r, y + r);
  x += BAR_BTN_W; // maximizar
  cairo_rectangle(cr, x - r, y - r, 2 * r, 2 * r);
  x += BAR_BTN_W; // cerrar
  cairo_move_to(cr, x - r, y - r);
  cairo_line_to(cr, x + r, y + r);
  cairo_move_to(cr, x + r, y - r);
  cairo_line_to(cr, x - r, y + r);
  cairo_stroke(cr);
  cairo_destroy(cr);
  cairo_surface_flush(b->sfc);

  wl_surface_set_buffer_scale(w->bar, b->scale);
  wl_surface_attach(w->bar, b->buf, 0, 0);
  wl_surface_damage_buffer(w->bar, 0, 0, INT32_MAX, INT32_MAX);
  wl_surface_commit(w->bar);
  b->busy = 1;
  w->bar_dirty = 0;
}

// Aplica la barra a la próxima confirmación de la ventana
static void bar_update(WlWin *w) {
  if (!w->bar_dirty)
    return;
  if (bar_visible(w)) {
    if (!w->bar) {
      w->bar = wl_compositor_create_surface(compositor);
      wl_surface_set_user_data(w->bar, w);
      w->bar_sub = wl_subcompositor_get_subsurface(subcompositor, w->bar, w->surface);
      wl_subsurface_set_position(w->bar_sub, 0, -BAR_H);
    }
    xdg_surface_set_window_geometry(w->xsurface, 0, -BAR_H, w->w, w->h + BAR_H);
    bar_draw(w);
  } else {
    if (w->bar) {
      wl_surface_attach(w->bar, NULL, 0, 0);
      wl_surface_commit(w->bar);
    }
    xdg_surface_set_window_geometry(w->xsurface, 0, 0, w->w, w->h);
    w->bar_dirty = 0;
  }
}

// Borde bajo el puntero (enum xdg_toplevel_resize_edge), solo con barra propia
static uint32_t edge_at(const WlWin *w) {
  if (!bar_visible(w) || w->maximized)
    return XDG_TOPLEVEL_RESIZE_EDGE_NONE;
  uint32_t e = XDG_TOPLEVEL_RESIZE_EDGE_NONE;
  if (ptr.x < EDGE)
    e |= XDG_TOPLEVEL_RESIZE_EDGE_LEFT;
  else if (ptr.x >= w->w - EDGE)
    e |= XDG_TOPLEVEL_RESIZE_EDGE_RIGHT;
  if (ptr.on_bar && ptr.y < EDGE)
    e |= XDG_TOPLEVEL_RESIZE_EDGE_TOP;
  else if (!ptr.on_bar && ptr.y >= w->h - EDGE)
    e |= XDG_TOPLEVEL_RESIZE_EDGE_BOTTOM;
  return e;
}

static void bar_click(WlWin *w, uint32_t serial, int button) {
  if (button == UB_RIGHT) {
    xdg_toplevel_show_window_menu(w->toplevel, seat, serial, (int)ptr.x, (int)ptr.y - BAR_H);
    return;
  }
  if (button != UB_LEFT)
    return;
  int from_right = (int)((w->w - ptr.x) / BAR_BTN_W);
  int toggle_max = from_right == 1;
  if (from_right == 0) {
    push_simple(w, UI_CLOSE);
  } else if (from_right == 2) {
    xdg_toplevel_set_minimized(w->toplevel);
  } else if (from_right > 2) {
    double t = now_ms();
    toggle_max = t - ptr.last_bar_click < DOUBLE_CLICK_MS;
    ptr.last_bar_click = toggle_max ? 0 : t;
    if (!toggle_max)
      xdg_toplevel_move(w->toplevel, seat, serial);
  }
  if (toggle_max) {
    if (w->maximized)
      xdg_toplevel_unset_maximized(w->toplevel);
    else
      xdg_toplevel_set_maximized(w->toplevel);
  }
}

// ── Ventanas ─────────────────────────────────────────────────────────────────

static void toplevel_configure(void *data, struct xdg_toplevel *t, int32_t width, int32_t height,
                               struct wl_array *states) {
  (void)t;
  WlWin *w = data;
  w->next_w = width;
  w->next_h = height;
  w->next_full = w->next_max = 0;
  const uint32_t *s = states->data;
  for (size_t i = 0; i < states->size / sizeof(*s); i++) {
    if (s[i] == XDG_TOPLEVEL_STATE_FULLSCREEN)
      w->next_full = 1;
    else if (s[i] == XDG_TOPLEVEL_STATE_MAXIMIZED)
      w->next_max = 1;
  }
}
static void toplevel_close(void *data, struct xdg_toplevel *t) {
  (void)t;
  push_simple(data, UI_CLOSE);
}
static const struct xdg_toplevel_listener toplevel_listener = {.configure = toplevel_configure,
                                                               .close = toplevel_close};

static void deco_configure(void *data, struct zxdg_toplevel_decoration_v1 *d, uint32_t mode) {
  (void)d;
  WlWin *w = data;
  int own = mode != ZXDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE;
  if (own != w->own_bar) {
    w->own_bar = own;
    w->bar_dirty = 1;
  }
}
static const struct zxdg_toplevel_decoration_v1_listener deco_listener = {.configure =
                                                                              deco_configure};

static void xsurface_configure(void *data, struct xdg_surface *xs, uint32_t serial) {
  WlWin *w = data;
  xdg_surface_ack_configure(xs, serial);
  int full_changed = w->next_full != w->full;
  w->full = w->next_full;
  w->maximized = w->next_max;
  int bar = bar_visible(w) ? BAR_H : 0;
  int nw = w->next_w > 0 ? w->next_w : w->float_w;
  int nh = w->next_h > 0 ? w->next_h - bar : w->float_h;
  if (nw < 1) nw = 1;
  if (nh < 1) nh = 1;
  if (!w->full && !w->maximized) {
    w->float_w = nw;
    w->float_h = nh;
  }
  if (nw != w->w || nh != w->h) {
    w->w = nw;
    w->h = nh;
    w->bar_dirty = 1;
    push((UiEvent){.type = UI_RESIZE, .win = win_id(w), .w = nw, .h = nh});
  }
  if (full_changed) {
    w->bar_dirty = 1;
    push((UiEvent){.type = UI_FULLSCREEN, .win = win_id(w), .on = w->full});
  }
  if (!w->configured || w->bar_dirty)
    push_simple(w, UI_EXPOSE);
  else
    wl_surface_commit(w->surface); // confirma el estado aunque no haya nada que dibujar
  w->configured = 1;
}
static const struct xdg_surface_listener xsurface_listener = {.configure = xsurface_configure};

static void frame_done(void *data, struct wl_callback *cb, uint32_t time) {
  (void)time;
  wl_callback_destroy(cb);
  ((WlWin *)data)->frame = NULL;
}
static const struct wl_callback_listener frame_listener = {.done = frame_done};

static void wl_win_close(WinId id) {
  WlWin *w = &wins[id];
  if (!w->surface)
    return;
  if (ptr.win == w)
    ptr.win = NULL;
  if (kb.win == w) {
    kb.win = NULL;
    kb.held = 0;
  }
  if (w->frame)
    wl_callback_destroy(w->frame);
  if (w->bar) {
    wl_subsurface_destroy(w->bar_sub);
    wl_surface_destroy(w->bar);
  }
  if (w->deco)
    zxdg_toplevel_decoration_v1_destroy(w->deco);
  xdg_toplevel_destroy(w->toplevel);
  xdg_surface_destroy(w->xsurface);
  wl_surface_destroy(w->surface);
  for (int i = 0; i < N_BUFFERS; i++) {
    buffer_free(&w->bufs[i]);
    buffer_free(&w->bar_bufs[i]);
  }
  memset(w, 0, sizeof(*w));
  wl_display_flush(dpy);
  // Sus eventos pendientes ya no significan nada
  for (int i = 0; i < q_len; i++) {
    UiEvent *ev = &queue[(q_head + i) % QUEUE];
    if (ev->win == id)
      ev->type = UI_NONE;
  }
}

static int wl_win_open(WinId id, int width, int height) {
  WlWin *w = &wins[id];
  w->w = w->float_w = width;
  w->h = w->float_h = height;
  w->own_bar = 1;
  w->bar_dirty = 1;
  w->surface = wl_compositor_create_surface(compositor);
  wl_surface_add_listener(w->surface, &surface_listener, w);
  w->xsurface = xdg_wm_base_get_xdg_surface(wm_base, w->surface);
  xdg_surface_add_listener(w->xsurface, &xsurface_listener, w);
  w->toplevel = xdg_surface_get_toplevel(w->xsurface);
  xdg_toplevel_add_listener(w->toplevel, &toplevel_listener, w);
  xdg_toplevel_set_app_id(w->toplevel, "c-slides");
  xdg_toplevel_set_title(w->toplevel, "C-Slides");
  xdg_toplevel_set_min_size(w->toplevel, MIN_W, MIN_H);
  if (deco_mgr) {
    w->deco = zxdg_decoration_manager_v1_get_toplevel_decoration(deco_mgr, w->toplevel);
    zxdg_toplevel_decoration_v1_add_listener(w->deco, &deco_listener, w);
    zxdg_toplevel_decoration_v1_set_mode(w->deco, ZXDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE);
  }
  wl_surface_commit(w->surface);
  // No se puede dibujar hasta el primer configure
  while (!w->configured)
    if (wl_display_dispatch(dpy) < 0) {
      wl_win_close(id);
      return -1;
    }
  return 0;
}

static void wl_win_title(WinId id, const char *title) {
  WlWin *w = &wins[id];
  snprintf(w->title, sizeof(w->title), "%s", title);
  xdg_toplevel_set_title(w->toplevel, title);
  if (bar_visible(w)) {
    w->bar_dirty = 1;
    push_simple(w, UI_EXPOSE);
  }
}

static void wl_fullscreen(int on) {
  if (on)
    xdg_toplevel_set_fullscreen(wins[WIN_MAIN].toplevel, NULL);
  else
    xdg_toplevel_unset_fullscreen(wins[WIN_MAIN].toplevel);
}

static cairo_t *wl_begin(WinId id) {
  WlWin *w = &wins[id];
  if (!w->configured || w->frame || broken)
    return NULL;
  w->cur = buffer_get(w->bufs, w->w, w->h, win_scale(w), 0);
  if (!w->cur)
    return NULL;
  w->cr = cairo_create(w->cur->sfc);
  return w->cr;
}

static void wl_end(WinId id) {
  WlWin *w = &wins[id];
  cairo_destroy(w->cr);
  w->cr = NULL;
  cairo_surface_flush(w->cur->sfc);
  bar_update(w);
  w->frame = wl_surface_frame(w->surface);
  wl_callback_add_listener(w->frame, &frame_listener, w);
  wl_surface_set_buffer_scale(w->surface, w->cur->scale);
  wl_surface_attach(w->surface, w->cur->buf, 0, 0);
  wl_surface_damage_buffer(w->surface, 0, 0, INT32_MAX, INT32_MAX);
  wl_surface_commit(w->surface);
  w->cur->busy = 1;
  w->cur = NULL;
  wl_display_flush(dpy);
}

// ── Puntero ──────────────────────────────────────────────────────────────────

static struct wl_cursor *cursor_find(const char *name) {
  static const char *const alias[][2] = {
      {"default", "left_ptr"},         {"pointer", "hand2"},
      {"n-resize", "top_side"},        {"s-resize", "bottom_side"},
      {"w-resize", "left_side"},       {"e-resize", "right_side"},
      {"nw-resize", "top_left_corner"}, {"ne-resize", "top_right_corner"},
      {"sw-resize", "bottom_left_corner"}, {"se-resize", "bottom_right_corner"},
  };
  struct wl_cursor *c = wl_cursor_theme_get_cursor(ptr.theme, name);
  for (size_t i = 0; !c && i < sizeof(alias) / sizeof(alias[0]); i++)
    if (strcmp(name, alias[i][0]) == 0)
      c = wl_cursor_theme_get_cursor(ptr.theme, alias[i][1]);
  return c ? c : wl_cursor_theme_get_cursor(ptr.theme, "left_ptr");
}

static void cursor_update(int force) {
  if (!ptr.win || !pointer)
    return;
  const char *name = "default";
  switch (edge_at(ptr.win)) {
  case XDG_TOPLEVEL_RESIZE_EDGE_TOP: name = "n-resize"; break;
  case XDG_TOPLEVEL_RESIZE_EDGE_BOTTOM: name = "s-resize"; break;
  case XDG_TOPLEVEL_RESIZE_EDGE_LEFT: name = "w-resize"; break;
  case XDG_TOPLEVEL_RESIZE_EDGE_RIGHT: name = "e-resize"; break;
  case XDG_TOPLEVEL_RESIZE_EDGE_TOP_LEFT: name = "nw-resize"; break;
  case XDG_TOPLEVEL_RESIZE_EDGE_TOP_RIGHT: name = "ne-resize"; break;
  case XDG_TOPLEVEL_RESIZE_EDGE_BOTTOM_LEFT: name = "sw-resize"; break;
  case XDG_TOPLEVEL_RESIZE_EDGE_BOTTOM_RIGHT: name = "se-resize"; break;
  default:
    if (ptr.hand && !ptr.on_bar && win_id(ptr.win) == WIN_MAIN)
      name = "pointer";
  }
  int scale = win_scale(ptr.win);
  if (!force && ptr.shown == name && ptr.theme_scale == scale)
    return;
  if (!ptr.theme || ptr.theme_scale != scale) {
    if (ptr.theme)
      wl_cursor_theme_destroy(ptr.theme);
    const char *env = getenv("XCURSOR_SIZE");
    int size = env ? atoi(env) : 0;
    if (size <= 0 || size > 256)
      size = 24;
    ptr.theme = wl_cursor_theme_load(getenv("XCURSOR_THEME"), size * scale, shm);
    ptr.theme_scale = scale;
  }
  struct wl_cursor *c = ptr.theme ? cursor_find(name) : NULL;
  if (!c)
    return; // sin tema de cursores: el del escritorio
  struct wl_cursor_image *img = c->images[0];
  if (!ptr.surface)
    ptr.surface = wl_compositor_create_surface(compositor);
  // El tema puede no tener ese tamaño: la imagen debe ser múltiplo de la escala
  if (img->width % (uint32_t)scale || img->height % (uint32_t)scale)
    scale = 1;
  wl_surface_set_buffer_scale(ptr.surface, scale);
  wl_surface_attach(ptr.surface, wl_cursor_image_get_buffer(img), 0, 0);
  wl_surface_damage_buffer(ptr.surface, 0, 0, INT32_MAX, INT32_MAX);
  wl_surface_commit(ptr.surface);
  wl_pointer_set_cursor(pointer, ptr.serial, ptr.surface, (int32_t)img->hotspot_x / scale,
                        (int32_t)img->hotspot_y / scale);
  ptr.shown = name;
}

static void wl_cursor_hand(int on) {
  ptr.hand = on;
  cursor_update(0);
}

static void push_motion(int inside) {
  push((UiEvent){.type = UI_MOTION, .win = win_id(ptr.win), .x = inside ? (int)ptr.x : -1,
                 .y = inside ? (int)ptr.y : -1});
}

static void pointer_enter(void *d, struct wl_pointer *p, uint32_t serial, struct wl_surface *s,
                          wl_fixed_t x, wl_fixed_t y) {
  (void)d, (void)p;
  WlWin *w = s ? wl_surface_get_user_data(s) : NULL;
  ptr.win = w;
  if (!w)
    return;
  ptr.on_bar = s == w->bar;
  ptr.serial = serial;
  ptr.x = wl_fixed_to_double(x);
  ptr.y = wl_fixed_to_double(y);
  ptr.smooth = 0;
  cursor_update(1);
  if (!ptr.on_bar)
    push_motion(1);
}
static void pointer_leave(void *d, struct wl_pointer *p, uint32_t serial, struct wl_surface *s) {
  (void)d, (void)p, (void)serial, (void)s;
  if (ptr.win && !ptr.on_bar)
    push_motion(0);
  ptr.win = NULL;
}
static void pointer_motion(void *d, struct wl_pointer *p, uint32_t time, wl_fixed_t x,
                           wl_fixed_t y) {
  (void)d, (void)p, (void)time;
  if (!ptr.win)
    return;
  ptr.x = wl_fixed_to_double(x);
  ptr.y = wl_fixed_to_double(y);
  cursor_update(0);
  if (!ptr.on_bar)
    push_motion(1);
}
static void push_button(int button) {
  // La ventana del presentador no usa el ratón
  if (ptr.win && !ptr.on_bar && win_id(ptr.win) == WIN_MAIN)
    push((UiEvent){.type = UI_BUTTON, .win = WIN_MAIN, .button = button, .x = (int)ptr.x,
                   .y = (int)ptr.y});
}
static void pointer_button(void *d, struct wl_pointer *p, uint32_t serial, uint32_t time,
                           uint32_t code, uint32_t state) {
  (void)d, (void)p, (void)time;
  if (!ptr.win || state != WL_POINTER_BUTTON_STATE_PRESSED)
    return;
  // Códigos de linux/input-event-codes.h: BTN_LEFT, BTN_RIGHT y BTN_MIDDLE
  int button = code == 0x110 ? UB_LEFT : code == 0x111 ? UB_RIGHT : code == 0x112 ? UB_MIDDLE : 0;
  if (!button)
    return;
  uint32_t edge = edge_at(ptr.win);
  if (button == UB_LEFT && edge != XDG_TOPLEVEL_RESIZE_EDGE_NONE)
    xdg_toplevel_resize(ptr.win->toplevel, seat, serial, edge);
  else if (ptr.on_bar)
    bar_click(ptr.win, serial, button);
  else
    push_button(button);
}
static void pointer_frame(void *d, struct wl_pointer *p) {
  (void)d, (void)p;
  int steps = ptr.steps;
  if (steps) {
    ptr.smooth = 0;
  } else {
    steps = (int)(ptr.smooth / TOUCHPAD_STEP);
    ptr.smooth -= steps * TOUCHPAD_STEP;
  }
  ptr.steps = 0;
  for (; steps > 0; steps--)
    push_button(UB_WHEEL_DOWN);
  for (; steps < 0; steps++)
    push_button(UB_WHEEL_UP);
}
static void pointer_axis(void *d, struct wl_pointer *p, uint32_t time, uint32_t axis,
                         wl_fixed_t v) {
  (void)time;
  if (axis != WL_POINTER_AXIS_VERTICAL_SCROLL)
    return;
  if (wl_pointer_get_version(p) >= WL_POINTER_FRAME_SINCE_VERSION) {
    ptr.smooth += wl_fixed_to_double(v);
  } else { // sin frame ni pasos: cada evento es uno
    ptr.steps = v > 0 ? 1 : -1;
    pointer_frame(d, p);
  }
}
static void pointer_axis_source(void *d, struct wl_pointer *p, uint32_t src) {
  (void)d, (void)p, (void)src;
}
static void pointer_axis_stop(void *d, struct wl_pointer *p, uint32_t time, uint32_t axis) {
  (void)d, (void)p, (void)time, (void)axis;
  ptr.smooth = 0;
}
static void pointer_axis_discrete(void *d, struct wl_pointer *p, uint32_t axis, int32_t steps) {
  (void)d, (void)p;
  if (axis == WL_POINTER_AXIS_VERTICAL_SCROLL)
    ptr.steps += steps;
}
static const struct wl_pointer_listener pointer_listener = {
    .enter = pointer_enter,
    .leave = pointer_leave,
    .motion = pointer_motion,
    .button = pointer_button,
    .axis = pointer_axis,
    .frame = pointer_frame,
    .axis_source = pointer_axis_source,
    .axis_stop = pointer_axis_stop,
    .axis_discrete = pointer_axis_discrete,
};

// ── Teclado ──────────────────────────────────────────────────────────────────

static void kb_keymap(void *d, struct wl_keyboard *k, uint32_t format, int32_t fd, uint32_t size) {
  (void)d, (void)k;
  char *str = format == WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1
                  ? mmap(NULL, size, PROT_READ, MAP_PRIVATE, fd, 0)
                  : MAP_FAILED;
  close(fd);
  if (str == MAP_FAILED)
    return;
  struct xkb_keymap *map = xkb_keymap_new_from_string(kb.ctx, str, XKB_KEYMAP_FORMAT_TEXT_V1,
                                                      XKB_KEYMAP_COMPILE_NO_FLAGS);
  munmap(str, size);
  struct xkb_state *state = map ? xkb_state_new(map) : NULL;
  if (!state) {
    xkb_keymap_unref(map);
    return;
  }
  xkb_state_unref(kb.state);
  xkb_keymap_unref(kb.map);
  kb.map = map;
  kb.state = state;
  kb.held = 0;
}

static xkb_keysym_t level0(xkb_keycode_t code, xkb_layout_index_t layout) {
  const xkb_keysym_t *syms;
  return xkb_keymap_key_get_syms_by_level(kb.map, code, layout, 0, &syms) > 0 ? syms[0]
                                                                             : XKB_KEY_NoSymbol;
}

// Tecla sin modificadores. Si la distribución activa no es latina (ruso,
// griego...), la de la primera que lo sea, para que valgan los atajos de letra.
static unsigned base_keysym(xkb_keycode_t code) {
  xkb_layout_index_t n = xkb_keymap_num_layouts_for_key(kb.map, code);
  xkb_layout_index_t cur = xkb_state_key_get_layout(kb.state, code);
  xkb_keysym_t sym = cur == XKB_LAYOUT_INVALID ? XKB_KEY_NoSymbol : level0(code, cur);
  if (sym < 0x100 || (sym >= 0xfd00 && sym <= 0xffff))
    return sym;
  for (xkb_layout_index_t i = 0; i < n; i++) {
    xkb_keysym_t s = level0(code, i);
    if (s != XKB_KEY_NoSymbol && s < 0x100)
      return s;
  }
  return sym;
}

static void key_text(xkb_keycode_t code, char *out, size_t size) {
  out[0] = '\0';
  if (kb.compose) { // teclas muertas
    xkb_compose_state_feed(kb.compose, xkb_state_key_get_one_sym(kb.state, code));
    switch (xkb_compose_state_get_status(kb.compose)) {
    case XKB_COMPOSE_COMPOSED:
      xkb_compose_state_get_utf8(kb.compose, out, size);
      xkb_compose_state_reset(kb.compose);
      return;
    case XKB_COMPOSE_CANCELLED:
      xkb_compose_state_reset(kb.compose);
      return;
    case XKB_COMPOSE_COMPOSING:
      return;
    default:
      break;
    }
  }
  xkb_state_key_get_utf8(kb.state, code, out, size);
}

static void kb_enter(void *d, struct wl_keyboard *k, uint32_t serial, struct wl_surface *s,
                     struct wl_array *keys) {
  (void)d, (void)k, (void)serial, (void)keys;
  kb.win = s ? wl_surface_get_user_data(s) : NULL;
}
static void kb_leave(void *d, struct wl_keyboard *k, uint32_t serial, struct wl_surface *s) {
  (void)d, (void)k, (void)serial, (void)s;
  kb.win = NULL;
  kb.held = 0;
}
static void kb_key(void *d, struct wl_keyboard *k, uint32_t serial, uint32_t time, uint32_t key,
                   uint32_t state) {
  (void)d, (void)k, (void)serial, (void)time;
  xkb_keycode_t code = key + 8; // evdev → xkb
  if (state != WL_KEYBOARD_KEY_STATE_PRESSED) {
    if (kb.held == code)
      kb.held = 0;
    return;
  }
  if (!kb.win || !kb.state)
    return;
  UiEvent ev = {.type = UI_KEY, .win = win_id(kb.win), .key = base_keysym(code)};
  ev.ctrl = xkb_state_mod_name_is_active(kb.state, XKB_MOD_NAME_CTRL, XKB_STATE_MODS_EFFECTIVE) > 0;
  ev.shift =
      xkb_state_mod_name_is_active(kb.state, XKB_MOD_NAME_SHIFT, XKB_STATE_MODS_EFFECTIVE) > 0;
  key_text(code, ev.text, sizeof(ev.text));
  push(ev);
  if (kb.rate > 0 && xkb_keymap_key_repeats(kb.map, code)) {
    kb.held = code;
    kb.repeat = ev;
    kb.next = now_ms() + kb.delay;
  }
}
static void kb_modifiers(void *d, struct wl_keyboard *k, uint32_t serial, uint32_t depressed,
                         uint32_t latched, uint32_t locked, uint32_t group) {
  (void)d, (void)k, (void)serial;
  if (kb.state)
    xkb_state_update_mask(kb.state, depressed, latched, locked, 0, 0, group);
}
static void kb_repeat_info(void *d, struct wl_keyboard *k, int32_t rate, int32_t delay) {
  (void)d, (void)k;
  kb.rate = rate;
  kb.delay = delay;
}
static const struct wl_keyboard_listener keyboard_listener = {
    .keymap = kb_keymap,
    .enter = kb_enter,
    .leave = kb_leave,
    .key = kb_key,
    .modifiers = kb_modifiers,
    .repeat_info = kb_repeat_info,
};

static void repeat_tick(void) {
  double now = now_ms();
  if (!kb.held || now < kb.next)
    return;
  push(kb.repeat);
  kb.next = now + 1000.0 / kb.rate; // desde ahora: un dibujado lento no acumula teclas
}

// ── Registro ─────────────────────────────────────────────────────────────────

static void pointer_gone(void) {
  if (!pointer)
    return;
  if (wl_pointer_get_version(pointer) >= WL_POINTER_RELEASE_SINCE_VERSION)
    wl_pointer_release(pointer);
  else
    wl_pointer_destroy(pointer);
  pointer = NULL;
  ptr.win = NULL;
}
static void keyboard_gone(void) {
  if (!keyboard)
    return;
  if (wl_keyboard_get_version(keyboard) >= WL_KEYBOARD_RELEASE_SINCE_VERSION)
    wl_keyboard_release(keyboard);
  else
    wl_keyboard_destroy(keyboard);
  keyboard = NULL;
  kb.win = NULL;
  kb.held = 0;
}

static void seat_capabilities(void *d, struct wl_seat *s, uint32_t caps) {
  (void)d;
  if (!(caps & WL_SEAT_CAPABILITY_POINTER)) {
    pointer_gone();
  } else if (!pointer) {
    pointer = wl_seat_get_pointer(s);
    wl_pointer_add_listener(pointer, &pointer_listener, NULL);
  }
  if (!(caps & WL_SEAT_CAPABILITY_KEYBOARD)) {
    keyboard_gone();
  } else if (!keyboard) {
    keyboard = wl_seat_get_keyboard(s);
    wl_keyboard_add_listener(keyboard, &keyboard_listener, NULL);
  }
}
static void seat_set_name(void *d, struct wl_seat *s, const char *name) {
  (void)d, (void)s, (void)name;
}
static const struct wl_seat_listener seat_listener = {.capabilities = seat_capabilities,
                                                      .name = seat_set_name};

static void wm_ping(void *d, struct xdg_wm_base *b, uint32_t serial) {
  (void)d;
  xdg_wm_base_pong(b, serial);
}
static const struct xdg_wm_base_listener wm_listener = {.ping = wm_ping};

static uint32_t at_most(uint32_t a, uint32_t b) { return a < b ? a : b; }

static void registry_global(void *d, struct wl_registry *r, uint32_t name, const char *iface,
                            uint32_t v) {
  (void)d;
  if (strcmp(iface, wl_compositor_interface.name) == 0 && v >= 4) {
    compositor = wl_registry_bind(r, name, &wl_compositor_interface, 4);
  } else if (strcmp(iface, wl_subcompositor_interface.name) == 0) {
    subcompositor = wl_registry_bind(r, name, &wl_subcompositor_interface, 1);
  } else if (strcmp(iface, wl_shm_interface.name) == 0) {
    shm = wl_registry_bind(r, name, &wl_shm_interface, 1);
  } else if (strcmp(iface, xdg_wm_base_interface.name) == 0) {
    wm_base = wl_registry_bind(r, name, &xdg_wm_base_interface, 1);
    xdg_wm_base_add_listener(wm_base, &wm_listener, NULL);
  } else if (strcmp(iface, zxdg_decoration_manager_v1_interface.name) == 0) {
    deco_mgr = wl_registry_bind(r, name, &zxdg_decoration_manager_v1_interface, 1);
  } else if (strcmp(iface, wl_seat_interface.name) == 0 && !seat) {
    seat = wl_registry_bind(r, name, &wl_seat_interface, at_most(v, 7));
    seat_name = name;
    wl_seat_add_listener(seat, &seat_listener, NULL);
  } else if (strcmp(iface, wl_output_interface.name) == 0 && v >= 2) {
    for (int i = 0; i < MAX_OUTPUTS; i++) {
      if (outputs[i].out)
        continue;
      outputs[i] = (Output){.name = name, .scale = 1};
      outputs[i].out = wl_registry_bind(r, name, &wl_output_interface, 2);
      wl_output_add_listener(outputs[i].out, &output_listener, &outputs[i]);
      break;
    }
  }
}
static void registry_remove(void *d, struct wl_registry *r, uint32_t name) {
  (void)d, (void)r;
  for (int i = 0; i < MAX_OUTPUTS; i++) {
    if (!outputs[i].out || outputs[i].name != name)
      continue;
    wl_output_destroy(outputs[i].out);
    outputs[i].out = NULL;
    for (int j = 0; j < WIN_COUNT; j++)
      wins[j].outputs &= ~(1u << i);
  }
  if (seat && name == seat_name) {
    pointer_gone();
    keyboard_gone();
    wl_seat_destroy(seat);
    seat = NULL;
  }
}
static const struct wl_registry_listener registry_listener = {.global = registry_global,
                                                              .global_remove = registry_remove};

static void wl_close(void) {
  pointer_gone();
  keyboard_gone();
  if (ptr.surface)
    wl_surface_destroy(ptr.surface);
  if (ptr.theme)
    wl_cursor_theme_destroy(ptr.theme);
  xkb_compose_state_unref(kb.compose);
  xkb_state_unref(kb.state);
  xkb_keymap_unref(kb.map);
  xkb_context_unref(kb.ctx);
  for (int i = 0; i < MAX_OUTPUTS; i++)
    if (outputs[i].out)
      wl_output_destroy(outputs[i].out);
  if (seat) wl_seat_destroy(seat);
  if (deco_mgr) zxdg_decoration_manager_v1_destroy(deco_mgr);
  if (wm_base) xdg_wm_base_destroy(wm_base);
  if (shm) wl_shm_destroy(shm);
  if (subcompositor) wl_subcompositor_destroy(subcompositor);
  if (compositor) wl_compositor_destroy(compositor);
  wl_registry_destroy(registry);
  wl_display_flush(dpy);
  wl_display_disconnect(dpy);
  memset(&ptr, 0, sizeof(ptr));
  memset(&kb, 0, sizeof(kb));
  memset(outputs, 0, sizeof(outputs));
  seat = NULL;
  deco_mgr = NULL;
  wm_base = NULL;
  shm = NULL;
  subcompositor = NULL;
  compositor = NULL;
  registry = NULL;
  dpy = NULL;
  q_len = broken = 0;
}

static int wl_open(void) {
  // Sin estas variables, libwayland probaría con wayland-0, que puede ser de otra sesión
  if (!getenv("WAYLAND_DISPLAY") && !getenv("WAYLAND_SOCKET"))
    return -1;
  dpy = wl_display_connect(NULL);
  if (!dpy)
    return -1;
  setlocale(LC_CTYPE, "");
  kb.rate = 25;
  kb.delay = 400;
  kb.ctx = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
  if (kb.ctx) {
    struct xkb_compose_table *table = xkb_compose_table_new_from_locale(
        kb.ctx, setlocale(LC_CTYPE, NULL), XKB_COMPOSE_COMPILE_NO_FLAGS);
    if (table)
      kb.compose = xkb_compose_state_new(table, XKB_COMPOSE_STATE_NO_FLAGS);
    xkb_compose_table_unref(table);
  }
  registry = wl_display_get_registry(dpy);
  wl_registry_add_listener(registry, &registry_listener, NULL);
  // Primera vuelta: interfaces. Segunda: sus datos (escalas, teclado)
  int ok = wl_display_roundtrip(dpy) >= 0 && wl_display_roundtrip(dpy) >= 0;
  if (!ok || !kb.ctx || !compositor || !subcompositor || !shm || !wm_base) {
    wl_close();
    return -1;
  }
  return 0;
}

// ── Bucle ────────────────────────────────────────────────────────────────────

static int wl_next_event(UiEvent *out) {
  if (!broken && wl_display_dispatch_pending(dpy) < 0)
    connection_lost();
  repeat_tick();
  while (q_len > 0) {
    *out = queue[q_head];
    q_head = (q_head + 1) % QUEUE;
    q_len--;
    if (out->type != UI_NONE)
      return 1;
  }
  return 0;
}

static void wl_wait(int fd, int ms) {
  if (broken || q_len > 0)
    return;
  while (wl_display_prepare_read(dpy) != 0) {
    if (wl_display_dispatch_pending(dpy) < 0) {
      connection_lost();
      return;
    }
  }
  if (q_len > 0) {
    wl_display_cancel_read(dpy);
    return;
  }
  if (kb.held) {
    double left = kb.next - now_ms();
    if (left < ms)
      ms = left > 0 ? (int)left + 1 : 0;
  }
  // Con el socket lleno queda algo por enviar: esperar también a que admita más
  short events = POLLIN;
  if (wl_display_flush(dpy) < 0 && errno == EAGAIN)
    events |= POLLOUT;
  struct pollfd pfd[2] = {{.fd = wl_display_get_fd(dpy), .events = events},
                          {.fd = fd, .events = POLLIN}};
  int n = poll(pfd, fd >= 0 ? 2 : 1, ms);
  if (n > 0 && (pfd[0].revents & (POLLIN | POLLERR | POLLHUP))) {
    if (wl_display_read_events(dpy) < 0) {
      connection_lost();
      return;
    }
  } else {
    wl_display_cancel_read(dpy);
  }
  if (wl_display_dispatch_pending(dpy) < 0)
    connection_lost();
}

const Platform platform_wayland = {
    .name = "wayland",
    .open = wl_open,
    .close = wl_close,
    .win_open = wl_win_open,
    .win_close = wl_win_close,
    .win_title = wl_win_title,
    .fullscreen = wl_fullscreen,
    .cursor_hand = wl_cursor_hand,
    .begin = wl_begin,
    .end = wl_end,
    .next_event = wl_next_event,
    .wait = wl_wait,
};
