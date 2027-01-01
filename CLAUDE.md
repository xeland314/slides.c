# CLAUDE.md

Monorepo de C-Slides: el presentador en C y su control remoto (puente en Go + app Flutter).
Código, comentarios, mensajes de commit y textos de usuario van **en español**.

## Mapa

| Ruta | Lenguaje | Qué es |
| :--- | :--- | :--- |
| `src/core`, `src/render` | C | Parser Markdown, temas, render Cairo/Pango, exportación |
| `src/ui` | C | `backend_unix.c` (bucle de Linux/BSD) sobre `platform.h` (`platform_x11.c`, `platform_wayland.c`), `backend_win32.c`, selector, pestañas, menú de temas, `remote.c` |
| `slider.h` | C | API pública de `libslider.so` (la usan los tests de Python) |
| `ports/python` | Python | Tests con ctypes sobre `libslider.so` |
| `formal` | Lean 4 | Modelo de `parse_line`, la paginación y la navegación, con demostraciones |
| `tools/pptx2slides.py` | Python | Conversor de `.pptx` a Markdown de C-Slides, solo biblioteca estándar |
| `remote/server` | Go 1.24 | `slides-remote`: puente HTTP/SSE ↔ socket de slides, SQLite (`modernc.org/sqlite`, sin cgo) |
| `remote/mobile` | Flutter/Dart | App móvil (Android/iOS) |

Detalles de cada parte: `README.md` (presentador) y `remote/README.md` (control remoto, API y seguridad).

## Compilar y probar

Ejecuta los tests de **cada capa que toques**:

```bash
make                          # slides + libslider.so (sin warnings: -Wall -Wextra)
make test                     # tests de Python (incluye ports/python/test_remote.py)
make test-lean                # si tocas parser.c o navigate.c (necesita elan)
make remote && make test-remote        # servidor Go (o: cd remote/server && go test -race ./...)
cd remote/mobile && flutter analyze && flutter test
```

- Go: `gofmt -w .` y `go vet ./...` antes de hacer commit.
- Dart: `dart format lib test`; `flutter analyze` debe quedar sin avisos.
- Los `lexer_*.c` se generan con flex desde `lexer_*.l`: edita el `.l`.

## Contrato del control remoto (cruza las tres capas)

Un cambio en el protocolo se hace **en un solo commit que toque las tres capas**:

1. **C** `src/ui/remote.c` / `remote.h`: comandos (`remote_parse`) y validación de rutas.
   `src/ui/remote_state.c` → `remote_status_json()` produce el JSON de estado.
2. **Go** `remote/server/slides.go` → `Status` (refleja ese JSON);
   `api.go` → `AppStatus` (lo que ve el móvil, con rutas relativas a la raíz).
3. **Dart** `remote/mobile/lib/models.dart` → `SlidesStatus.fromJson` (refleja `AppStatus`).

Tests que fijan el contrato: `ports/python/test_remote.py`, `remote/server/server_test.go`
(`fakeSlides` imita el socket: actualízalo también) y `remote/mobile/test/`.

## Reglas de seguridad (no relajarlas)

- El móvil solo abre `.md`/`.markdown` **dentro de la carpeta raíz** y sus subcarpetas.
  Se valida dos veces, con la ruta real (resolviendo `..` y enlaces simbólicos):
  `remote_parse()` en C y `ResolvePath()` en Go. No quites ninguna de las dos.
- El socket se crea con permisos `0600` (en Windows, una DACL solo para el usuario, puesta antes de escuchar); los tokens se guardan solo como hash SHA-256.
- Cada PIN sirve para un emparejamiento; hay bloqueo tras `maxPairFails` intentos.
- La app nunca envía rutas absolutas: siempre relativas a la raíz.

## Convenciones

- Commits: Conventional Commits en español (`feat:`, `fix:`, `perf:`, `chore:`), en minúscula.
- La versión vive en `src/version.h` (presentador) y en `remote/server/main.go` (puente).
- `remote.c` separa el canal (POSIX y Windows, en sus bloques `#ifdef _WIN32`) de lo común: el
  protocolo y la validación no dependen del sistema. Wine no tiene sockets Unix: en Windows se
  prueba en la CI (`test_remote_win32.py`, `otro-usuario.ps1`).
- Un cambio de comportamiento en `parser.c` o `navigate.c` se hace también en `formal/`: si no,
  falla `make test-lean`.
- Las llamadas a X11 o Wayland van solo en su `platform_*.c`; `backend_unix.c` no depende de ninguno
  (`make X11=0` y `make WAYLAND=0` deben compilar).
- Funcionalidades de Linux/BSD que no existan en Win32 deben documentarse como tales.
