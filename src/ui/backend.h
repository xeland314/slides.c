#ifndef BACKEND_H
#define BACKEND_H

#include "../../slider.h"

/**
 * @brief Inicia el backend gráfico (ventana, eventos, loop).
 *        Bloquea hasta que el usuario cierra la aplicación.
 * @param initial     Array de Slider* ya cargados (puede ser NULL si n_initial == 0).
 *                    El backend toma posesión de todos y los libera al salir.
 * @param n_initial   Número de presentaciones iniciales. Con 0 se abre el selector de archivos.
 * @param configure   Callback para aplicar la configuración (CLI) a los Slider que el
 *                    backend cargue después (selector de archivos). Puede ser NULL.
 * @return Código de salida del proceso (0 = OK).
 */
int backend_run(Slider **initial, int n_initial, void (*configure)(Slider *));

/**
 * @brief Activa el control remoto local antes de backend_run() (ver remote.h).
 * @param sock_path Ruta del socket Unix, o NULL para la ruta por defecto.
 * @param root      Carpeta raíz: solo se pueden abrir presentaciones dentro de ella.
 */
void backend_enable_remote(const char *sock_path, const char *root);

/**
 * @brief Elige el sistema de ventanas antes de backend_run(): "auto" (Wayland si la
 *        sesión lo es; si no, X11), "wayland" o "x11". En Windows solo vale "auto".
 * @return 0, o -1 si el nombre no es válido.
 */
int backend_select(const char *name);

/**
 * @brief Abre la ventana del presentador (notas) al arrancar. Solo Linux/BSD: en
 *        Windows avisa y no hace nada.
 */
void backend_enable_presenter(void);

#endif // BACKEND_H
