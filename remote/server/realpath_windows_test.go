package main

import (
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"testing"
)

func junction(t *testing.T, link, target string) {
	t.Helper()
	if out, err := exec.Command("cmd", "/c", "mklink", "/J", link, target).CombinedOutput(); err != nil {
		t.Fatalf("mklink /J: %v: %s", err, out)
	}
}

func TestResolvePathWindows(t *testing.T) {
	root := makeTree(t)
	outside := t.TempDir()
	if err := os.WriteFile(filepath.Join(outside, "o.md"), []byte("# x"), 0o644); err != nil {
		t.Fatal(err)
	}
	junction(t, filepath.Join(root, "fuera"), outside)
	junction(t, filepath.Join(root, "dentro"), filepath.Join(root, "sub"))
	if err := os.WriteFile(filepath.Join(root, "notes.txt:oculto.md"), []byte("# x"), 0o644); err != nil {
		t.Fatal(err)
	}

	realRoot, err := realPath(root)
	if err != nil {
		t.Fatal(err)
	}
	ok := map[string]string{
		"A.MD":             "a.md", // mayúsculas del disco
		`sub\b.markdown`:   `sub\b.markdown`,
		"dentro/deep/c.md": `sub\deep\c.md`, // una unión que no sale de la raíz vale
	}
	for rel, want := range ok {
		got, err := ResolvePath(root, rel)
		if err != nil || got != filepath.Join(realRoot, want) {
			t.Errorf("%q: %q, %v; quería %q", rel, got, err, want)
		}
	}
	// La raíz llega de slides.exe con '/'
	if _, err := ResolvePath(filepath.ToSlash(root), "a.md"); err != nil {
		t.Errorf("raíz con '/': %v", err)
	}
	bad := []string{
		"fuera/o.md", `fuera\o.md`, `..\x.md`, `sub\..\..\x.md`, "notes.txt:oculto.md",
		filepath.Join(outside, "o.md"), `\a.md`, "C:a.md", "NUL", "NUL.md", `\\localhost\C$\a.md`,
	}
	for _, rel := range bad {
		if got, err := ResolvePath(root, rel); err == nil {
			t.Errorf("%q debería rechazarse, dio %q", rel, got)
		}
	}
	// Tampoco se listan los archivos del otro lado de la unión
	e := newEnv(t)
	junction(t, filepath.Join(e.root, "fuera"), outside)
	items, err := e.srv.index.List(e.root, true)
	if err != nil {
		t.Fatal(err)
	}
	for _, p := range items {
		if strings.HasPrefix(p.Path, "fuera") {
			t.Errorf("listado %q, fuera de la raíz", p.Path)
		}
	}
}
