#include "backend.h"
#include "../core/internal.h"
#include "../render/render_links.h"
#include "pathutil.h"
#include "presenter.h"
#include "remote_state.h"
#include "thememenu.h"
#include <windows.h>
#include <commdlg.h>
#include <shellapi.h>
#include <cairo/cairo-win32.h>
#include <stdio.h>
#include <sys/stat.h>
#include <time.h>

static Slider *g_slider = NULL;
static int g_current_slide = 0;
static int g_n_slides = 0;
static int g_fullscreen = 0;
static DWORD g_start_time = 0;
static DWORD g_slide_start_time = 0;
static int g_last_printed_slide = -1;
static int g_overview_active = 0;
static double g_zoom = 1.0;
static ThemeMenu g_tm;   // menú de temas (tecla T) y tema base
static HWND g_main = NULL;
static int g_view_w = WIN_W, g_view_h = WIN_H;   // tamaño de la ventana principal
static void (*g_configure)(Slider *) = NULL;     // opciones de la línea de comandos

#define OVERVIEW_COLS 4

// Estructura para recordar la posición de la ventana antes de ir a fullscreen
static RECT g_prev_rect;
static DWORD g_prev_style;

static double get_slide_time_ms(void) {
    if (g_slide_start_time == 0) g_slide_start_time = GetTickCount();
    return (double)(GetTickCount() - g_slide_start_time);
}

