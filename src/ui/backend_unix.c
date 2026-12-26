#include "../core/internal.h" // Para WIN_W, WIN_H, etc.
#include "../render/render_links.h"
#include "backend.h"
#include "filegrid.h"
#include "filepicker.h"
#include "platform.h"
#include "presenter.h"
#include "remote.h"
#include "tabs.h"
#include <limits.h>
#include <locale.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define OVERVIEW_COLS 4
#define DOUBLE_CLICK_MS 400.0
#define RELOAD_CHECK_MS 500.0
#define FRAME_MS 15.0

typedef enum { MODE_PRESENTER, MODE_PICKER, MODE_FILES } Mode;

static double get_time_ms(void) {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec / 1000000.0;
}

static const char *base_name(const char *p) {
  const char *s = strrchr(p, '/');
  return s ? s + 1 : p;
}

static const Platform *plat;

static void set_title(WinId win, const char *name) {
  char title[700];
  snprintf(title, sizeof(title), "C-Slides \xE2\x80\x94 %s", name);
  plat->win_title(win, title);
}

// Cambia de pestaña: reinicia temporización para no disparar kiosk/transiciones
static void activate_tab(TabSet *ts, int idx) {
  if (idx < 0 || idx >= ts->n)
    return;
  ts->active = idx;
  Tab *t = &ts->tabs[idx];
  t->slide_start_time = get_time_ms();
  t->s->transition_type = TRANS_NONE;
  t->last_printed_slide = -1;
}

// Recarga en caliente de una pestaña si el archivo cambió
static int reload_tab(Tab *t) {
  Slider *s = t->s;
  struct stat st;
  if (stat(s->filepath, &st) != 0 || (long long)st.st_mtime <= s->last_mtime)
    return 0;
  Slider *new_s = slider_load(s->filepath);
  if (!new_s)
    return 0;
  // Conservar propiedades pasadas por CLI
  new_s->theme_storage = s->theme_storage;
  new_s->theme = &new_s->theme_storage;
  strncpy(new_s->font_family, s->font_family, sizeof(new_s->font_family) - 1);
  new_s->font_scale = s->font_scale;
  new_s->kiosk_interval_ms = s->kiosk_interval_ms;
  new_s->hide_num = s->hide_num;
  if (s->transition_ms_cli) {
    new_s->transition_ms = s->transition_ms;
    new_s->transition_ms_cli = 1;
  }
  slider_free(s);
  t->s = new_s;
  int n = slider_get_count(new_s);
  if (t->current >= n)
    t->current = n - 1;
  if (t->current < 0)
    t->current = 0;
  t->last_printed_slide = -1; // Forzar refresco de notas en consola
  fprintf(stderr, "[slides] Diapositivas recargadas automáticamente "
                  "(hot reload)\n");
  return 1;
}

// Directorio inicial del selector: carpeta del archivo activo, o NULL (cwd)
static void picker_start_dir(TabSet *ts, char *out, size_t n) {
  out[0] = '\0';
  Tab *t = tabs_active(ts);
  if (!t)
    return;
  char real[PATH_MAX];
  if (!realpath(t->s->filepath, real))
    return;
  char *slash = strrchr(real, '/');
  if (!slash)
    return;
  if (slash == real)
    slash[1] = '\0';
  else
    *slash = '\0';
  snprintf(out, n, "%s", real);
}

static int tab_is_open(const char *path, void *ctx) {
  return tabs_find((const TabSet *)ctx, path) >= 0;
}

// Abre path en una pestaña (o activa la que ya lo tiene). Devuelve NULL si todo
// fue bien, o el mensaje de error a mostrar.
static const char *open_in_tab(TabSet *ts, const char *path,
                               void (*configure)(Slider *)) {
  int idx = tabs_find(ts, path);
  if (idx < 0) {
    if (ts->n >= MAX_TABS)
      return "Demasiadas pestañas abiertas";
    Slider *ns = slider_load(path);
    if (!ns)
      return "No se pudo cargar el archivo";
    if (configure)
      configure(ns);
    idx = tabs_add(ts, ns, get_time_ms());
  }
  activate_tab(ts, idx);
  return NULL;
}

// Abre la URL (ya validada por links_hit) en el navegador, sin shell y sin
// dejar procesos zombi
static void open_url(const char *url) {
  fprintf(stderr, "[slides] Abriendo %s\n", url);
  pid_t pid = fork();
  if (pid == 0) {
    if (fork() == 0) {
      setsid();
      execlp("xdg-open", "xdg-open", url, (char *)NULL);
      perror("[slides] xdg-open");
    }
    _exit(0);
  }
  if (pid > 0)
    waitpid(pid, NULL, 0);
}

static void go_prev(Tab *t, Slider *s) {
  if (t->current > 0) {
    s->transition_from = t->current;
    s->transition_type = s->slides[t->current - 1].transition;
    t->current--;
    t->slide_start_time = get_time_ms();
  }
}

static void go_next(Tab *t, Slider *s, int n_slides) {
  if (t->current < n_slides - 1) {
    s->transition_from = t->current;
    s->transition_type = s->slides[t->current + 1].transition;
    t->current++;
    t->slide_start_time = get_time_ms();
  }
}

// ── Control remoto (--remote) ────────────────────────────────────────────────

static volatile sig_atomic_t quit_signal = 0;
static void on_quit_signal(int sig) {
  (void)sig;
  quit_signal = 1;
}

