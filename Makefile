CC = gcc
# Los textos largos se truncan a propósito (strncpy/snprintf a buffers fijos)
CFLAGS = -O2 -Wall -Wextra -Wno-stringop-truncation -Wno-format-truncation -fPIC
AR = ar
RM = rm -f

PREFIX ?= /usr/local
DESTDIR ?=

# Versión unificada (fuente única: src/version.h)
VERSION := $(shell grep '^#define VERSION ' src/version.h | sed 's/.*"\(.*\)"/\1/')

# Detección de Sistema Operativo
ifeq ($(OS),Windows_NT)
    PLATFORM_LIBS = -lgdi32 -luser32 -lcomdlg32 -lws2_32 -ladvapi32
    PKGS = cairo pangocairo
    BACKEND_SRC = src/ui/backend_win32.c
    TARGET_EXE = slides.exe
    TARGET_DLL = slider.dll

    # Auto-detectar MSYS2. Se prefiere UCRT64: MSYS2 está retirando MINGW64, que
    # solo va primero si se compila desde su terminal.
    MINGW_DIR := $(patsubst %/bin/gcc.exe,%,$(firstword \
        $(foreach e,$(if $(filter MINGW64,$(MSYSTEM)),mingw64 ucrt64,ucrt64 mingw64),\
            $(wildcard C:/msys64/$(e)/bin/gcc.exe C:/msys2/$(e)/bin/gcc.exe C:/tools/msys64/$(e)/bin/gcc.exe))))

    ifdef MINGW_DIR
        export PKG_CONFIG_PATH := $(MINGW_DIR)/lib/pkgconfig
    endif

    # Verificar que NO sea Cygwin GCC
    GCC_TARGET := $(shell $(CC) -dumpmachine 2>/dev/null)
    ifneq (,$(findstring cygwin,$(GCC_TARGET)))
        $(warning *******************************************************)
        $(warning Se detectó Cygwin GCC: $(GCC_TARGET))
        $(warning Asegúrate de que UCRT64 esté primero en PATH :)
        $(warning   PATH=C:\msys64\ucrt64\bin;$$$$PATH)
        $(warning O usa: make CC=C:/msys64/ucrt64/bin/gcc)
        $(warning *******************************************************)
    endif
else
    PLATFORM_LIBS = -lm
    PKGS = cairo pangocairo
    BACKEND_SRC = src/ui/backend_unix.c

    # Sistemas de ventanas: se compilan los que tengan sus bibliotecas de
    # desarrollo. Para forzarlo: make X11=0 (solo Wayland) o make WAYLAND=0.
    X11 ?= $(shell pkg-config --exists x11 && echo 1 || echo 0)
    WAYLAND ?= $(shell pkg-config --exists wayland-client wayland-cursor wayland-protocols xkbcommon && command -v wayland-scanner >/dev/null && echo 1 || echo 0)
    ifeq ($(X11),1)
        PKGS += x11
        BACKEND_SRC += src/ui/platform_x11.c
        CFLAGS += -DHAVE_X11
    endif
    ifeq ($(WAYLAND),1)
        PKGS += wayland-client wayland-cursor xkbcommon
        WL_PROTO = src/ui/xdg-shell src/ui/xdg-decoration
        BACKEND_SRC += src/ui/platform_wayland.c $(WL_PROTO:=-protocol.c)
        CFLAGS += -DHAVE_WAYLAND
        WL_PROTO_DIR := $(shell pkg-config --variable=pkgdatadir wayland-protocols)
    endif
    ifeq ($(filter 1,$(X11) $(WAYLAND)),)
        $(error Hace falta X11 (libx11-dev) o Wayland (libwayland-dev wayland-protocols libxkbcommon-dev))
    endif
    TARGET_EXE = slides
    TARGET_DLL = libslider.so
endif

# Flags de pkg-config (con fallback informativo)
PKG_CFLAGS := $(shell pkg-config --cflags $(PKGS) 2>/dev/null)
PKG_LIBS   := $(shell pkg-config --libs   $(PKGS) 2>/dev/null)