static void toggle_fullscreen(HWND hwnd) {
    if (!g_fullscreen) {
        g_prev_style = GetWindowLong(hwnd, GWL_STYLE);
        GetWindowRect(hwnd, &g_prev_rect);
        
        // Monitor actual
        HMONITOR monitor = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi;
        memset(&mi, 0, sizeof(mi));
        mi.cbSize = sizeof(mi);
        GetMonitorInfo(monitor, &mi);

        SetWindowLong(hwnd, GWL_STYLE, g_prev_style & ~WS_OVERLAPPEDWINDOW);
        SetWindowPos(hwnd, HWND_TOP, 
                     mi.rcMonitor.left, mi.rcMonitor.top,
                     mi.rcMonitor.right - mi.rcMonitor.left,
                     mi.rcMonitor.bottom - mi.rcMonitor.top,
                     SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
        g_fullscreen = 1;
    } else {
        SetWindowLong(hwnd, GWL_STYLE, g_prev_style);
        SetWindowPos(hwnd, NULL, 
                     g_prev_rect.left, g_prev_rect.top,
                     g_prev_rect.right - g_prev_rect.left,
                     g_prev_rect.bottom - g_prev_rect.top,
                     SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
        g_fullscreen = 0;
    }
}

// Tras moverse: las partes de una misma diapositiva no reinician su reloj, salvo
// en modo kiosk, que cuenta desde el último avance
static void moved(int before, int *dirty, HWND hwnd) {
    if (g_current_slide != before || g_slider->kiosk_interval_ms > 0)
        g_slide_start_time = GetTickCount();
    if (dirty) *dirty = 1;
    InvalidateRect(hwnd, NULL, FALSE);
}

static void navigate_to(int new_slide, int *dirty, HWND hwnd) {
    int before = g_current_slide;
    slider_goto(g_slider, &g_current_slide, new_slide);
    moved(before, dirty, hwnd);
}

// Avanza (dir > 0) o retrocede una parte o una diapositiva. Devuelve 0 en el tope.
static int navigate_step(int dir, int *dirty, HWND hwnd) {
    int before = g_current_slide;
    int ok = dir > 0 ? slider_advance(g_slider, &g_current_slide)
                     : slider_retreat(g_slider, &g_current_slide);
    if (ok) moved(before, dirty, hwnd);
    return ok;
}

static void render_overview(HDC hdc, int w, int h) {
    cairo_surface_t *surface = cairo_win32_surface_create(hdc);
    cairo_t *cr = cairo_create(surface);

    int n = slider_get_count(g_slider);
    if (n == 0) { cairo_destroy(cr); cairo_surface_destroy(surface); return; }

    int cols = OVERVIEW_COLS;
    int rows = (n + cols - 1) / cols;
    double tw = (double)w / cols;
    double th = (double)h / rows;

    // Darker background for overview
    cairo_set_source_rgb(cr, 0.08, 0.08, 0.1);
    cairo_paint(cr);

    // Title
    cairo_select_font_face(cr, "sans-serif", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
    cairo_set_font_size(cr, 16);
    cairo_set_source_rgb(cr, 0.6, 0.6, 0.65);
    cairo_move_to(cr, 12, 22);
    cairo_show_text(cr, "OVERVIEW  [TAB toggle, ESC exit, click to select]");

    for (int i = 0; i < n; i++) {
        int col = i % cols;
        int row = i / cols;
        double cx = col * tw;
        double cy = row * th + 30; // offset for title
        double cell_h = th - 30;
        if (cell_h < 20) cell_h = th;

        double sx = (tw - 8) / w;
        double sy = (cell_h - 20) / h;
        double s = (sx < sy) ? sx : sy;
        double ox = cx + (tw - w * s) / 2;
        double oy = cy + 4;

        cairo_save(cr);
        cairo_translate(cr, ox, oy);
        cairo_scale(cr, s, s);
        cairo_rectangle(cr, 0, 0, w, h);
        cairo_clip(cr);
        slider_render_static(g_slider, i, cr, w, h);
        cairo_restore(cr);

        // Border
        cairo_rectangle(cr, cx + 2, cy + 2, tw - 4, cell_h - 4);
        if (i == g_current_slide) {
            cairo_set_source_rgb(cr, 1, 0.84, 0);
            cairo_set_line_width(cr, 3);
        } else {
            cairo_set_source_rgb(cr, 0.3, 0.3, 0.35);
            cairo_set_line_width(cr, 1);
        }
        cairo_stroke(cr);

        // Slide number label
        char label[32];
        snprintf(label, sizeof(label), "%d / %d", i + 1, n);
        cairo_select_font_face(cr, "sans-serif", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
        cairo_set_font_size(cr, 11);
        cairo_set_source_rgb(cr, 0.55, 0.55, 0.6);
        cairo_text_extents_t te;
        cairo_text_extents(cr, label, &te);
        cairo_move_to(cr, cx + (tw - te.width) / 2, cy + cell_h - 6);
        cairo_show_text(cr, label);
    }

    cairo_destroy(cr);
    cairo_surface_destroy(surface);
}

static void apply_zoom(cairo_t *cr, int w, int h) {
    if (g_zoom == 1.0) return;
    cairo_translate(cr, w / 2.0, h / 2.0);
    cairo_scale(cr, g_zoom, g_zoom);
    cairo_translate(cr, -w / 2.0, -h / 2.0);
}

static void render_theme_menu(HDC hdc, int w, int h) {
    cairo_surface_t *surface = cairo_win32_surface_create(hdc);
    cairo_t *cr = cairo_create(surface);
    thememenu_render(&g_tm, g_slider, g_current_slide, cr, w, h);
    cairo_destroy(cr);
    cairo_surface_destroy(surface);
}

static void render_frame(HDC hdc, int w, int h) {
    if (!g_slider) return;
    links_clear();

    if (g_tm.open) {
        render_theme_menu(hdc, w, h);
        return;
    }

    if (g_overview_active) {
        render_overview(hdc, w, h);
        return;
    }

    cairo_surface_t *surface = cairo_win32_surface_create(hdc);
    cairo_t *cr = cairo_create(surface);

    const Theme *t = g_slider->theme;
    cairo_set_source_rgb(cr, COLOR_R(t->bg), COLOR_G(t->bg), COLOR_B(t->bg));
    cairo_paint(cr);

    cairo_save(cr);
    apply_zoom(cr, w, h);
    links_record(1);
    slider_render(g_slider, g_current_slide, cr, w, h, get_slide_time_ms());
    links_record(0);
    cairo_restore(cr);

    cairo_destroy(cr);
    cairo_surface_destroy(surface);
}

// Dibuja en memoria y copia el resultado de una vez, para evitar el parpadeo
static void paint_buffered(HWND hwnd, void (*draw)(HDC, int, int)) {
    PAINTSTRUCT ps;
    HDC hdc = BeginPaint(hwnd, &ps);
    RECT rect;
    GetClientRect(hwnd, &rect);
    if (rect.right > 0 && rect.bottom > 0) {
        HDC memdc = CreateCompatibleDC(hdc);
        HBITMAP membmp = CreateCompatibleBitmap(hdc, rect.right, rect.bottom);
        HGDIOBJ old = SelectObject(memdc, membmp);

        draw(memdc, rect.right, rect.bottom);
        BitBlt(hdc, 0, 0, rect.right, rect.bottom, memdc, 0, 0, SRCCOPY);

        SelectObject(memdc, old);   // un mapa de bits seleccionado no se puede borrar
        DeleteObject(membmp);
        DeleteDC(memdc);
    }
    EndPaint(hwnd, &ps);
}

// ── Ventana del presentador (P o --presenter) ───────────────────────────────

#define PRESENTER_CLASS "CSlidesPresenterClass"
#define PRESENTER_WIN_W 1100
#define PRESENTER_WIN_H 650

static int g_presenter_wanted = 0;
void backend_enable_presenter(void) { g_presenter_wanted = 1; }

static struct {
    HWND hwnd;               // NULL = cerrada
    DWORD start;             // origen del cronómetro
    // Lo último dibujado
    DWORD sec;
    unsigned rev;
    int current, step;
    PresenterView view;
} g_pw;

static void presenter_draw(HDC hdc, int w, int h) {
    char clock[16];
    time_t now = time(NULL);
    strftime(clock, sizeof(clock), "%H:%M", localtime(&now));
    DWORD elapsed = GetTickCount() - g_pw.start;

    cairo_surface_t *surface = cairo_win32_surface_create(hdc);
    cairo_t *cr = cairo_create(surface);
    presenter_render(&g_pw.view, cr, w, h, g_slider, g_current_slide,
                     g_view_w, g_view_h, elapsed, clock);
    cairo_destroy(cr);
    cairo_surface_destroy(surface);
}

// Pide redibujar si cambió algo de lo que se ve, o cada segundo por el
// cronómetro. Las miniaturas esperan a que termine la transición.
static void presenter_tick(int in_transition) {
    if (!g_pw.hwnd) return;
    DWORD sec = (GetTickCount() - g_pw.start) / 1000;
    unsigned rev = presenter_rev(g_slider, g_view_w, g_view_h);
    int step = slider_step(g_slider, g_current_slide);
    int changed = rev != g_pw.rev || g_current_slide != g_pw.current || step != g_pw.step;
    if (sec == g_pw.sec && (!changed || in_transition)) return;
    g_pw.sec = sec;
    g_pw.rev = rev;
    g_pw.current = g_current_slide;
    g_pw.step = step;
    InvalidateRect(g_pw.hwnd, NULL, FALSE);
}

static LRESULT CALLBACK PresenterProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    switch (uMsg) {
    case WM_PAINT:
        paint_buffered(hwnd, presenter_draw);
        return 0;
    case WM_SIZE:
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    case WM_KEYDOWN:
        // Comparte el teclado con la ventana principal, salvo Esc
        if (wParam == VK_ESCAPE) DestroyWindow(hwnd);
        else SendMessage(g_main, uMsg, wParam, lParam);
        return 0;
    case WM_DESTROY:   // cerrarla no termina el programa
        presenter_free(&g_pw.view);
        g_pw.hwnd = NULL;
        return 0;
    }
    return DefWindowProc(hwnd, uMsg, wParam, lParam);
}

static void presenter_open(void) {
    g_pw.start = GetTickCount();
    g_pw.hwnd = CreateWindowEx(
        0, PRESENTER_CLASS, "Presentador",
        WS_OVERLAPPEDWINDOW | WS_VISIBLE,
        CW_USEDEFAULT, CW_USEDEFAULT, PRESENTER_WIN_W, PRESENTER_WIN_H,
        NULL, NULL, GetModuleHandle(NULL), NULL
    );
    if (!g_pw.hwnd) fprintf(stderr, "No se pudo abrir la ventana del presentador\n");
    presenter_tick(0);
}

// ── Control remoto (--remote) ────────────────────────────────────────────────

static int g_remote_wanted = 0;
static const char *g_remote_sock = NULL;
static char g_remote_root[PATH_MAX];
static Remote g_remote = {.fd = -1};

void backend_enable_remote(const char *sock_path, const char *root) {
    g_remote_wanted = 1;
    g_remote_sock = sock_path;
    snprintf(g_remote_root, sizeof(g_remote_root), "%s", root ? root : ".");
}

// Sin pestañas, abrir sustituye la presentación actual. Si ya es esa, se queda
// donde está, como en Linux/BSD. Devuelve NULL o el mensaje de error.
static const char *open_replacing(const char *path) {
    char real[PATH_MAX];
    if (path_real(g_slider->filepath, real) && strcmp(real, path) == 0) return NULL;
    Slider *s = slider_load(path);
    if (!s) return "No se pudo cargar el archivo";
    if (g_configure) g_configure(s);
    slider_free(g_slider);
    g_slider = s;
    g_n_slides = slider_get_count(s);
    g_current_slide = 0;
    slider_goto(s, &g_current_slide, 0);
    s->transition_type = TRANS_NONE;
    thememenu_init(&g_tm, s);
    g_slide_start_time = GetTickCount();
    g_last_printed_slide = -1;
    return NULL;
}

static void remote_poll(HWND hwnd) {
    RemoteCmd rc;
    int client;
    while ((client = remote_accept(&g_remote, &rc)) >= 0) {
        const char *err = NULL;
        const char *file = g_slider->filepath;
        RemoteView v = {"presenter", &file, 1, g_slider, g_current_slide, g_view_w, g_view_h};
        if (rc.kind == RC_INVALID) {
            err = rc.error;
        } else if (rc.kind == RC_PREVIEW) {
            err = remote_preview(client, &v, &rc);
            if (!err) continue;
        } else if (rc.kind != RC_STATUS) {
            if (rc.kind == RC_OPEN) {
                err = open_replacing(rc.path);
                if (!err) fprintf(stderr, "[remote] Abierto %s\n", rc.path);
            }
            if (!err) {   // cierra vista general y menú de temas, como el teclado
                g_overview_active = 0;
                g_tm.open = 0;
                InvalidateRect(hwnd, NULL, FALSE);
            }
            if (rc.kind == RC_NEXT) navigate_step(1, NULL, hwnd);
            else if (rc.kind == RC_PREV) navigate_step(-1, NULL, hwnd);
            else if (rc.kind == RC_FIRST) navigate_to(0, NULL, hwnd);
            else if (rc.kind == RC_GOTO) navigate_to(rc.arg, NULL, hwnd);
            else if (rc.kind == RC_LAST && g_current_slide != g_n_slides - 1)
                navigate_to(g_n_slides - 1, NULL, hwnd);
            if (g_current_slide != g_last_printed_slide) {
                slider_print_notes(g_slider, g_current_slide);
                g_last_printed_slide = g_current_slide;
            }
        }
        file = g_slider->filepath;   // open la cambia
        v.s = g_slider;
        v.current = g_current_slide;
        static char reply[24 * 1024];
        remote_status_json(&v, g_remote.root, err, reply, sizeof(reply));
        remote_reply(client, reply);
    }
}

LRESULT CALLBACK WindowProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    int dirty = 0;
    switch (uMsg) {
    case WM_PAINT:
        paint_buffered(hwnd, render_frame);
        return 0;
    case WM_TIMER: {
        static DWORD last_check_time = 0;
        DWORD now_time = GetTickCount();
        if (now_time - last_check_time > 500) {
            last_check_time = now_time;
            struct stat st;
            if (g_slider && stat(g_slider->filepath, &st) == 0) {
                if ((long long)st.st_mtime > g_slider->last_mtime) {
                    Slider *new_s = slider_load(g_slider->filepath);
                    if (new_s) {
                        // Conservar propiedades de CLI
                        new_s->theme_storage = g_slider->theme_storage;
                        new_s->theme = &new_s->theme_storage;
                        strncpy(new_s->font_family, g_slider->font_family, sizeof(new_s->font_family) - 1);
                        new_s->font_scale = g_slider->font_scale;
                        new_s->kiosk_interval_ms = g_slider->kiosk_interval_ms;
                        new_s->hide_num = g_slider->hide_num;
                        if (g_slider->transition_ms_cli) {
                            new_s->transition_ms = g_slider->transition_ms;
                            new_s->transition_ms_cli = 1;
                        }

                        int step = slider_step(g_slider, g_current_slide);
                        slider_free(g_slider);
                        g_slider = new_s;
                        g_n_slides = slider_get_count(new_s);
                        if (g_current_slide >= g_n_slides) g_current_slide = g_n_slides - 1;
                        slider_set_step(new_s, g_current_slide, step);
                        
                        InvalidateRect(hwnd, NULL, FALSE);
                        // Forzar refresco de notas
                        g_last_printed_slide = -1;
                        fprintf(stderr, "[slides] Diapositivas recargadas automáticamente (hot reload)\n");
                    }
                }
            }
        }
        if (g_slider && g_remote.fd >= 0) remote_poll(hwnd);
        if (g_slider) {
            // Redibujar durante animaciones GIF o transiciones activas
            // (slider_render pone TRANS_NONE al dibujar el fotograma final)
            int in_transition = (g_slider->transition_type != TRANS_NONE);
            if (g_slider->slides[g_current_slide].has_anim || in_transition) {
                InvalidateRect(hwnd, NULL, FALSE);
            }
            // Avance automático (modo kiosk)
            if (g_slider->kiosk_interval_ms > 0 && !g_overview_active && !g_tm.open) {
                if (GetTickCount() - g_slide_start_time >= (DWORD)g_slider->kiosk_interval_ms) {
                    if (!navigate_step(1, NULL, hwnd)) navigate_to(0, NULL, hwnd);
                }
            }
            presenter_tick(g_slider->transition_type != TRANS_NONE);
        }
        return 0;
    }
    case WM_LBUTTONDOWN: {
        if (g_tm.open) {
            RECT rect;
            GetClientRect(hwnd, &rect);
            int idx = thememenu_hit(&g_tm, rect.right, rect.bottom,
                                    (short)LOWORD(lParam), (short)HIWORD(lParam));
            if (idx >= 0)
                thememenu_apply(&g_tm, g_slider, idx);
            InvalidateRect(hwnd, NULL, FALSE);
            return 0;
        }
        if (g_overview_active) {
            RECT rect;
            GetClientRect(hwnd, &rect);
            int mw = rect.right, mh = rect.bottom;
            int n = slider_get_count(g_slider);
            int cols = OVERVIEW_COLS;
            int rows = (n + cols - 1) / cols;
            double tw = (double)mw / cols;
            double th = (double)mh / rows;
            int x = LOWORD(lParam);
            int y = HIWORD(lParam);
            int col = (int)(x / tw);
            int row = (int)((y - 30) / (th - 30));
            if (y < 30) row = -1;
            if (row >= 0 && col >= 0 && col < cols) {
                int idx = row * cols + col;
                if (idx >= 0 && idx < n) {
                    if (idx != g_current_slide) {
                        slider_goto(g_slider, &g_current_slide, idx);
                        g_slide_start_time = GetTickCount();
                        g_last_printed_slide = -1;
                        slider_print_notes(g_slider, g_current_slide);
                    }
                    g_overview_active = 0;
                    g_slider->transition_type = TRANS_NONE;
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
            }
            g_overview_active = 0;
            g_slider->transition_type = TRANS_NONE;
            InvalidateRect(hwnd, NULL, FALSE);
            return 0;
        }
        const char *url = links_hit((short)LOWORD(lParam), (short)HIWORD(lParam));
        if (url) {
            ShellExecuteA(hwnd, "open", url, NULL, NULL, SW_SHOWNORMAL);
            return 0;
        }
        navigate_step(-1, &dirty, hwnd);
        break;
    }
    case WM_SETCURSOR: {
        // Cursor de mano sobre los enlaces
        POINT pt;
        if (LOWORD(lParam) == HTCLIENT && GetCursorPos(&pt) &&
            ScreenToClient(hwnd, &pt) && links_hit(pt.x, pt.y)) {
            SetCursor(LoadCursor(NULL, IDC_HAND));
            return TRUE;
        }
        break;
    }
    case WM_RBUTTONDOWN: {
        if (g_tm.open) {
            g_tm.open = 0;
            InvalidateRect(hwnd, NULL, FALSE);
            return 0;
        }
        if (g_overview_active) {
            g_overview_active = 0;
            g_slider->transition_type = TRANS_NONE;
            InvalidateRect(hwnd, NULL, FALSE);
            return 0;
        }
        navigate_step(1, &dirty, hwnd);
        break;
    }
    case WM_MOUSEWHEEL: {
        short delta = (short)HIWORD(wParam);
        if (g_tm.open) {
            if (thememenu_move(&g_tm, 0, delta > 0 ? -1 : 1))
                InvalidateRect(hwnd, NULL, FALSE);
            return 0;
        }
        if (delta > 0) {
            navigate_step(-1, &dirty, hwnd);
        } else if (delta < 0) {
            navigate_step(1, &dirty, hwnd);
        }
        break;
    }
    case WM_KEYDOWN:
        // Menú de temas abierto: captura la navegación
        if (g_tm.open) {
            int redraw = 0;
            int shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
            if (wParam == VK_ESCAPE || wParam == 'T') {
                g_tm.open = 0;
                redraw = 1;
            } else if (wParam == VK_RETURN || wParam == VK_SPACE) {
                thememenu_apply(&g_tm, g_slider, g_tm.sel);
                redraw = 1;
            } else if (wParam == VK_RIGHT || (wParam == VK_TAB && !shift)) {
                redraw = thememenu_move(&g_tm, 1, 0);
            } else if (wParam == VK_LEFT || (wParam == VK_TAB && shift)) {
                redraw = thememenu_move(&g_tm, -1, 0);
            } else if (wParam == VK_DOWN) {
                redraw = thememenu_move(&g_tm, 0, 1);
            } else if (wParam == VK_UP) {
                redraw = thememenu_move(&g_tm, 0, -1);
            } else if (wParam == VK_HOME) {
                g_tm.sel = 0;
                redraw = 1;
            } else if (wParam == VK_END) {
                g_tm.sel = thememenu_count(&g_tm) - 1;
                redraw = 1;
            } else if (wParam == 'Q') {
                PostQuitMessage(0);
            }
            if (redraw) InvalidateRect(hwnd, NULL, FALSE);
            return 0;
        }
        if (wParam == 'T' && !(GetKeyState(VK_CONTROL) & 0x8000)) {
            g_overview_active = 0;
            thememenu_open(&g_tm, g_slider);
            InvalidateRect(hwnd, NULL, FALSE);
            return 0;
        }
        if (wParam == VK_TAB) {
            g_overview_active = !g_overview_active;
            if (g_overview_active) g_slider->transition_type = TRANS_NONE;
            InvalidateRect(hwnd, NULL, FALSE);
            return 0;
        }
        if (g_overview_active) {
            if (wParam == VK_ESCAPE) {
                g_overview_active = 0;
                g_slider->transition_type = TRANS_NONE;
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }
            int new_slide = g_current_slide;
            if (wParam == VK_RIGHT || wParam == VK_DOWN) new_slide++;
            else if (wParam == VK_LEFT || wParam == VK_UP) new_slide--;
            else if (wParam == VK_HOME) new_slide = 0;
            else if (wParam == VK_END) new_slide = g_n_slides - 1;
            else if (wParam == VK_RETURN || wParam == VK_SPACE) {
                g_overview_active = 0;
                g_slider->transition_type = TRANS_NONE;
                g_slide_start_time = GetTickCount();
                g_last_printed_slide = -1;
                slider_print_notes(g_slider, g_current_slide);
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }
            if (new_slide >= 0 && new_slide < g_n_slides && new_slide != g_current_slide) {
                slider_goto(g_slider, &g_current_slide, new_slide);
                g_slider->transition_type = TRANS_NONE;
                InvalidateRect(hwnd, NULL, FALSE);
            }
            return 0;
        }
        // Zoom: Ctrl++ / Ctrl+- / Ctrl+0
        if (wParam == VK_OEM_PLUS && (GetKeyState(VK_CONTROL) & 0x8000)) {
            g_zoom *= 1.2; if (g_zoom > 5.0) g_zoom = 5.0;
            InvalidateRect(hwnd, NULL, FALSE); return 0;
        }
        if (wParam == VK_OEM_MINUS && (GetKeyState(VK_CONTROL) & 0x8000)) {
            g_zoom /= 1.2; if (g_zoom < 0.3) g_zoom = 0.3;
            InvalidateRect(hwnd, NULL, FALSE); return 0;
        }
        if (wParam == '0' && (GetKeyState(VK_CONTROL) & 0x8000)) {
            g_zoom = 1.0;
            InvalidateRect(hwnd, NULL, FALSE); return 0;
        }
        switch (wParam) {
        case VK_ESCAPE: PostQuitMessage(0); return 0;
        case 'Q': PostQuitMessage(0); return 0;
        case VK_RIGHT: case VK_SPACE: case VK_RETURN: case VK_NEXT:
            navigate_step(1, &dirty, hwnd);
            break;
        case VK_LEFT: case VK_BACK: case VK_PRIOR:
            navigate_step(-1, &dirty, hwnd);
            break;
        case VK_HOME: navigate_to(0, &dirty, hwnd); break;
        case VK_END:
            if (g_current_slide != g_n_slides - 1) navigate_to(g_n_slides - 1, &dirty, hwnd);
            break;
        case 'F': case VK_F11:
            toggle_fullscreen(hwnd);
            dirty = 1;
            break;
        case 'P':
            if (lParam & (1 << 30)) break;   // repetición al mantenerla pulsada
            if (g_pw.hwnd) DestroyWindow(g_pw.hwnd);
            else presenter_open();
            break;
        case 'R':
            if (g_pw.hwnd) {
                g_pw.start = GetTickCount();
                InvalidateRect(g_pw.hwnd, NULL, FALSE);
            }
            break;
        case 'N':
            if (g_slider) { g_slider->hide_num = !g_slider->hide_num; dirty = 1; }
            break;
        }
        break;
    case WM_SIZE:
        if (wParam != SIZE_MINIMIZED && LOWORD(lParam) > 0 && HIWORD(lParam) > 0) {
            g_view_w = LOWORD(lParam);   // minimizada mide 0: se conserva el último
            g_view_h = HIWORD(lParam);
        }
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }

    if (dirty) {
        if (g_slider && g_current_slide != g_last_printed_slide) {
            slider_print_notes(g_slider, g_current_slide);
            g_last_printed_slide = g_current_slide;
        }
        InvalidateRect(hwnd, NULL, FALSE);
    }
    return DefWindowProc(hwnd, uMsg, wParam, lParam);
}

// Presenta una sola presentación (las pestañas no están soportadas en Win32).
static Slider* run_single(Slider *s) {
    if (!s) return s;
    g_slider = s;
    g_n_slides = slider_get_count(s);
    g_current_slide = 0;
    slider_goto(s, &g_current_slide, 0);   // primera parte, si tiene pausas
    thememenu_init(&g_tm, s);
    g_start_time = GetTickCount();
    g_slide_start_time = g_start_time;

    const char CLASS_NAME[] = "CSlidesWinClass";
    HINSTANCE hInstance = GetModuleHandle(NULL);

    WNDCLASS wc = {0};
    wc.lpfnWndProc   = WindowProc;
    wc.hInstance     = hInstance;
    wc.lpszClassName = CLASS_NAME;
    wc.hCursor       = LoadCursor(NULL, IDC_ARROW);

    if (!RegisterClass(&wc)) return NULL;

    wc.lpfnWndProc   = PresenterProc;
    wc.lpszClassName = PRESENTER_CLASS;
    RegisterClass(&wc);

    HWND hwnd = CreateWindowEx(
        0, CLASS_NAME, "C-Slides (Win32)",
        WS_OVERLAPPEDWINDOW | WS_VISIBLE,
        CW_USEDEFAULT, CW_USEDEFAULT, WIN_W, WIN_H,
        NULL, NULL, hInstance, NULL
    );

    if (hwnd == NULL) return NULL;
    g_main = hwnd;
    if (g_presenter_wanted) presenter_open();
    if (g_remote_wanted) remote_open(&g_remote, g_remote_sock, g_remote_root);

    // Timer para animaciones (16ms ~ 60fps)
    SetTimer(hwnd, 1, 16, NULL);

    MSG msg = {0};
    while (GetMessage(&msg, NULL, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }
    
    KillTimer(hwnd, 1);
    if (g_pw.hwnd) DestroyWindow(g_pw.hwnd);
    if (g_remote.fd >= 0) remote_close(&g_remote);

    return g_slider;
}

// Diálogo nativo para elegir un archivo Markdown. Devuelve 1 si se eligió.
static int pick_file_dialog(char *out, size_t n) {
    OPENFILENAMEA ofn;
    memset(&ofn, 0, sizeof(ofn));
    out[0] = '\0';
    ofn.lStructSize = sizeof(ofn);
    ofn.lpstrFilter = "Markdown (*.md)\0*.md;*.markdown\0Todos los archivos (*.*)\0*.*\0";
    ofn.lpstrFile = out;
    ofn.nMaxFile = (DWORD)n;
    ofn.lpstrTitle = "Abrir presentación";
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    return GetOpenFileNameA(&ofn) ? 1 : 0;
}

int backend_select(const char *name) {
    return strcmp(name, "auto") == 0 ? 0 : -1;
}

int backend_run(Slider **initial, int n_initial, void (*configure)(Slider *)) {
    Slider *first = NULL;
    g_configure = configure;
    for (int i = 0; i < n_initial; i++) {
        if (!initial[i]) continue;
        // Solo la primera presentación en Win32; el resto se libera
        if (!first) first = initial[i];
        else slider_free(initial[i]);
    }
    if (!first) {
        char path[MAX_PATH];
        if (!pick_file_dialog(path, sizeof(path))) return 0;
        first = slider_load(path);
        if (!first) return 1;
        if (configure) configure(first);
    }
    Slider *final_s = run_single(first);
    if (final_s) slider_free(final_s);
    return final_s ? 0 : 1;
}
