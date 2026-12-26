//go:build !windows

package main

import (
	"fmt"
	"os"
	"path/filepath"
)

// DefaultSocketPath: la misma ruta que remote_default_path() en slides.c.
func DefaultSocketPath() string {
	if rt := os.Getenv("XDG_RUNTIME_DIR"); rt != "" {
		return rt + "/c-slides.sock"
	}
	return fmt.Sprintf("/tmp/c-slides-%d.sock", os.Getuid())
}

func defaultDBPath() string {
	dir := os.Getenv("XDG_DATA_HOME")
	if dir == "" {
		home, err := os.UserHomeDir()
		if err != nil {
			return "slides-remote.db"
		}
		dir = filepath.Join(home, ".local", "share")
	}
	return filepath.Join(dir, "c-slides", "remote.db")
}

func initConsole() {}
