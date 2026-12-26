#include "../../slider.h"
#include "../core/internal.h"
#include "../core/theme.h"
#include "backend.h"
#include "help.h"
#include "pathutil.h"
#include <stdio.h>
#include <unistd.h>
#include <string.h>
#include <stdlib.h>

static const char *palette_name = NULL;
static const char *font_family = NULL;
static double font_scale = -1.0;
static int kiosk_seconds = 0;
static int transition_ms = -1;
static const char *color_bg = NULL, *color_title = NULL, *color_sub = NULL, *color_text = NULL, *color_bullet = NULL;
static const char *color_accent = NULL, *color_num = NULL;
static const char *color_table_hdr = NULL, *color_table_row = NULL, *color_table_alt = NULL, *color_table_bdr = NULL;
static const char *color_code_bg = NULL, *color_code_txt = NULL, *color_code_kw = NULL, *color_code_com = NULL, *color_code_str = NULL, *color_code_sym = NULL;

// Aplica las opciones de CLI (tema, fuente, colores, kiosk, transición) a un Slider.
// También se usa para los archivos abiertos luego desde el selector.
static void apply_cli_overrides(Slider *s) {
    if (palette_name) slider_set_theme(s, palette_name);
    if (font_family) strncpy(s->font_family, font_family, sizeof(s->font_family) - 1);
    if (font_scale > 0.1) s->font_scale = font_scale;
    if (color_bg) slider_set_color(s, "bg", color_bg);
    if (color_title) slider_set_color(s, "title", color_title);
    if (color_sub) slider_set_color(s, "sub", color_sub);
    if (color_text) slider_set_color(s, "text", color_text);
    if (color_bullet) slider_set_color(s, "bullet", color_bullet);
    if (color_accent) slider_set_color(s, "accent", color_accent);
    if (kiosk_seconds > 0) s->kiosk_interval_ms = kiosk_seconds * 1000;
    if (transition_ms >= 0) {
        s->transition_ms = transition_ms;
        s->transition_ms_cli = 1;
    }
    if (color_num) slider_set_color(s, "num", color_num);
    if (color_table_hdr) slider_set_color(s, "table-hdr", color_table_hdr);
    if (color_table_row) slider_set_color(s, "table-row", color_table_row);
    if (color_table_alt) slider_set_color(s, "table-alt", color_table_alt);
    if (color_table_bdr) slider_set_color(s, "table-bdr", color_table_bdr);
    if (color_code_bg) slider_set_color(s, "code-bg", color_code_bg);
    if (color_code_txt) slider_set_color(s, "code-txt", color_code_txt);
    if (color_code_kw) slider_set_color(s, "code-kw", color_code_kw);
    if (color_code_com) slider_set_color(s, "code-com", color_code_com);
    if (color_code_str) slider_set_color(s, "code-str", color_code_str);
    if (color_code_sym) slider_set_color(s, "code-sym", color_code_sym);
}