static const char *remote_sock_cfg = NULL;
static char remote_root_cfg[PATH_MAX];
static int remote_wanted = 0;

void backend_enable_remote(const char *sock_path, const char *root) {
  remote_wanted = 1;
  remote_sock_cfg = sock_path;
  snprintf(remote_root_cfg, sizeof(remote_root_cfg), "%s", root ? root : ".");
}

// Navegación pedida por el remoto: cierra vista general/menú de temas y aplica la
// misma transición que el teclado
static void remote_nav(Tab *t, RemoteCmdKind kind, int arg) {
  Slider *s = t->s;
  int n = slider_get_count(s);
  if (n <= 0)
    return;
  t->overview = 0;
  t->tm.open = 0;
  int target = t->current;
  if (kind == RC_NEXT) target = t->current + 1;
  else if (kind == RC_PREV) target = t->current - 1;
  else if (kind == RC_FIRST) target = 0;
  else if (kind == RC_LAST) target = n - 1;
  else if (kind == RC_GOTO) target = arg;
  if (target < 0) target = 0;
  if (target > n - 1) target = n - 1;
  if (target == t->current) {
    s->transition_type = TRANS_NONE;
    return;
  }
  s->transition_from = t->current;
  s->transition_type = s->slides[target].transition;
  t->current = target;
  t->slide_start_time = get_time_ms();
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

static const char *mode_name(Mode m) {
  return m == MODE_PICKER ? "picker" : m == MODE_FILES ? "files" : "presenter";
}

// Respuesta JSON con el estado actual (o el error)
static void remote_status_json(TabSet *ts, Mode mode, const Remote *r,
                               int view_w, int view_h, const char *err, char *out, size_t n) {
  size_t o = 0;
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
  PUTSTR(r->root);
  PUT(",\"mode\":\"%s\",\"tabs\":[", mode_name(mode));
  for (int i = 0; i < ts->n; i++) {
    char real[PATH_MAX];
    const char *fp = ts->tabs[i].s->filepath;
    if (realpath(fp, real))
      fp = real;
    if (i) PUT(",");
    PUTSTR(fp);
  }
  PUT("]");
  Tab *t = tabs_active(ts);
  if (t) {
    Slider *s = t->s;
    int cnt = slider_get_count(s);
    char real[PATH_MAX], heading[256];
    const char *fp = realpath(s->filepath, real) ? real : s->filepath;
    heading[0] = '\0';
    const char *notes = "";
    if (t->current >= 0 && t->current < cnt) {
      slide_heading(&s->slides[t->current], heading, sizeof(heading));
      if (s->slides[t->current].notes)
        notes = s->slides[t->current].notes;
    }
    PUT(",\"file\":");
    PUTSTR(fp);
    PUT(",\"name\":");
    PUTSTR(base_name(fp));
    PUT(",\"slide\":%d,\"count\":%d,\"rev\":%u,\"title\":", t->current, cnt,
        presenter_rev(s, view_w, view_h));
    PUTSTR(heading);
    PUT(",\"notes\":");
    PUTSTR(notes);
  } else {
    PUT(",\"file\":null,\"slide\":0,\"count\":0");
  }
  PUT("}");
#undef PUT
#undef PUTSTR
  if (o >= n && n > 2) // truncado: al menos JSON válido
    snprintf(out, n, "{\"ok\":false,\"error\":\"respuesta demasiado grande\"}");
}

// Responde a `preview`: miniatura JPG en base64. Devuelve NULL si fue bien, o el
// mensaje de error (entonces no ha respondido).
static const char *remote_preview(int client, Slider *s, const RemoteCmd *rc,
                                  int view_w, int view_h) {
  if (rc->arg >= slider_get_count(s))
    return "esa diapositiva no existe";
  unsigned char *jpg;
  size_t len = slider_preview_jpg(s, rc->arg, view_w, view_h, rc->width, 80, &jpg);
  if (!len)
    return "no se pudo dibujar la miniatura";
  gchar *b64 = g_base64_encode(jpg, len);
  free(jpg);
  gchar *json = g_strdup_printf("{\"ok\":true,\"slide\":%d,\"rev\":%u,\"jpg\":\"%s\"}",
                                rc->arg, presenter_rev(s, view_w, view_h), b64);
  remote_reply(client, json);
  g_free(json);
  g_free(b64);
  return NULL;
}

// ── Ventana del presentador (P o --presenter) ───────────────────────────────

#define PRESENTER_WIN_W 1100
#define PRESENTER_WIN_H 650

static int presenter_wanted = 0;
void backend_enable_presenter(void) { presenter_wanted = 1; }

typedef struct {
  int open;
  int w, h, dirty;
  double start;  // origen del cronómetro
  long last_sec; // último segundo dibujado
  PresenterView view;
} PresenterWin;

static void presenter_open(PresenterWin *p) {
  if (plat->win_open(WIN_PRESENTER, PRESENTER_WIN_W, PRESENTER_WIN_H) != 0)
    return;
  p->open = 1;
  p->w = PRESENTER_WIN_W;
  p->h = PRESENTER_WIN_H;
  set_title(WIN_PRESENTER, "Presentador");
  p->start = get_time_ms();
  p->dirty = 1;
}

static void presenter_close(PresenterWin *p) {
  if (!p->open)
    return;
  presenter_free(&p->view);
  plat->win_close(WIN_PRESENTER);
  p->open = 0;
}

static void presenter_draw(PresenterWin *p, Tab *t, int view_w, int view_h) {
  cairo_t *cr = plat->begin(WIN_PRESENTER);
  if (!cr)
    return; // sigue pendiente
  char clock[16];
  time_t now = time(NULL);
  strftime(clock, sizeof(clock), "%H:%M", localtime(&now));
  double elapsed = get_time_ms() - p->start;
  presenter_render(&p->view, cr, p->w, p->h, t ? t->s : NULL, t ? t->current : 0,
                   view_w, view_h, elapsed, clock);
  plat->end(WIN_PRESENTER);
  p->last_sec = (long)(elapsed / 1000.0);
  p->dirty = 0;
}

// ── Plataforma ───────────────────────────────────────────────────────────────

static const char *platform_name = NULL; // NULL = automática

int backend_select(const char *name) {
  if (strcmp(name, "auto") != 0 && strcmp(name, "x11") != 0 && strcmp(name, "wayland") != 0)
    return -1;
  platform_name = strcmp(name, "auto") == 0 ? NULL : name;
  return 0;
}

static int platform_open(void) {
  const Platform *all[] = {
#ifdef HAVE_WAYLAND
      &platform_wayland, // solo conecta si la sesión es Wayland
#endif
#ifdef HAVE_X11
      &platform_x11,
#endif
  };
  int built = 0;
  for (size_t i = 0; i < sizeof(all) / sizeof(all[0]); i++) {
    if (platform_name && strcmp(platform_name, all[i]->name) != 0)
      continue;
    built = 1;
    if (all[i]->open() == 0) {
      plat = all[i];
      return 0;
    }
  }
  if (!built)
    fprintf(stderr, "Este slides se compiló sin soporte para %s\n", platform_name);
  else
    fprintf(stderr, "No se pudo abrir la pantalla (%s)\n",
            platform_name ? platform_name : "ni Wayland ni X11");
  return -1;
}

int backend_run(Slider **initial, int n_initial, void (*configure)(Slider *)) {
  TabSet ts;
  tabs_init(&ts);
  for (int i = 0; i < n_initial; i++)
    if (initial && initial[i])
      tabs_add(&ts, initial[i], get_time_ms());
  if (ts.n > 0)
    ts.active = 0;

  setlocale(LC_CTYPE, "");
  if (platform_open() != 0) {
    tabs_free(&ts);
    return 1;
  }
  int win_w = WIN_W, win_h = WIN_H;
  if (plat->win_open(WIN_MAIN, win_w, win_h) != 0) {
    fputs("No se pudo crear la ventana\n", stderr);
    plat->close();
    tabs_free(&ts);
    return 1;
  }

  int running = 1, dirty = 1, fullscreen = 0;
  Mode mode = MODE_PRESENTER;
  FilePicker fp;
  int fp_ready = 0;
  FileGrid fg;                    // vista de carpeta (Ctrl+A)
  int fg_ready = 0;
  Mode fg_back = MODE_PRESENTER;  // modo al que vuelve Esc
  int title_dirty = 1;
  double last_click_time = 0;
  int last_click_x = -100, last_click_y = -100;
  int mouse_x = -1, mouse_y = -1;
  int hand = 0, was_animating = 0;

  if (ts.n == 0) {
    fp_init(&fp, NULL);
    fp_ready = 1;
    mode = MODE_PICKER;
  }

  double last_check_time = 0; // Para controlar el intervalo de recarga

  Remote remote;
  remote.fd = -1;
  if (remote_wanted && remote_open(&remote, remote_sock_cfg, remote_root_cfg) == 0) {
    // SIGINT/SIGTERM cierran limpio para borrar el socket
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = on_quit_signal;
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);
  }

  PresenterWin pw = {0};
  if (presenter_wanted)
    presenter_open(&pw);

  while (running) {
    UiEvent ev;
    while (running && plat->next_event(&ev)) {
      // La ventana del presentador solo comparte el teclado con la principal
      if (ev.win == WIN_PRESENTER) {
        if (!pw.open)
          continue; // eventos rezagados de una ventana ya cerrada
        if (ev.type == UI_EXPOSE) {
          pw.dirty = 1;
        } else if (ev.type == UI_RESIZE) {
          pw.w = ev.w;
          pw.h = ev.h;
          pw.dirty = 1;
        } else if (ev.type == UI_CLOSE || (ev.type == UI_KEY && ev.key == UK_Escape)) {
          presenter_close(&pw);
        }
        if (!pw.open || ev.type != UI_KEY || mode != MODE_PRESENTER)
          continue;
      }

      Tab *t = tabs_active(&ts);
      Slider *s = t ? t->s : NULL;
      int n_slides = s ? slider_get_count(s) : 0;
      int bar_h = (mode == MODE_PRESENTER && !fullscreen && ts.n >= 2)
                      ? TAB_BAR_H : 0;
      int view_h = win_h - bar_h;

      if (ev.type == UI_KEY && mode == MODE_PICKER) {
        unsigned ks = ev.key;
        int ctrl = ev.ctrl;
        FPResult r = FP_NONE;
        if (ctrl && ks == UK_h) {
          r = fp_key(&fp, FPK_TOGGLE_HIDDEN, NULL);
        } else if (ctrl && ks == UK_a) {
          // Ver la carpeta del selector como cuadrícula
          if (fg_ready)
            fg_free(&fg);
          fg_init(&fg, fp.dir, NULL);
          fg_ready = 1;
          fg_back = MODE_PICKER;
          mode = MODE_FILES;
          title_dirty = dirty = 1;
        } else if (ks == UK_Up || ks == UK_KP_Up) r = fp_key(&fp, FPK_UP, NULL);
        else if (ks == UK_Down || ks == UK_KP_Down) r = fp_key(&fp, FPK_DOWN, NULL);
        else if (ks == UK_Prior || ks == UK_KP_Prior) r = fp_key(&fp, FPK_PAGEUP, NULL);
        else if (ks == UK_Next || ks == UK_KP_Next) r = fp_key(&fp, FPK_PAGEDOWN, NULL);
        else if (ks == UK_Home) r = fp_key(&fp, FPK_HOME, NULL);
        else if (ks == UK_End) r = fp_key(&fp, FPK_END, NULL);
        else if (ks == UK_Return || ks == UK_KP_Enter) r = fp_key(&fp, FPK_ENTER, NULL);
        else if (ks == UK_BackSpace) r = fp_key(&fp, FPK_BACKSPACE, NULL);
        else if (ks == UK_Escape) r = fp_key(&fp, FPK_ESCAPE, NULL);
        else if (!ctrl) {
          if (ev.text[0])
            r = fp_key(&fp, FPK_TEXT, ev.text);
        }
        if (r == FP_REDRAW)
          dirty = 1;
        else if (r == FP_CANCEL) {
          if (ts.n > 0) {
            mode = MODE_PRESENTER;
            title_dirty = dirty = 1;
          } else {
            running = 0;
          }
        } else if (r == FP_CHOSEN) {
          Slider *ns = slider_load(fp_chosen_path(&fp));
          if (!ns) {
            char msg[PATH_MAX + 64];
            snprintf(msg, sizeof(msg), "No se pudo cargar: %s",
                     base_name(fp_chosen_path(&fp)));
            fp_set_status(&fp, msg);
            dirty = 1;
          } else {
            if (configure)
              configure(ns);
            if (tabs_add(&ts, ns, get_time_ms()) < 0) {
              fp_set_status(&fp, "Demasiadas pestañas abiertas");
            } else {
              activate_tab(&ts, ts.active);
              mode = MODE_PRESENTER;
            }
            title_dirty = dirty = 1;
          }
        }
        continue;
      }

      if (mode == MODE_FILES && (ev.type == UI_KEY || ev.type == UI_BUTTON)) {
        int open_sel = 0, close = 0, to_picker = 0;
        fg_set_status(&fg, NULL);
        if (ev.type == UI_KEY) {
          unsigned ks = ev.key;
          int ctrl = ev.ctrl;
          if (ctrl && ks == UK_o) to_picker = 1;
          else if (ks == UK_Escape || (ctrl && ks == UK_a)) close = 1;
          else if (ks == UK_Return || ks == UK_KP_Enter || ks == UK_space) open_sel = 1;
          else if (ks == UK_Right || ks == UK_Tab) fg_move(&fg, 1, 0);
          else if (ks == UK_Left || ks == UK_ISO_Left_Tab) fg_move(&fg, -1, 0);
          else if (ks == UK_Down) fg_move(&fg, 0, 1);
          else if (ks == UK_Up) fg_move(&fg, 0, -1);
          else if (ks == UK_Next) fg_select(&fg, fg.sel + FILEGRID_COLS * FILEGRID_ROWS);
          else if (ks == UK_Prior) fg_select(&fg, fg.sel - FILEGRID_COLS * FILEGRID_ROWS);
          else if (ks == UK_Home) fg_select(&fg, 0);
          else if (ks == UK_End) fg_select(&fg, fg.n - 1);
          else if (ks == UK_q) running = 0;
        } else if (ev.button == UB_LEFT) {
          int idx = fg_hit(&fg, win_w, win_h, ev.x, ev.y);
          if (idx >= 0) {
            fg_select(&fg, idx);
            open_sel = 1;
          }
        } else if (ev.button == UB_RIGHT) close = 1;
        else if (ev.button == UB_WHEEL_UP) fg_move(&fg, 0, -1);
        else if (ev.button == UB_WHEEL_DOWN) fg_move(&fg, 0, 1);

        char path[PATH_MAX];
        if (open_sel && fg_selected_path(&fg, path, sizeof(path))) {
          const char *err = open_in_tab(&ts, path, configure);
          fg_set_status(&fg, err);
          if (!err)
            mode = MODE_PRESENTER;
        } else if (to_picker) {
          if (fp_ready)
            fp_free(&fp);
          fp_init(&fp, fg.dir);
          fp_ready = 1;
          mode = MODE_PICKER;
        } else if (close) {
          mode = fg_back;
          if (mode == MODE_PRESENTER)
            activate_tab(&ts, ts.active); // reinicia el temporizador del kiosk
        }
        title_dirty = dirty = 1;
        continue;
      }

      if (ev.type == UI_KEY && t) {
        unsigned ks = ev.key;
        int ctrl = ev.ctrl;
        int shift = ev.shift;
        // Atajos de pestañas (antes de Tab / PageUp / PageDown)
        if (ctrl && ks == UK_o) {
          char dir[PATH_MAX];
          picker_start_dir(&ts, dir, sizeof(dir));
          if (fp_ready)
            fp_free(&fp);
          fp_init(&fp, dir[0] ? dir : NULL);
          fp_ready = 1;
          mode = MODE_PICKER;
          title_dirty = dirty = 1;
        } else if (ctrl && ks == UK_a) {
          char dir[PATH_MAX];
          picker_start_dir(&ts, dir, sizeof(dir));
          if (fg_ready)
            fg_free(&fg);
          fg_init(&fg, dir[0] ? dir : NULL, base_name(s->filepath));
          fg_ready = 1;
          fg_back = MODE_PRESENTER;
          mode = MODE_FILES;
          title_dirty = dirty = 1;
        } else if (ctrl && ks == UK_w) {
          tabs_close(&ts, ts.active);
          if (ts.n == 0) {
            if (fp_ready)
              fp_free(&fp);
            fp_init(&fp, NULL);
            fp_ready = 1;
            mode = MODE_PICKER;
          } else {
            activate_tab(&ts, ts.active);
          }
          title_dirty = dirty = 1;
        } else if (ctrl && ((ks == UK_Tab && !shift) || ks == UK_Next)) {
          tabs_next(&ts);
          activate_tab(&ts, ts.active);
          title_dirty = dirty = 1;
        } else if (ctrl && ((ks == UK_Tab && shift) || ks == UK_ISO_Left_Tab ||
                            ks == UK_Prior)) {
          tabs_prev(&ts);
          activate_tab(&ts, ts.active);
          title_dirty = dirty = 1;
        } else if (ctrl && ks >= UK_1 && ks <= UK_9) {
          int idx = (int)(ks - UK_1);
          if (idx < ts.n) {
            activate_tab(&ts, idx);
            title_dirty = dirty = 1;
          }
        } else if (t->tm.open) {
          // Menú de temas abierto: captura la navegación
          if (ks == UK_Escape || ks == UK_t) {
            t->tm.open = 0;
            dirty = 1;
          } else if (ks == UK_Return || ks == UK_KP_Enter || ks == UK_space) {
            thememenu_apply(&t->tm, s, t->tm.sel);
            dirty = 1;
          } else if (ks == UK_Right || ks == UK_Tab) {
            dirty |= thememenu_move(&t->tm, 1, 0);
          } else if (ks == UK_Left || ks == UK_ISO_Left_Tab) {
            dirty |= thememenu_move(&t->tm, -1, 0);
          } else if (ks == UK_Down) {
            dirty |= thememenu_move(&t->tm, 0, 1);
          } else if (ks == UK_Up) {
            dirty |= thememenu_move(&t->tm, 0, -1);
          } else if (ks == UK_Home) {
            t->tm.sel = 0;
            dirty = 1;
          } else if (ks == UK_End) {
            t->tm.sel = thememenu_count(&t->tm) - 1;
            dirty = 1;
          } else if (ks == UK_q) {
            running = 0;
          }
        } else if (ks == UK_t) {
          t->overview = 0;
          thememenu_open(&t->tm, s);
          dirty = 1;
        } else if (ks == UK_Tab) {
          t->overview = !t->overview;
          if (t->overview)
            s->transition_type = TRANS_NONE;
          dirty = 1;
        } else if (t->overview) {
          if (ks == UK_Escape) {
            t->overview = 0;
            s->transition_type = TRANS_NONE;
            dirty = 1;
          } else if (ks == UK_Right || ks == UK_Down) {
            if (t->current < n_slides - 1) {
              t->current++;
              dirty = 1;
            }
          } else if (ks == UK_Left || ks == UK_Up) {
            if (t->current > 0) {
              t->current--;
              dirty = 1;
            }
          } else if (ks == UK_Home) {
            t->current = 0;
            dirty = 1;
          } else if (ks == UK_End) {
            t->current = n_slides - 1;
            dirty = 1;
          } else if (ks == UK_Return || ks == UK_space) {
            t->overview = 0;
            s->transition_type = TRANS_NONE;
            t->slide_start_time = get_time_ms();
            dirty = 1;
          }
        } else if ((ks == UK_plus || ks == UK_equal || ks == UK_KP_Add) && ctrl) {
          t->zoom *= 1.2;
          if (t->zoom > 5.0)
            t->zoom = 5.0;
          dirty = 1;
        } else if ((ks == UK_minus || ks == UK_underscore ||
                    ks == UK_KP_Subtract) && ctrl) {
          t->zoom /= 1.2;
          if (t->zoom < 0.3)
            t->zoom = 0.3;
          dirty = 1;
        } else if (ks == UK_0 && ctrl) {
          t->zoom = 1.0;
          dirty = 1;
        } else if (ks == UK_q || ks == UK_Escape)
          running = 0;
        else if (ks == UK_Right || ks == UK_Return || ks == UK_space ||
                 ks == UK_Next) {
          go_next(t, s, n_slides);
          dirty = 1;
        } else if (ks == UK_Left || ks == UK_BackSpace || ks == UK_Prior) {
          go_prev(t, s);
          dirty = 1;
        } else if (ks == UK_Home) {
          s->transition_from = t->current;
          s->transition_type = s->slides[0].transition;
          t->current = 0;
          dirty = 1;
          t->slide_start_time = get_time_ms();
        } else if (ks == UK_End) {
          s->transition_from = t->current;
          s->transition_type = s->slides[n_slides - 1].transition;
          t->current = n_slides - 1;
          dirty = 1;
          t->slide_start_time = get_time_ms();
        } else if (ks == UK_p) {
          if (!pw.open)
            presenter_open(&pw);
          else
            presenter_close(&pw);
        } else if (ks == UK_r && pw.open) {
          pw.start = get_time_ms();
          pw.dirty = 1;
        } else if (ks == UK_n) {
          s->hide_num = !s->hide_num;
          dirty = 1;
        } else if (ks == UK_f || ks == UK_F11) {
          fullscreen = !fullscreen;
          plat->fullscreen(fullscreen);
          dirty = 1;
        }
      }

      if (ev.type == UI_BUTTON && mode == MODE_PICKER) {
        FPResult r = FP_NONE;
        int b = ev.button;
        if (b == UB_LEFT) {
          double now = get_time_ms();
          int dbl = (now - last_click_time < DOUBLE_CLICK_MS &&
                     abs(ev.x - last_click_x) < 5 &&
                     abs(ev.y - last_click_y) < 5);
          last_click_time = dbl ? 0 : now;
          last_click_x = ev.x;
          last_click_y = ev.y;
          r = fp_click(&fp, ev.x, ev.y, dbl);
        } else if (b == UB_WHEEL_UP) r = fp_scroll(&fp, -3);
        else if (b == UB_WHEEL_DOWN) r = fp_scroll(&fp, 3);
        if (r == FP_REDRAW)
          dirty = 1;
        else if (r == FP_CHOSEN) {
          // Reutiliza la ruta de carga del teclado simulando Enter sobre la selección
          Slider *ns = slider_load(fp_chosen_path(&fp));
          if (!ns) {
            fp_set_status(&fp, "No se pudo cargar el archivo");
          } else {
            if (configure)
              configure(ns);
            if (tabs_add(&ts, ns, get_time_ms()) < 0) {
              fp_set_status(&fp, "Demasiadas pestañas abiertas");
            } else {
              activate_tab(&ts, ts.active);
              mode = MODE_PRESENTER;
            }
          }
          title_dirty = dirty = 1;
        }
      } else if (ev.type == UI_BUTTON && t) {
        int bx = ev.x, by = ev.y;
        if (by < bar_h) {
          if (ev.button == UB_LEFT) {
            TabHit h = tabs_hit_test(&ts, win_w, bar_h, bx, by);
            if (h.kind == TAB_HIT_TAB) {
              activate_tab(&ts, h.index);
            } else if (h.kind == TAB_HIT_CLOSE) {
              tabs_close(&ts, h.index);
              if (ts.n == 0) {
                if (fp_ready)
                  fp_free(&fp);
                fp_init(&fp, NULL);
                fp_ready = 1;
                mode = MODE_PICKER;
              } else {
                activate_tab(&ts, ts.active);
              }
            } else if (h.kind == TAB_HIT_PLUS) {
              char dir[PATH_MAX];
              picker_start_dir(&ts, dir, sizeof(dir));
              if (fp_ready)
                fp_free(&fp);
              fp_init(&fp, dir[0] ? dir : NULL);
              fp_ready = 1;
              mode = MODE_PICKER;
            }
            title_dirty = dirty = 1;
          }
        } else if (t->tm.open) {
          int b = ev.button;
          if (b == UB_LEFT) {
            int idx = thememenu_hit(&t->tm, win_w, view_h, bx, by - bar_h);
            if (idx >= 0)
              thememenu_apply(&t->tm, s, idx);
          } else if (b == UB_RIGHT) {
            t->tm.open = 0;
          } else if (b == UB_WHEEL_UP) {
            thememenu_move(&t->tm, 0, -1);
          } else if (b == UB_WHEEL_DOWN) {
            thememenu_move(&t->tm, 0, 1);
          }
          dirty = 1;
        } else if (t->overview) {
          int cols = OVERVIEW_COLS;
          double tw = (double)win_w / cols;
          double th = (double)view_h / ((n_slides + cols - 1) / cols);
          int col = bx / tw;
          int oy = by - bar_h;
          int row = (oy - 30) / (th - 30);
          if (oy < 30)
            row = -1;
          int idx = row * cols + col;
          if (row >= 0 && col >= 0 && col < cols && idx >= 0 &&
              idx < n_slides) {
            if (idx != t->current) {
              t->current = idx;
              t->slide_start_time = get_time_ms();
            }
          }
          t->overview = 0;
          s->transition_type = TRANS_NONE;
          dirty = 1;
        } else if (ev.button == UB_LEFT && links_hit(bx, by)) {
          open_url(links_hit(bx, by));
        } else if (ev.button == UB_LEFT ||
                   ev.button == UB_WHEEL_UP) {
          go_prev(t, s);
          dirty = 1;
        } else if (ev.button == UB_RIGHT ||
                   ev.button == UB_WHEEL_DOWN) {
          go_next(t, s, n_slides);
          dirty = 1;
        }
      }
      if (ev.type == UI_RESIZE && (ev.w != win_w || ev.h != win_h)) {
        win_w = ev.w;
        win_h = ev.h;
        dirty = 1;
      }
      if (ev.type == UI_MOTION) {
        mouse_x = ev.x;
        mouse_y = ev.y;
      }
      if (ev.type == UI_FULLSCREEN && ev.on != fullscreen) {
        fullscreen = ev.on;
        dirty = 1;
      }
      if (ev.type == UI_EXPOSE)
        dirty = 1;
      if (ev.type == UI_CLOSE)
        running = 0;
    }

    if (quit_signal)
      running = 0;
    if (!running)
      break;

    // Comandos del control remoto (no bloquea si no hay ninguno)
    if (remote.fd >= 0) {
      RemoteCmd rc;
      int client;
      while ((client = remote_accept(&remote, &rc)) >= 0) {
        const char *err = NULL;
        Tab *rt = tabs_active(&ts);
        int view_h = win_h - (!fullscreen && ts.n >= 2 ? TAB_BAR_H : 0);
        if (rc.kind == RC_INVALID) {
          err = rc.error;
        } else if (rc.kind == RC_PREVIEW) {
          err = rt ? remote_preview(client, rt->s, &rc, win_w, view_h)
                   : "no hay ninguna presentación abierta";
          if (!err)
            continue;
        } else if (rc.kind == RC_OPEN) {
          err = open_in_tab(&ts, rc.path, configure);
          if (!err) {
            Tab *nt = tabs_active(&ts);
            nt->overview = 0;
            nt->tm.open = 0;
            mode = MODE_PRESENTER;
            fprintf(stderr, "[remote] Abierto %s\n", rc.path);
          }
        } else if (rc.kind != RC_STATUS) {
          if (!rt) {
            err = "no hay ninguna presentación abierta";
          } else {
            remote_nav(rt, rc.kind, rc.arg);
            mode = MODE_PRESENTER;
          }
        }
        if (rc.kind != RC_STATUS && !err)
          title_dirty = dirty = 1;
        view_h = win_h - (!fullscreen && ts.n >= 2 ? TAB_BAR_H : 0); // open añade pestaña
        static char reply[24 * 1024];
        remote_status_json(&ts, mode, &remote, win_w, view_h, err, reply, sizeof(reply));
        remote_reply(client, reply);
      }
    }

    // Título de ventana
    if (title_dirty) {
      Tab *at = tabs_active(&ts);
      if (mode == MODE_FILES)
        set_title(WIN_MAIN, fg.dir);
      else if (mode == MODE_PICKER || !at)
        set_title(WIN_MAIN, "Abrir archivo");
      else
        set_title(WIN_MAIN, base_name(at->s->filepath));
      title_dirty = 0;
    }

    double now_time = get_time_ms();
    if (now_time - last_check_time >= RELOAD_CHECK_MS) { // Hot reload de todas las pestañas
      last_check_time = now_time;
      for (int i = 0; i < ts.n; i++)
        if (reload_tab(&ts.tabs[i]) && i == ts.active)
          dirty = 1;
    }

    Tab *t = tabs_active(&ts);
    int animating = 0;
    double wait_ms = RELOAD_CHECK_MS - (now_time - last_check_time);

    if (mode == MODE_PRESENTER && t) {
      Slider *s = t->s;
      int n_slides = slider_get_count(s);
      double elapsed = get_time_ms() - t->slide_start_time;
      // La vista general es estática: solo se redibuja cuando algo cambia
      int in_transition = elapsed < s->transition_ms &&
                          (s->transition_type != TRANS_NONE ||
                           s->slides[t->current].transition != TRANS_NONE);
      animating = !t->overview && (s->slides[t->current].has_anim || in_transition);
      if (animating)
        dirty = 1;
      // Avance automático (modo kiosk)
      if (s->kiosk_interval_ms > 0 && !t->overview && !t->tm.open &&
          elapsed >= (double)s->kiosk_interval_ms) {
        int next = t->current + 1;
        if (next >= n_slides)
          next = 0;
        s->transition_from = t->current;
        s->transition_type = s->slides[next].transition;
        t->current = next;
        t->slide_start_time = get_time_ms();
        dirty = 1;
      }
      if (s->kiosk_interval_ms > 0 && !t->overview && !t->tm.open) {
        double left = t->slide_start_time + s->kiosk_interval_ms - get_time_ms();
        if (left < wait_ms)
          wait_ms = left;
      }
    }

    // Una miniatura por vuelta: la ventana sigue respondiendo mientras cargan
    if (mode == MODE_FILES && !dirty && fg_load_next(&fg, win_w, win_h, configure))
      dirty = 1;
    if (mode == MODE_FILES && dirty)
      wait_ms = 0; // puede quedar otra miniatura por cargar

    // Fotograma final tras una transición o animación
    if (was_animating && !animating)
      dirty = 1;
    was_animating = animating;

    pw.dirty |= dirty; // aunque la principal esté tapada y no se dibuje
    cairo_t *cr = dirty ? plat->begin(WIN_MAIN) : NULL;
    if (dirty && !cr && wait_ms <= 0)
      wait_ms = RELOAD_CHECK_MS; // la plataforma avisa cuando admita otro
    if (cr) {
      links_clear();
      if (mode == MODE_FILES) {
        fg_render(&fg, cr, win_w, win_h, tab_is_open, &ts);
      } else if (mode == MODE_PICKER || !t) {
        fp_render(&fp, cr, win_w, win_h);
      } else {
        Slider *s = t->s;
        int n_slides = slider_get_count(s);
        int bar_h = (!fullscreen && ts.n >= 2) ? TAB_BAR_H : 0;
        int view_h = win_h - bar_h;

        if (!t->overview && t->current != t->last_printed_slide) {
          slider_print_notes(s, t->current);
          t->last_printed_slide = t->current;
        }
        double now = get_time_ms() - t->slide_start_time;
        cairo_set_source_rgb(cr, COLOR_R(s->theme->bg), COLOR_G(s->theme->bg),
                             COLOR_B(s->theme->bg));
        cairo_paint(cr);

        cairo_save(cr);
        cairo_translate(cr, 0, bar_h);
        cairo_rectangle(cr, 0, 0, win_w, view_h);
        cairo_clip(cr);

        if (t->tm.open) {
          thememenu_render(&t->tm, s, t->current, cr, win_w, view_h);
        } else if (t->overview) {
          int n = n_slides;
          int cols = OVERVIEW_COLS;
          int rows = (n + cols - 1) / cols;
          double tw = (double)win_w / cols;
          double th = (double)view_h / rows;

          cairo_set_source_rgb(cr, 0.08, 0.08, 0.1);
          cairo_paint(cr);

          cairo_select_font_face(cr, "sans-serif", CAIRO_FONT_SLANT_NORMAL,
                                 CAIRO_FONT_WEIGHT_BOLD);
          cairo_set_font_size(cr, 16);
          cairo_set_source_rgb(cr, 0.6, 0.6, 0.65);
          cairo_move_to(cr, 12, 22);
          cairo_show_text(cr,
                          "OVERVIEW  [TAB toggle, ESC exit, click to select]");

          for (int i = 0; i < n; i++) {
            int col = i % cols;
            int row = i / cols;
            double cx = col * tw;
            double cy = row * th + 30;
            double cell_h = th - 30;
            if (cell_h < 20)
              cell_h = th;

            double sx = (tw - 8) / win_w;
            double sy = (cell_h - 20) / view_h;
            double scl = (sx < sy) ? sx : sy;
            double ox = cx + (tw - win_w * scl) / 2;
            double oy = cy + 4;

            cairo_save(cr);
            cairo_translate(cr, ox, oy);
            cairo_scale(cr, scl, scl);
            cairo_rectangle(cr, 0, 0, win_w, view_h);
            cairo_clip(cr);
            slider_render_static(s, i, cr, win_w, view_h);
            cairo_restore(cr);

            cairo_rectangle(cr, cx + 2, cy + 2, tw - 4, cell_h - 4);
            if (i == t->current) {
              cairo_set_source_rgb(cr, 1, 0.84, 0);
              cairo_set_line_width(cr, 3);
            } else {
              cairo_set_source_rgb(cr, 0.3, 0.3, 0.35);
              cairo_set_line_width(cr, 1);
            }
            cairo_stroke(cr);

            char label[32];
            snprintf(label, sizeof(label), "%d / %d", i + 1, n);
            cairo_select_font_face(cr, "sans-serif", CAIRO_FONT_SLANT_NORMAL,
                                   CAIRO_FONT_WEIGHT_NORMAL);
            cairo_set_font_size(cr, 11);
            cairo_set_source_rgb(cr, 0.55, 0.55, 0.6);
            cairo_text_extents_t te;
            cairo_text_extents(cr, label, &te);
            cairo_move_to(cr, cx + (tw - te.width) / 2, cy + cell_h - 6);
            cairo_show_text(cr, label);
          }
        } else {
          cairo_save(cr);
          if (t->zoom != 1.0) {
            cairo_translate(cr, win_w / 2.0, view_h / 2.0);
            cairo_scale(cr, t->zoom, t->zoom);
            cairo_translate(cr, -win_w / 2.0, -view_h / 2.0);
          }
          links_record(1);
          slider_render(s, t->current, cr, win_w, view_h, now);
          links_record(0);
          cairo_restore(cr);
        }
        cairo_restore(cr);

        if (bar_h > 0)
          tabs_render_bar(&ts, cr, win_w, bar_h);
      }

      plat->end(WIN_MAIN);
      dirty = 0;
    }

    // Presentador: con cada cambio y una vez por segundo (cronómetro). Las
    // miniaturas se guardan, así que repetirlo es barato.
    if (pw.open) {
      double run = get_time_ms() - pw.start;
      if ((pw.dirty && !animating) || (long)(run / 1000.0) != pw.last_sec)
        presenter_draw(&pw, mode == MODE_PRESENTER ? t : NULL, win_w,
                       win_h - (!fullscreen && ts.n >= 2 ? TAB_BAR_H : 0));
      double left = 1000.0 - (double)((long)run % 1000);
      if (left < wait_ms)
        wait_ms = left;
    }

    // Cursor de mano sobre los enlaces
    if ((links_hit(mouse_x, mouse_y) != NULL) != hand) {
      hand = !hand;
      plat->cursor_hand(hand);
    }

    // En reposo se duerme hasta el próximo evento o la próxima tarea
    if (animating && !dirty && wait_ms > FRAME_MS)
      wait_ms = FRAME_MS;
    plat->wait(remote.fd, wait_ms > 0 ? (int)wait_ms + 1 : 0);
  }

  presenter_close(&pw);
  remote_close(&remote);
  if (fp_ready)
    fp_free(&fp);
  if (fg_ready)
    fg_free(&fg);
  tabs_free(&ts);
  plat->win_close(WIN_MAIN);
  plat->close();

  return 0;
}