ifeq ($(PKG_CFLAGS),)
    $(error pkg-config falló para: $(PKGS). Verifica que las dependencias estén instaladas y PKG_CONFIG_PATH apunte al directorio correcto (eg. C:\msys64\ucrt64\lib\pkgconfig))
endif

CFLAGS += $(PKG_CFLAGS)
LIBS = $(PKG_LIBS) $(PLATFORM_LIBS)

# Fuentes y Objetos
CORE_COMMON_SRC = src/core/parser.c src/core/navigate.c src/core/themes.c src/core/highlighter.c src/render/renderer.c src/render/render_util.c src/render/image_cache.c src/render/render_table.c src/render/render_code.c src/render/render_links.c src/render/render_transition.c src/render/render_layout.c src/render/export_png.c src/render/export_jpg.c src/render/export_pdf.c src/render/export_gif.c src/render/export_svg.c src/core/lexer_c.c src/core/lexer_py.c src/core/lexer_go.c src/core/lexer_js.c src/core/lexer_ts.c src/core/lexer_tsx.c src/core/lexer_html.c src/core/lexer_css.c src/core/lexer_sh.c
# Selector de archivos y pestañas (solo cairo/pango; usados por backend_unix.c)
UI_COMMON_SRC = src/ui/filepicker.c src/ui/filegrid.c src/ui/tabs.c src/ui/thememenu.c src/ui/presenter.c src/ui/pathutil.c src/ui/remote.c src/ui/remote_state.c
CORE_SRC = $(CORE_COMMON_SRC) $(UI_COMMON_SRC) $(BACKEND_SRC)
CORE_OBJ = $(CORE_SRC:.c=.o)

MAIN_SRC = src/ui/main.c src/ui/help.c
MAIN_OBJ = $(MAIN_SRC:.c=.o)
ifeq ($(OS),Windows_NT)
    # Manifiesto de slides.exe: rutas y argumentos en UTF-8
    WINDRES ?= windres
    MAIN_OBJ += src/ui/slides_res.o
endif

# Dependencias de cabeceras generadas por el compilador (.d junto a cada .o):
# un cambio en un .h recompila todos los .c que lo incluyen.
DEPFLAGS = -MMD -MP
DEPS = $(CORE_OBJ:.o=.d) $(MAIN_OBJ:.o=.d)

all: $(TARGET_EXE) $(TARGET_DLL)

$(TARGET_EXE): $(CORE_OBJ) $(MAIN_OBJ)
	$(CC) $^ -o $@ $(LIBS)

$(TARGET_DLL): $(CORE_OBJ)
	$(CC) -shared -o $@ $(CORE_OBJ) $(LIBS)

# --- Man page ---
slides.1: slides.1.in
	sed 's/@VERSION@/$(VERSION)/g' $< > $@

# --- Control remoto: puente HTTP (Go + SQLite) para la app móvil ---
ifeq ($(OS),Windows_NT)
    REMOTE_EXE = slides-remote.exe
else
    REMOTE_EXE = slides-remote
endif

remote: remote/server/$(REMOTE_EXE)

