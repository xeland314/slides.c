package main

import (
	"bufio"
	"errors"
	"io/fs"
	"os"
	"path/filepath"
	"regexp"
	"sort"
	"strings"
	"sync"
	"time"
)

const (
	maxScanFiles = 5000
	maxScanDepth = 12
	rescanAfter  = 15 * time.Second
)

// Directorios que nunca contienen presentaciones y pueden ser enormes.
var skipDirs = map[string]bool{"node_modules": true, "vendor": true, "target": true, "build": true, "dist": true, "__pycache__": true}

func isMarkdown(name string) bool {
	ext := strings.ToLower(filepath.Ext(name))
	return ext == ".md" || ext == ".markdown"
}

// Indexer mantiene en SQLite la lista de presentaciones de la carpeta abierta
// (y sus subcarpetas). Solo relee los archivos que cambiaron.
type Indexer struct {
	store *Store
	mu    sync.Mutex
	last  map[string]time.Time
}

func NewIndexer(s *Store) *Indexer {
	return &Indexer{store: s, last: map[string]time.Time{}}
}

type Presentation struct {
	Path  string `json:"path"`  // relativa a la raíz, con '/'
	Dir   string `json:"dir"`   // carpeta relativa ("" = raíz)
	Name  string `json:"name"`  // nombre de archivo
	Title string `json:"title"` // primer título del archivo
	Size  int64  `json:"size"`
	Mtime int64  `json:"mtime"`
}

// List devuelve las presentaciones de root, reindexando si hace falta.
func (ix *Indexer) List(root string, force bool) ([]Presentation, error) {
	ix.mu.Lock()
	defer ix.mu.Unlock()
	if force || time.Since(ix.last[root]) > rescanAfter {
		if err := ix.scan(root); err != nil {
			return nil, err
		}
		ix.last[root] = time.Now()
	}
	files, err := ix.store.indexed(root)
	if err != nil {
		return nil, err
	}
	out := make([]Presentation, 0, len(files))
	for _, f := range files {
		dir := filepath.ToSlash(filepath.Dir(f.Rel))
		if dir == "." {
			dir = ""
		}
		out = append(out, Presentation{Path: f.Rel, Dir: dir, Name: filepath.Base(f.Rel), Title: f.Title, Size: f.Size, Mtime: f.Mtime})
	}
	// Primero los archivos de la raíz, luego por carpeta
	sort.SliceStable(out, func(i, j int) bool {
		if out[i].Dir != out[j].Dir {
			return out[i].Dir < out[j].Dir
		}
		return strings.ToLower(out[i].Name) < strings.ToLower(out[j].Name)
	})
	return out, nil
}

func (ix *Indexer) scan(root string) error {
	cached, err := ix.store.cachedTitles(root)
	if err != nil {
		return err
	}
	var files []indexedFile
	errLimit := errors.New("limit")
	err = filepath.WalkDir(root, func(p string, d fs.DirEntry, err error) error {
		if err != nil {
			if p == root {
				return err
			}
			return nil // carpeta sin permisos: se ignora
		}
		name := d.Name()
		if p != root && strings.HasPrefix(name, ".") {
			if d.IsDir() {
				return fs.SkipDir
			}
			return nil
		}
		rel, _ := filepath.Rel(root, p)
		if d.IsDir() {
			if p != root && (skipDirs[name] || strings.Count(rel, string(filepath.Separator)) >= maxScanDepth) {
				return fs.SkipDir
			}
			return nil
		}
		// Los enlaces simbólicos se omiten: podrían apuntar fuera de la carpeta
		if !d.Type().IsRegular() || !isMarkdown(name) {
			return nil
		}
		info, err := d.Info()
		if err != nil {
			return nil
		}
		rel = filepath.ToSlash(rel)
		f := indexedFile{Rel: rel, Size: info.Size(), Mtime: info.ModTime().Unix()}
		if c, ok := cached[rel]; ok && c.Size == f.Size && c.Mtime == f.Mtime {
			f.Title = c.Title
		} else {
			f.Title = readTitle(p)
		}
		files = append(files, f)
		if len(files) >= maxScanFiles {
			return errLimit
		}
		return nil
	})
	if err != nil && !errors.Is(err, errLimit) {
		return err
	}
	return ix.store.replaceIndex(root, files)
}

// readTitle devuelve el primer encabezado del archivo (saltando el frontmatter).
func readTitle(path string) string {
	f, err := os.Open(path)
	if err != nil {
		return ""
	}
	defer f.Close()
	sc := bufio.NewScanner(f)
	sc.Buffer(make([]byte, 0, 4096), 64*1024)
	inFront, inCode := false, false
	for n := 0; sc.Scan() && n < 400; n++ {
		line := strings.TrimRight(sc.Text(), "\r")
		trim := strings.TrimSpace(line)
		if n == 0 && trim == "---" {
			inFront = true
			continue
		}
		if inFront {
			if trim == "---" {
				inFront = false
			}
			continue
		}
		if strings.HasPrefix(trim, "```") {
			inCode = !inCode
			continue
		}
		if inCode || !strings.HasPrefix(trim, "#") {
			continue
		}
		t := strings.TrimSpace(strings.TrimLeft(trim, "#"))
		t = mdLink.ReplaceAllString(t, "$1")
		t = strings.NewReplacer("**", "", "*", "", "`", "", "__", "").Replace(t)
		if t != "" {
			if len(t) > 160 {
				t = t[:160]
			}
			return t
		}
	}
	return ""
}

var mdLink = regexp.MustCompile(`\[([^\]]*)\]\([^)]*\)`)

var (
	errBadPath     = errors.New("ruta inválida")
	errOutsideRoot = errors.New("la ruta está fuera de la carpeta abierta")
	errNotMarkdown = errors.New("solo se pueden abrir archivos .md o .markdown")
)

// ResolvePath convierte una ruta relativa del móvil en absoluta, garantizando que
// queda dentro de root (también tras resolver enlaces simbólicos).
func ResolvePath(root, rel string) (string, error) {
	if rel == "" || strings.ContainsAny(rel, "\x00\r\n") || filepath.IsAbs(rel) || strings.HasPrefix(rel, "/") {
		return "", errBadPath
	}
	clean := filepath.Clean(filepath.FromSlash(rel))
	if clean == ".." || strings.HasPrefix(clean, ".."+string(filepath.Separator)) {
		return "", errOutsideRoot
	}
	// En Windows descarta además unidades (C:x.md), flujos (a.txt:b.md) y
	// dispositivos (NUL)
	if !filepath.IsLocal(clean) {
		return "", errBadPath
	}
	if !isMarkdown(clean) {
		return "", errNotMarkdown
	}
	realRoot, err := realPath(root)
	if err != nil {
		return "", err
	}
	real, err := realPath(filepath.Join(realRoot, clean))
	if err != nil {
		return "", errors.New("el archivo no existe")
	}
	if !strings.HasPrefix(real, strings.TrimSuffix(realRoot, string(filepath.Separator))+string(filepath.Separator)) {
		return "", errOutsideRoot
	}
	st, err := os.Stat(real)
	if err != nil || !st.Mode().IsRegular() {
		return "", errBadPath
	}
	return real, nil
}

// RelPath es la inversa: ruta absoluta → relativa a root ("" si está fuera).
func RelPath(root, abs string) string {
	rel, err := filepath.Rel(root, abs)
	if err != nil || rel == ".." || strings.HasPrefix(rel, ".."+string(filepath.Separator)) {
		return ""
	}
	return filepath.ToSlash(rel)
}
