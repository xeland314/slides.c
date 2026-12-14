// Benchmark de memoria y rendimiento: `make bench` (solo Linux/glibc).
// Cada escenario corre en un proceso hijo para que las cachés globales y el
// heap de uno no contaminen al siguiente. Los archivos de prueba se generan en
// un directorio temporal; las imágenes salen de examples/.
#include "../slider.h"
#include "../src/core/internal.h"
#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static char tmpdir[] = "/tmp/slides-bench-XXXXXX";

static double now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
}

static long rss_kb(void) {
    long total = 0, res = 0;
    FILE *f = fopen("/proc/self/statm", "r");
    if (f) {
        if (fscanf(f, "%ld %ld", &total, &res) != 2) res = 0;
        fclose(f);
    }
    return res * (sysconf(_SC_PAGESIZE) / 1024);
}

static long heap_kb(void) {            // bytes pedidos a malloc y aún vivos
    struct mallinfo2 m = mallinfo2();
    return (long)((m.uordblks + m.hblkhd) / 1024);
}

static long peak_kb(void) {
    struct rusage r;
    getrusage(RUSAGE_SELF, &r);
    return r.ru_maxrss;
}

// ── Presentaciones sintéticas ────────────────────────────────────────────────

static FILE *deck(char *path, size_t n, const char *name) {
    snprintf(path, n, "%s/%s.md", tmpdir, name);
    FILE *f = fopen(path, "w");
    if (!f) { perror(path); exit(1); }
    return f;
}

static void gen_text(char *path, size_t n, const char *name, int slides) {
    FILE *f = deck(path, n, name);
    for (int i = 0; i < slides; i++) {
        fprintf(f, "%s# Diapositiva %d\n\n## Un subtítulo\n\n", i ? "---\n" : "", i + 1);
        for (int k = 0; k < 8; k++)
            fprintf(f, "- Punto %d con **negrita**, `código` y algo más de texto\n", k);
        fprintf(f, "\n> Una cita\n\nUn párrafo de cierre.\n<!-- notes: recordar esto -->\n");
    }
    fclose(f);
}

static void gen_code(char *path, size_t n) {
    FILE *f = deck(path, n, "codigo");
    for (int i = 0; i < 20; i++) {
        fprintf(f, "%s# Código %d\n\n```c\n", i ? "---\n" : "", i + 1);
        for (int k = 0; k < 16; k++)
            fprintf(f, "    for (int i = %d; i < 10; i++) printf(\"%%d\\n\", i); // nota\n", k);
        fprintf(f, "```\n");
    }
    fclose(f);
}

static void gen_table(char *path, size_t n) {
    FILE *f = deck(path, n, "tablas");
    for (int i = 0; i < 20; i++) {
        fprintf(f, "%s# Tabla %d\n\n| A | B | C | D | E |\n|---|---|---|---|---|\n", i ? "---\n" : "", i + 1);
        for (int k = 0; k < 10; k++)
            fprintf(f, "| celda %d | **dos** | tres | `cuatro` | cinco |\n", k);
    }
    fclose(f);
}

static void gen_image(char *path, size_t n, const char *name, const char *img) {
    char cwd[1024];
    if (!getcwd(cwd, sizeof(cwd))) exit(1);
    FILE *f = deck(path, n, name);
    fprintf(f, "# Imagen\n\n!%s/examples/%s\n---\n# Otra\n", cwd, img);
    fclose(f);
}

// ── Escenarios ───────────────────────────────────────────────────────────────

static void background(cairo_t *cr) {
    cairo_set_source_rgb(cr, 0, 0, 0);
    cairo_paint(cr);
}

static void run(const char *name, const char *path) {
    fflush(stdout);
    pid_t pid = fork();
    if (pid == 0) {
        if (!freopen("/dev/null", "w", stderr)) _exit(1);

        // Carga: media de varias, liberando cada vez
        double t0 = now_ms();
        const int loads = 50;
        for (int i = 0; i < loads; i++) slider_free(slider_load(path));
        double t_load = (now_ms() - t0) / loads;

        malloc_trim(0);
        long h0 = heap_kb(), r0 = rss_kb();
        Slider *s = slider_load(path);
        if (!s) _exit(1);
        long h_model = heap_kb() - h0, r_model = rss_kb() - r0;

        cairo_surface_t *sf = cairo_image_surface_create(CAIRO_FORMAT_RGB24, WIN_W, WIN_H);
        cairo_t *cr = cairo_create(sf);
        int n = slider_get_count(s);

        // La primera pasada carga fuentes e imágenes: se mide aparte
        t0 = now_ms();
        background(cr);
        slider_render(s, 0, cr, WIN_W, WIN_H, 0.0);
        double t_first = now_ms() - t0;

        int frames = 0;
        t0 = now_ms();
        while (now_ms() - t0 < 400.0) {
            background(cr);
            // El reloj avanza como en la ventana: los GIF cambian de fotograma
            slider_render(s, frames % n, cr, WIN_W, WIN_H, frames * 16.0);
            frames++;
        }
        double t_frame = (now_ms() - t0) / frames;

        double t_trans = 0;
        if (n > 1) {
            frames = 0;
            t0 = now_ms();
            while (now_ms() - t0 < 400.0) {
                s->transition_type = TRANS_FADE;
                s->transition_from = 0;
                slider_render(s, 1, cr, WIN_W, WIN_H, (frames++ * 16) % s->transition_ms);
            }
            t_trans = (now_ms() - t0) / frames;
        }
        long h_all = heap_kb() - h0;

        printf("%-12s %6d %10.3f %9ld %9ld %9ld %9ld %9.2f %9.3f %9.3f\n", name, n,
               t_load, h_model, r_model, h_all, peak_kb(), t_first, t_frame, t_trans);
        fflush(stdout);
        _exit(0);
    }
    int st = 0;
    waitpid(pid, &st, 0);
    if (!WIFEXITED(st) || WEXITSTATUS(st) != 0) printf("%-12s FALLÓ\n", name);
}

int main(void) {
    char path[4096];
    if (!mkdtemp(tmpdir)) { perror("mkdtemp"); return 1; }

    printf("Modelo (bytes): SlideLine %zu, Slide %zu, Slider %zu\n\n",
           sizeof(SlideLine), sizeof(Slide), sizeof(struct Slider));
    printf("%-12s %6s %10s %9s %9s %9s %9s %9s %9s %9s\n", "", "", "carga",
           "modelo", "modelo", "heap tot", "pico RSS", "1er dib.", "dibujo", "transic.");
    printf("%-12s %6s %10s %9s %9s %9s %9s %9s %9s %9s\n", "escenario", "slides", "ms",
           "heap KB", "RSS KB", "KB", "KB", "ms", "ms/fot.", "ms/fot.");

    gen_text(path, sizeof(path), "texto-10", 10);   run("texto-10", path);   unlink(path);
    gen_text(path, sizeof(path), "texto-200", 200); run("texto-200", path);  unlink(path);
    gen_code(path, sizeof(path));                   run("codigo-20", path);  unlink(path);
    gen_table(path, sizeof(path));                  run("tablas-20", path);  unlink(path);
    gen_image(path, sizeof(path), "jpg", "gato.jpg");         run("imagen-jpg", path); unlink(path);
    gen_image(path, sizeof(path), "gif", "transitions.gif");  run("imagen-gif", path); unlink(path);
    rmdir(tmpdir);
    return 0;
}
