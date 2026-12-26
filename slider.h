#ifndef SLIDER_H
#define SLIDER_H

#include <cairo/cairo.h>
#include <stddef.h>

/**
 * @struct Slider
 * @brief Opaque structure representing a collection of slides.
 */
typedef struct Slider Slider;

/**
 * @brief Loads slides from a markdown file.
 * @param path Path to the markdown file.
 * @return A pointer to a Slider object, or NULL on error.
 */
Slider* slider_load(const char *path);

/**
 * @brief Frees the memory associated with a Slider object.
 * @param s The Slider object to free.
 */
void slider_free(Slider *s);

/**
 * @brief Gets the number of slides in the Slider object.
 * @param s The Slider object.
 * @return The number of slides.
 */
int slider_get_count(Slider *s);

/**
 * @brief Renders a specific slide to a Cairo context.
 * @param s The Slider object.
 * @param index The index of the slide to render (0-based).
 * @param cr The Cairo context to render into.
 * @param win_w The width of the target area.
 * @param win_h The height of the target area.
 * @param time_ms Current time in milliseconds (for animations).
 */
void slider_render(Slider *s, int index, cairo_t *cr, int win_w, int win_h, double time_ms);

/**
 * @brief Renders a slide (background included) without transitions, for thumbnails.
 */
void slider_render_static(Slider *s, int index, cairo_t *cr, int w, int h);

/**
 * @brief Like slider_render_static(), but only up to a <!-- pause -->.
 * @param step Pauses already passed: 0 is the first part; < 0 draws the whole slide.
 */
void slider_render_step(Slider *s, int index, int step, cairo_t *cr, int w, int h);

/**
 * @brief Encodes a thumbnail of a slide as JPEG in memory.
 * @param view_w Width of the view the slide is laid out for.
 * @param view_h Height of that view.
 * @param out_w Width of the thumbnail; the height keeps the view's aspect ratio.
 * @param out Receives a malloc'ed buffer that the caller must free().
 * @return Size in bytes, or 0 on error.
 */
size_t slider_preview_jpg(Slider *s, int index, int view_w, int view_h, int out_w,
                          int quality, unsigned char **out);

/**
 * @brief Like slider_preview_jpg(), but only up to a <!-- pause --> (see slider_render_step()).
 */
size_t slider_preview_step_jpg(Slider *s, int index, int step, int view_w, int view_h, int out_w,
                               int quality, unsigned char **out);

/**
 * @brief Exports a specific slide to a PNG file.
 * @param s The Slider object.
 * @param index The index of the slide to export (0-based).
 * @param path The output path (e.g., "slide_1.png").
 * @param w Width of the output image.
 * @param h Height of the output image.
 * @return 0 on success, non-zero on error.
 */
int slider_export_png(Slider *s, int index, const char *path, int w, int h);
int slider_export_jpg(Slider *s, int index, const char *path, int w, int h, int quality);

/**
 * @brief Exports all slides to a single PDF file.
 * @param s The Slider object.
 * @param path The output path (e.g., "presentation.pdf").
 * @param w Width of the output pages.
 * @param h Height of the output pages.
 * @return 0 on success, non-zero on error.
 */
int slider_export_pdf(Slider *s, const char *path, int w, int h);

/**
 * @brief Exports all slides as an animated GIF file.
 * @param s The Slider object.
 * @param path The output path (e.g., "presentation.gif").
 * @param w Width of the output frames.
 * @param h Height of the output frames.
 * @return 0 on success, non-zero on error.
 */
int slider_export_gif(Slider *s, const char *path, int w, int h);

/**
 * @brief Exports a specific slide to an SVG file.
 * @param s The Slider object.
 * @param index The index of the slide to export (0-based).
 * @param path The output path (e.g., "slide_1.svg").
 * @param w Width of the SVG viewport.
 * @param h Height of the SVG viewport.
 * @return 0 on success, non-zero on error.
 */
int slider_export_svg(Slider *s, int index, const char *path, int w, int h);

// ── Property accessors ───────────────────────────────────────────────────────

/**
 * @brief Sets the visual theme for the slides.
 * @param s The Slider object.
 * @param theme_name Name of the theme (e.g., "dark", "rose", "monokai", "nord", "light").
 */
void slider_set_theme(Slider *s, const char *theme_name);

/**
 * @brief Sets the font family used for rendering text.
 * @param s The Slider object.
 * @param font_family Pango-compatible font family name (e.g., "Arial", "Inter").
 */
void slider_set_font_family(Slider *s, const char *font_family);

/**
 * @brief Sets the global font scale factor.
 * @param s The Slider object.
 * @param font_scale Scale factor (1.0 is default, > 0.1).
 */
void slider_set_font_scale(Slider *s, double font_scale);

/**
 * @brief Gets the name of the currently active theme.
 * @param s The Slider object.
 * @return The theme name string.
 */
const char* slider_get_theme_name(Slider *s);

/**
 * @brief Gets the current font family name.
 * @param s The Slider object.
 * @return The font family string.
 */
const char* slider_get_font_family(Slider *s);

/**
 * @brief Gets the current font scale factor.
 * @param s The Slider object.
 * @return The font scale factor.
 */
double slider_get_font_scale(Slider *s);

/**
 * @brief Prints the presenter notes of a slide to the terminal.
 * @param s The Slider object.
 * @param index The index of the slide.
 */
void slider_print_notes(Slider *s, int index);

/**
 * @brief Overrides a single color in the current theme.
 * @param s The Slider object.
 * @param key Color key: "bg", "title", "sub"/"subtitle", "body"/"text",
 *            "bullet", "accent", "num"/"number",
 *            "table-hdr", "table-row", "table-alt", "table-bdr",
 *            "code-bg", "code-txt", "code-kw", "code-com", "code-str",
 *            "code-sym".
 * @param hex Hex color string (e.g., "#ff6b6b").
 */
void slider_set_color(Slider *s, const char *key, const char *hex);

#endif // SLIDER_H
