# Control remoto para C-Slides

Controla `slides` desde el móvil o desde el navegador de otra computadora: pasa diapositivas, salta a cualquiera, mira la siguiente, lee las
notas del presentador y cambia de presentación entre los `.md` de la carpeta
abierta y sus subcarpetas.

```
 App móvil o navegador ──HTTP/SSE, LAN──▶ slides-remote (Go + SQLite) ──socket Unix──▶ slides --remote
```

| Parte | Dónde | Qué hace |
| :--- | :--- | :--- |
| `slides --remote` | `src/ui/remote.c` | Socket Unix local (solo para tu usuario) con un protocolo de una línea por conexión |
| `slides-remote` | `remote/server` | Puente HTTP en la red local: emparejamiento por PIN, índice de presentaciones, historial |
| Página web | `remote/server/web` | Presentador para el navegador; va incrustada en `slides-remote` |
| App | `remote/mobile` | Mando, notas, navegador de carpetas y búsqueda (Android/iOS) |

## Uso

```bash
make && make remote

./slides --remote charlas/intro.md     # 1. presentador con control remoto
remote/server/slides-remote            # 2. puente: imprime la URL y el PIN
```

En la app, el servidor aparece solo en **En tu red** (descubrimiento UDP). Si no
aparece, escribe la IP que imprime `slides-remote` (p. ej. `192.168.1.20:8765`).
Escribe el PIN, pulsa **Emparejar** y listo: el móvil queda emparejado, no hace
falta repetirlo.

En Windows es igual, con `slides.exe` y `slides-remote.exe` en dos terminales (Windows 10 1903 o
posterior). La primera vez, el cortafuegos pregunta por `slides-remote.exe`: permítelo en redes
**privadas**; si no, el móvil no podrá conectarse.

### Desde otra computadora

Abre en un navegador la URL que imprime `slides-remote` (p. ej. `http://192.168.1.20:8765`) y
escribe el PIN. No hay que instalar nada, así que vale Windows, macOS o Linux. La computadora
que proyecta puede ser Linux/BSD o Windows.

La página muestra la diapositiva actual, la siguiente, las notas, un cronómetro y la hora:

| Tecla | Acción |
| :--- | :--- |
| `→` `AvPág` `Espacio` `Intro` | Siguiente |
| `←` `RePág` `Retroceso` | Anterior |
| `Inicio` / `Fin` | Primera / última |
| `G` | Ir a una diapositiva |
| `O` | Presentaciones de la carpeta |
| `R` | Reiniciar el cronómetro |
| `+` / `-` | Tamaño de las notas |

El navegador guarda el token hasta que pulses **Desemparejar**: hazlo si la computadora no es tuya.

### Carpeta abierta

El móvil solo puede abrir presentaciones dentro de la **carpeta raíz** y sus
subcarpetas:

- por defecto, la carpeta del primer archivo pasado a `slides`;
- sin archivos (selector), la carpeta actual;
- o la que indiques con `--remote-root DIR`.

`slides` lo comprueba con la ruta real (resuelve `..` y los enlaces simbólicos),
y `slides-remote` lo vuelve a comprobar antes de enviar el comando. Las carpetas
ocultas, `node_modules`, `vendor`, `build`, `dist` y `target` no se indexan.

### Opciones

`slides`:

| Flag | Descripción |
| :--- | :--- |
| `--remote` | Activa el socket de control |
| `--remote-root <dir>` | Carpeta raíz permitida (implica `--remote`) |
| `--remote-socket <ruta>` | Ruta del socket. Por defecto `$XDG_RUNTIME_DIR/c-slides.sock` o `/tmp/c-slides-<uid>.sock`; en Windows, `%LOCALAPPDATA%\c-slides\c-slides.sock` |

`slides-remote`:

| Flag | Por defecto | Descripción |
| :--- | :--- | :--- |
| `-addr` | `:8765` | Dirección HTTP |
| `-discover` | `:8766` | Puerto UDP de descubrimiento (`""` lo desactiva) |
| `-socket` | igual que `slides` | Socket de `slides` |
| `-db` | `~/.local/share/c-slides/remote.db`; en Windows, `%LOCALAPPDATA%\c-slides\remote.db` | Base de datos SQLite |

Subcomandos de administración:

```bash
slides-remote devices        # dispositivos emparejados
slides-remote revoke 3       # revoca uno (la app vuelve a pedir PIN)
slides-remote revoke all
```

## Seguridad

- El socket de `slides` solo lo puede abrir tu usuario (`0600`; en Windows, el permiso equivalente).
- Cada PIN (6 dígitos, aleatorio) sirve para **un** emparejamiento y luego cambia.
  Tras 5 PIN erróneos, el emparejamiento se bloquea 60 s.
- El token del móvil (256 bits) se guarda en SQLite solo como hash SHA-256.
- El tráfico va en HTTP sin cifrar: úsalo en redes de confianza (tu Wi-Fi, el
  hotspot del móvil). Con tráfico expuesto, alguien de la misma red podría
  capturar el token y pasar diapositivas o abrir otras presentaciones de la carpeta,
  pero nunca leer archivos ni salir de ella.