remote/server/$(REMOTE_EXE): $(wildcard remote/server/*.go) remote/server/go.mod
	cd remote/server && go build -o $(REMOTE_EXE) .

test-remote:
	cd remote/server && go test ./...

# --- Tests (Python) ---
test: $(TARGET_DLL) $(TARGET_EXE)
	python3 ports/python/run_all_tests.py

# --- Modelo formal en Lean 4 (formal/): demostraciones y cruce con libslider ---
LAKE ?= $(shell command -v lake || echo "$$HOME/.elan/bin/lake")

lean:
	cd formal && $(LAKE) build

test-lean: lean $(TARGET_DLL)
	python3 ports/python/test_modelo_lean.py

# --- Benchmark de memoria y rendimiento (Linux) ---
bench/bench: bench/bench.c $(CORE_OBJ)
	$(CC) $(CFLAGS) $^ -o $@ $(LIBS)

bench: bench/bench
	./bench/bench

# --- Coverage ---
ifeq ($(OS),Windows_NT)
    COV_DLL = slider_coverage.dll
else
    COV_DLL = libslider_coverage.so
endif
COV_CFLAGS = $(CFLAGS) -O0 -fprofile-arcs -ftest-coverage

coverage: clean_coverage $(if $(WL_PROTO),src/ui/xdg-shell-client-protocol.h src/ui/xdg-decoration-client-protocol.h) $(WL_PROTO:=-protocol.c) src/core/lexer_c.c src/core/lexer_py.c src/core/lexer_go.c src/core/lexer_js.c src/core/lexer_ts.c src/core/lexer_tsx.c src/core/lexer_html.c src/core/lexer_css.c src/core/lexer_sh.c
	$(CC) -shared -o $(COV_DLL) $(CORE_SRC) $(LIBS) $(COV_CFLAGS)
	cp $(COV_DLL) $(TARGET_DLL)
	python3 ports/python/run_all_tests.py
	@echo ""
	@echo "=== Coverage Report ==="
	@for src in parser themes highlighter renderer render_util image_cache render_table \
	            render_code render_links render_transition render_layout export_png export_jpg export_pdf \
	            export_gif export_svg; do \
		gcov $(COV_DLL)-$$src.gcno 2>/dev/null | grep -E "File|Lines executed" | head -2; \
	done
	@echo ""
	@echo "=== Per-file .gcov generated. Use 'gcov <file>.gcov' for line-by-line details ==="

clean_coverage:
	$(RM) *.gcda *.gcno *.gcov
	$(RM) slider_coverage.dll libslider_coverage.so
	$(RM) coverage -rf

# Regla para compilar archivos .l usando Flex automáticamente
src/core/lexer_%.c: src/core/lexer_%.l
	flex -o $@ $<

# --- Protocolos de Wayland (generados con wayland-scanner) ---
src/ui/xdg-shell.xml-path = stable/xdg-shell/xdg-shell.xml
src/ui/xdg-decoration.xml-path = unstable/xdg-decoration/xdg-decoration-unstable-v1.xml

src/ui/xdg-%-protocol.c:
	wayland-scanner private-code $(WL_PROTO_DIR)/$(src/ui/xdg-$*.xml-path) $@

src/ui/xdg-%-client-protocol.h:
	wayland-scanner client-header $(WL_PROTO_DIR)/$(src/ui/xdg-$*.xml-path) $@

src/ui/platform_wayland.o: src/ui/xdg-shell-client-protocol.h src/ui/xdg-decoration-client-protocol.h

# --- Regla genérica de compilación ---
%.o: %.c
	$(CC) $(CFLAGS) $(DEPFLAGS) -c $< -o $@

src/ui/slides_res.o: src/ui/slides.rc src/ui/slides.manifest
	$(WINDRES) -I src/ui $< -o $@

-include $(DEPS)

clean:
	$(RM) $(CORE_OBJ) $(MAIN_OBJ) $(DEPS) $(TARGET_EXE) $(TARGET_DLL)
	$(RM) slides libslider.so bench/bench remote/server/slides-remote
	$(RM) slides.1
	$(RM) src/core/lexer_c.c src/core/lexer_py.c src/core/lexer_go.c src/core/lexer_js.c src/core/lexer_ts.c src/core/lexer_tsx.c src/core/lexer_html.c src/core/lexer_css.c src/core/lexer_sh.c
	$(RM) src/ui/xdg-*-protocol.c src/ui/xdg-*-protocol.h src/ui/platform_*.[od] src/ui/xdg-*.[od]
	$(RM) *.gcda *.gcno *.gcov
	$(RM) slider_coverage.dll libslider_coverage.so
	$(RM) coverage -rf

install: $(TARGET_EXE) slides.1
	install -d $(DESTDIR)$(PREFIX)/bin
	install -m 755 $(TARGET_EXE) $(DESTDIR)$(PREFIX)/bin/
	install -d $(DESTDIR)$(PREFIX)/share/man/man1
	install -m 644 slides.1 $(DESTDIR)$(PREFIX)/share/man/man1/

.PHONY: all clean test bench install coverage clean_coverage remote test-remote lean test-lean