int main(int argc, char *argv[]) {
    const char **md_paths = calloc((size_t)argc + 1, sizeof(char *));
    int n_paths = 0;
    if (!md_paths) return 1;
    int export_png = 0;
    int export_pdf = 0;
    int export_svg = 0;
    int export_gif = 0;
    int export_jpg = 0;
    int target_slide = -1;
    int export_w = 1080;
    int export_h = 1080;
    int remote = 0;
    const char *remote_sock = NULL;
    const char *remote_root = NULL;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--palette") == 0 || strcmp(argv[i], "-p") == 0) {
            if (i + 1 < argc) palette_name = argv[++i];
        } else if (strcmp(argv[i], "--font-family") == 0 || strcmp(argv[i], "-f") == 0) {
            if (i + 1 < argc) font_family = argv[++i];
        } else if (strcmp(argv[i], "--font-scale") == 0 || strcmp(argv[i], "-s") == 0) {
            if (i + 1 < argc) font_scale = atof(argv[++i]);
        } else if (strcmp(argv[i], "--export") == 0 || strcmp(argv[i], "-e") == 0) {
            if (i + 1 < argc) {
                const char *type = argv[++i];
                if (strcmp(type, "pdf") == 0) export_pdf = 1;
                else if (strcmp(type, "png") == 0) export_png = 1;
                else if (strcmp(type, "svg") == 0) export_svg = 1;
                else if (strcmp(type, "gif") == 0) export_gif = 1;
                else if (strcmp(type, "jpg") == 0 || strcmp(type, "jpeg") == 0) export_jpg = 1;
                else {
                    fprintf(stderr, "Error: Tipo de exportación desconocido '%s'. Use 'pdf', 'png', 'svg', 'gif' o 'jpg'.\n", type);
                    return 1;
                }
            } else {
                // Default a png si no se especifica tipo
                export_png = 1;
            }
        } else if (strcmp(argv[i], "--export-res") == 0 || strcmp(argv[i], "-er") == 0) {
            if (i + 1 < argc) {
                sscanf(argv[++i], "%dx%d", &export_w, &export_h);
            }
        } else if (strcmp(argv[i], "--slide") == 0 || strcmp(argv[i], "-sl") == 0) {
            if (i + 1 < argc) target_slide = atoi(argv[++i]);
        } else if (strcmp(argv[i], "--bg") == 0) {
            if (i + 1 < argc) color_bg = argv[++i];
        } else if (strcmp(argv[i], "--title") == 0) {
            if (i + 1 < argc) color_title = argv[++i];
        } else if (strcmp(argv[i], "--sub") == 0 || strcmp(argv[i], "--subtitle") == 0) {
            if (i + 1 < argc) color_sub = argv[++i];
        } else if (strcmp(argv[i], "--text") == 0 || strcmp(argv[i], "--body") == 0) {
            if (i + 1 < argc) color_text = argv[++i];
        } else if (strcmp(argv[i], "--bullet") == 0) {
            if (i + 1 < argc) color_bullet = argv[++i];
        } else if (strcmp(argv[i], "--accent") == 0) {
            if (i + 1 < argc) color_accent = argv[++i];
        } else if (strcmp(argv[i], "--kiosk") == 0 || strcmp(argv[i], "--auto-advance") == 0) {
            if (i + 1 < argc) kiosk_seconds = atoi(argv[++i]);
        } else if (strcmp(argv[i], "--transition-ms") == 0) {
            const char *val = (i + 1 < argc) ? argv[++i] : "";
            if (!parse_transition_ms(val, &transition_ms)) {
                fprintf(stderr, "Error: --transition-ms espera un valor en ms de 0 a %d (recibido: '%s')\n",
                        TRANSITION_MAX_MS, val);
                free(md_paths);
                return 1;
            }
        } else if (strcmp(argv[i], "--num") == 0 || strcmp(argv[i], "--number") == 0) {
            if (i + 1 < argc) color_num = argv[++i];
        } else if (strcmp(argv[i], "--table-hdr") == 0) {
            if (i + 1 < argc) color_table_hdr = argv[++i];
        } else if (strcmp(argv[i], "--table-row") == 0) {
            if (i + 1 < argc) color_table_row = argv[++i];
        } else if (strcmp(argv[i], "--table-alt") == 0) {
            if (i + 1 < argc) color_table_alt = argv[++i];
        } else if (strcmp(argv[i], "--table-bdr") == 0) {
            if (i + 1 < argc) color_table_bdr = argv[++i];
        } else if (strcmp(argv[i], "--code-bg") == 0) {
            if (i + 1 < argc) color_code_bg = argv[++i];
        } else if (strcmp(argv[i], "--code-txt") == 0) {
            if (i + 1 < argc) color_code_txt = argv[++i];
        } else if (strcmp(argv[i], "--code-kw") == 0) {
            if (i + 1 < argc) color_code_kw = argv[++i];
        } else if (strcmp(argv[i], "--code-com") == 0) {
            if (i + 1 < argc) color_code_com = argv[++i];
        } else if (strcmp(argv[i], "--code-str") == 0) {
            if (i + 1 < argc) color_code_str = argv[++i];
        } else if (strcmp(argv[i], "--code-sym") == 0) {
            if (i + 1 < argc) color_code_sym = argv[++i];
        } else if (strcmp(argv[i], "--presenter") == 0) {
            backend_enable_presenter();
        } else if (strcmp(argv[i], "--backend") == 0) {
            const char *name = i + 1 < argc ? argv[++i] : "";
            if (backend_select(name) != 0) {
                fprintf(stderr, "Error: --backend no admite '%s' (auto, wayland o x11; en Windows solo auto)\n", name);
                return 1;
            }
        } else if (strcmp(argv[i], "--remote") == 0) {
            remote = 1;
        } else if (strcmp(argv[i], "--remote-socket") == 0) {
            remote = 1;
            if (i + 1 < argc) remote_sock = argv[++i];
        } else if (strcmp(argv[i], "--remote-root") == 0) {
            remote = 1;
            if (i + 1 < argc) remote_root = argv[++i];
        } else if (strcmp(argv[i], "--version") == 0 || strcmp(argv[i], "-v") == 0) {
            print_version();
            return 0;
        } else if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            print_help(argv[0]);
            return 0;
        } else {
            md_paths[n_paths++] = argv[i];
        }
    }

    int do_export = export_png || export_pdf || export_svg || export_gif || export_jpg;

    // Sin archivos y sin exportación: el backend abre el selector de archivos
    if (n_paths == 0 && do_export) {
        print_help(argv[0]);
        free(md_paths);
        return 1;
    }

    if (!do_export) {
        Slider **sliders = calloc((size_t)n_paths + 1, sizeof(Slider *));
        int n_ok = 0;
        for (int i = 0; i < n_paths; i++) {
            Slider *ls = slider_load(md_paths[i]);
            if (!ls) continue;
            apply_cli_overrides(ls);
            fprintf(stderr, "[slides] %d slide(s) cargados desde %s (tema: %s, font: %s, scale: %.1f)\n",
                    slider_get_count(ls), md_paths[i], ls->theme->name, ls->font_family, ls->font_scale);
            sliders[n_ok++] = ls;
        }
        // Si se pidieron archivos y ninguno cargó, error (no abrir el selector)
        if (n_paths > 0 && n_ok == 0) {
            free(sliders);
            free(md_paths);
            return 1;
        }
        if (remote) {
            // Carpeta raíz: --remote-root, o la del primer archivo, o la actual
            char root[PATH_MAX] = ".";
            char real[PATH_MAX];
            if (remote_root) {
                snprintf(root, sizeof(root), "%s", remote_root);
            } else if (n_ok > 0 && path_real(sliders[0]->filepath, real)) {
                char *slash = strrchr(real, '/');
                // "/x.md" y "C:/x.md": la raíz conserva la barra
                if (slash && (slash == real || slash[-1] == ':')) slash[1] = '\0';
                else if (slash) *slash = '\0';
                snprintf(root, sizeof(root), "%s", real);
            }
            backend_enable_remote(remote_sock, root);
        }
        int rc = backend_run(sliders, n_ok, apply_cli_overrides);
        free(sliders);
        free(md_paths);
        return rc;
    }

    // Exportación: solo el primer archivo
    const char *md_path = md_paths[0];
    Slider *s = slider_load(md_path);
    free(md_paths);
    if (!s) return 1;
    apply_cli_overrides(s);

    int n_slides = slider_get_count(s);
    fprintf(stderr, "[slides] %d slide(s) cargados desde %s (tema: %s, font: %s, scale: %.1f)\n", 
            n_slides, md_path, s->theme->name, s->font_family, s->font_scale);

    if (export_png || export_pdf || export_svg || export_gif || export_jpg) {
        if (export_pdf) {
            char filename[1024];
            strncpy(filename, md_path, sizeof(filename) - 1);
            filename[sizeof(filename) - 1] = '\0';
            
            // Quitar extensión .md si existe y añadir .pdf
            char *dot = strrchr(filename, '.');
            if (dot && strcmp(dot, ".md") == 0) {
                strcpy(dot, ".pdf");
            } else {
                strncat(filename, ".pdf", sizeof(filename) - strlen(filename) - 1);
            }

            if (slider_export_pdf(s, filename, export_w, export_h) == 0) {
                printf("Exportado PDF: %s (%dx%d)\n", filename, export_w, export_h);
            } else {
                fprintf(stderr, "Fallo al exportar PDF: %s\n", filename);
            }
        }

        if (export_svg) {
            int start = (target_slide >= 0) ? target_slide : 0;
            int end   = (target_slide >= 0) ? target_slide + 1 : n_slides;
            
            if (start < 0 || start >= n_slides) {
                fprintf(stderr, "Error: Slide %d fuera de rango (0-%d)\n", target_slide, n_slides-1);
                slider_free(s);
                return 1;
            }

            for (int i = start; i < end; i++) {
                char filename[1024];
                snprintf(filename, sizeof(filename), "slide_%d.svg", i + 1);
                if (slider_export_svg(s, i, filename, export_w, export_h) == 0) {
                    printf("Exportado SVG: %s (%dx%d)\n", filename, export_w, export_h);
                } else {
                    fprintf(stderr, "Fallo al exportar SVG: %s\n", filename);
                }
            }
        }

        if (export_gif) {
            char filename[1024];
            strncpy(filename, md_path, sizeof(filename) - 1);
            filename[sizeof(filename) - 1] = '\0';
            char *dot = strrchr(filename, '.');
            if (dot && strcmp(dot, ".md") == 0) {
                strcpy(dot, ".gif");
            } else {
                strncat(filename, ".gif", sizeof(filename) - strlen(filename) - 1);
            }

            if (slider_export_gif(s, filename, export_w, export_h) == 0) {
                printf("Exportado GIF: %s (%dx%d, %d slides animados)\n", filename, export_w, export_h, n_slides);
            } else {
                fprintf(stderr, "Fallo al exportar GIF: %s\n", filename);
            }
        }

        if (export_png) {
            int start = (target_slide >= 0) ? target_slide : 0;
            int end   = (target_slide >= 0) ? target_slide + 1 : n_slides;
            
            if (start < 0 || start >= n_slides) {
                fprintf(stderr, "Error: Slide %d fuera de rango (0-%d)\n", target_slide, n_slides-1);
                slider_free(s);
                return 1;
            }

            for (int i = start; i < end; i++) {
                char filename[1024];
                snprintf(filename, sizeof(filename), "slide_%d.png", i + 1);
                if (slider_export_png(s, i, filename, export_w, export_h) == 0) {
                    printf("Exportado PNG: %s (%dx%d)\n", filename, export_w, export_h);
                } else {
                    fprintf(stderr, "Fallo al exportar PNG: %s\n", filename);
                }
            }
        }

        if (export_jpg) {
            int start = (target_slide >= 0) ? target_slide : 0;
            int end   = (target_slide >= 0) ? target_slide + 1 : n_slides;

            if (start < 0 || start >= n_slides) {
                fprintf(stderr, "Error: Slide %d fuera de rango (0-%d)\n", target_slide, n_slides-1);
                slider_free(s);
                return 1;
            }

            for (int i = start; i < end; i++) {
                char filename[1024];
                snprintf(filename, sizeof(filename), "slide_%d.jpg", i + 1);
                if (slider_export_jpg(s, i, filename, export_w, export_h, 90) == 0) {
                    printf("Exportado JPG: %s (%dx%d)\n", filename, export_w, export_h);
                } else {
                    fprintf(stderr, "Fallo al exportar JPG: %s\n", filename);
                }
            }
        }

        slider_free(s);
        return 0;
    }

    slider_free(s);
    return 0;
}