## Sin la misma red: túnel de Cloudflare

Si el móvil y el ordenador no comparten red (Wi-Fi de un evento con aislamiento de
clientes, datos móviles…), expón el puente con un túnel. El tráfico pasa a ir
**cifrado (HTTPS)** entre el móvil y Cloudflare.

```bash
./slides --remote charla.md
remote/server/slides-remote -addr 127.0.0.1:8765 -discover ""   # solo local, sin UDP
cloudflared tunnel --url http://127.0.0.1:8765                  # imprime https://xxxx.trycloudflare.com
```

En la app escribe la URL `https://…` completa (sin puerto) y el PIN. El
descubrimiento automático no funciona a través del túnel.

Ten en cuenta:

- **El puente queda en Internet**: cualquiera con la URL llega a `/api/pair`. El PIN
  es de un solo uso y se bloquea 60 s cada 5 fallos, pero abre el túnel solo
  durante la charla y ciérralo al terminar. Con `-addr 127.0.0.1` evitas exponerlo
  también en la red local.
- Las URL de `trycloudflare.com` cambian en cada arranque: al cambiar de URL hay que
  volver a emparejar desde la app (Desemparejar → nuevo PIN). Para una
  URL fija, usa un túnel con nombre en tu dominio y, si quieres una capa más,
  protégelo con Cloudflare Access.
- La latencia sube (el comando va al borde de Cloudflare y vuelve), normalmente
  unas decenas de milisegundos: de sobra para pasar diapositivas.

## Protocolo del socket

Una línea por conexión; la respuesta es una línea JSON con el estado actual
(o `"ok":false` y `"error"`):

```
status | next | prev | first | last | goto N | open /ruta/absoluta.md | preview N ANCHO [PARTE]
```

```bash
echo next | socat - UNIX-CONNECT:$XDG_RUNTIME_DIR/c-slides.sock
```

Si la diapositiva tiene `<!-- pause -->`, `next` y `prev` pasan antes por sus partes. El estado
incluye `step` (pausas ya pasadas) y `steps` (pausas en total, 0 si no tiene).

`preview` no cambia nada: devuelve la diapositiva `N` (desde 0) de la presentación activa
como `{"ok":true,"slide":N,"rev":R,"jpg":"<base64>"}`, con un ancho de 80 a 1280 px. Con `PARTE`,
solo hasta esa pausa. El
`rev` del estado cambia con la presentación, su recarga, el tema o el tamaño de la ventana:
mientras sea el mismo, las miniaturas guardadas siguen valiendo.

## API HTTP

Las rutas `/api/`, salvo `info` y `pair`, piden `Authorization: Bearer <token>`.

| Método | Ruta | Cuerpo / respuesta |
| :--- | :--- | :--- |
| GET | `/` | página web (sin token: no contiene datos) |
| GET | `/api/info` | versión y si `slides` está corriendo |
| POST | `/api/pair` | `{"pin","device"}` → `{"token"}` |
| POST | `/api/unpair` | olvida este dispositivo |
| GET | `/api/status` | estado (rutas relativas a la carpeta raíz) |
| GET | `/api/events` | Server-Sent Events con el estado cada vez que cambia |
| GET | `/api/preview` | `?slide=N&width=W` (y `&step=P`, solo hasta esa pausa) → miniatura `image/jpeg`; su `rev`, en la cabecera `X-Slides-Rev` |
| POST | `/api/command` | `{"action":"next\|prev\|first\|last\|goto","slide":N}` |
| GET | `/api/presentations` | `.md` de la carpeta y subcarpetas (`?refresh=1` reindexa) |
| POST | `/api/open` | `{"path":"sub/charla.md"}` |
| GET | `/api/recent` | últimas abiertas desde el móvil |

Si `slides` no está corriendo, las rutas que lo necesitan devuelven `503`.

## App móvil

```bash
cd remote/mobile
flutter run                     # con el móvil conectado por USB
flutter build apk --release     # APK en build/app/outputs/flutter-apk/
```

- Botones grandes de anterior/siguiente, o desliza sobre la pantalla.
- **Ir a…** muestra una cuadrícula con todas las diapositivas.
- Miniaturas de la diapositiva actual y la siguiente. Necesitan `slides` y
  `slides-remote` de la misma versión que la app; con unos anteriores no aparecen.
- Las notas `<!-- notes: ... -->` de cada diapositiva aparecen en el móvil.
- La pantalla no se apaga mientras el mando está abierto.
- El estado llega en vivo: si avanzas con el teclado del ordenador, el móvil
  también se actualiza.

## Tests

```bash
make test          # incluye ports/python/test_remote.py (parser y socket)
python ports/python/test_remote_win32.py   # en Windows, de extremo a extremo
make test-remote   # servidor Go
cd remote/mobile && flutter test
```

## Limitaciones

- En Windows no hay pestañas: abrir una presentación sustituye a la que estaba.
- En Linux/BSD, desde el móvil se controla la pestaña activa; abrir una presentación ya abierta
  cambia a su pestaña.
