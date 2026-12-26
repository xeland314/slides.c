//go:build !windows

package main

import "path/filepath"

// realPath devuelve la ruta absoluta con todos los enlaces resueltos.
func realPath(path string) (string, error) {
	return filepath.EvalSymlinks(path)
}
