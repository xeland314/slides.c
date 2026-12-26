package main

import (
	"errors"
	"strings"

	"golang.org/x/sys/windows"
)

// realPath devuelve la ruta absoluta con todos los enlaces resueltos. Se pregunta a
// Windows por el archivo ya abierto porque, desde Go 1.23, filepath.EvalSymlinks no
// sigue las uniones de carpetas. Mismo criterio que path_real() en slides.c.
func realPath(path string) (string, error) {
	p, err := windows.UTF16PtrFromString(path)
	if err != nil {
		return "", err
	}
	// BACKUP_SEMANTICS permite abrir también carpetas
	h, err := windows.CreateFile(p, 0,
		windows.FILE_SHARE_READ|windows.FILE_SHARE_WRITE|windows.FILE_SHARE_DELETE,
		nil, windows.OPEN_EXISTING, windows.FILE_FLAG_BACKUP_SEMANTICS, 0)
	if err != nil {
		return "", err
	}
	defer windows.CloseHandle(h)
	buf := make([]uint16, windows.MAX_LONG_PATH)
	n, err := windows.GetFinalPathNameByHandle(h, &buf[0], uint32(len(buf)), 0)
	if err != nil {
		return "", err
	}
	if n >= uint32(len(buf)) {
		return "", errors.New("ruta demasiado larga")
	}
	real := windows.UTF16ToString(buf[:n])
	if rest, ok := strings.CutPrefix(real, `\\?\UNC\`); ok {
		return `\\` + rest, nil
	}
	return strings.TrimPrefix(real, `\\?\`), nil
}
