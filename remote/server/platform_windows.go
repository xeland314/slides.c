package main

import (
	"os"
	"path/filepath"

	"golang.org/x/sys/windows"
)

// localDir: %LOCALAPPDATA%\c-slides, que solo puede leer el usuario.
func localDir() string {
	return filepath.Join(os.Getenv("LOCALAPPDATA"), "c-slides")
}

// DefaultSocketPath: la misma ruta que remote_default_path() en slides.c.
func DefaultSocketPath() string { return filepath.Join(localDir(), "c-slides.sock") }

func defaultDBPath() string { return filepath.Join(localDir(), "remote.db") }

// initConsole activa los códigos ANSI (el PIN en negrita), que la consola clásica
// de Windows muestra como texto si no se piden.
func initConsole() {
	h := windows.Handle(os.Stdout.Fd())
	var mode uint32
	if windows.GetConsoleMode(h, &mode) == nil {
		_ = windows.SetConsoleMode(h, mode|windows.ENABLE_VIRTUAL_TERMINAL_PROCESSING)
	}
}
