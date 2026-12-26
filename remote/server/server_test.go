package main

import (
	"bufio"
	"encoding/json"
	"fmt"
	"io"
	"net"
	"net/http"
	"net/http/httptest"
	"os"
	"path/filepath"
	"strings"
	"sync"
	"testing"
	"time"
)

// fakeSlides imita el socket de slides.c: guarda los comandos y responde con un estado.
type fakeSlides struct {
	mu    sync.Mutex
	root  string
	file  string
	slide int
	count int
	cmds  []string
	ln    net.Listener
}

func startFake(t *testing.T, root string) (*fakeSlides, string) {
	t.Helper()
	sock := filepath.Join(t.TempDir(), "s.sock")
	ln, err := net.Listen("unix", sock)
	if err != nil {
		t.Fatal(err)
	}
	f := &fakeSlides{root: root, file: filepath.Join(root, "a.md"), count: 5, ln: ln}
	t.Cleanup(func() { ln.Close() })
	go func() {
		for {
			c, err := ln.Accept()
			if err != nil {
				return
			}
			line, _ := bufio.NewReader(c).ReadString('\n')
			fmt.Fprintln(c, f.handle(strings.TrimSpace(line)))
			c.Close()
		}
	}()
	return f, sock
}

func (f *fakeSlides) handle(cmd string) string {
	f.mu.Lock()
	defer f.mu.Unlock()
	f.cmds = append(f.cmds, cmd)
	errMsg := ""
	if strings.HasPrefix(cmd, "preview ") {
		var n, w int
		fmt.Sscanf(cmd, "preview %d %d", &n, &w)
		p := Preview{OK: n < f.count, Rev: 7}
		if p.OK {
			p.JPG = []byte("\xff\xd8jpg")
		} else {
			p.Error = "esa diapositiva no existe"
		}
		b, _ := json.Marshal(p)
		return string(b)
	}
	switch {
	case cmd == "next" && f.slide < f.count-1:
		f.slide++
	case cmd == "prev" && f.slide > 0:
		f.slide--
	case strings.HasPrefix(cmd, "goto "):
		fmt.Sscanf(cmd, "goto %d", &f.slide)
	case strings.HasPrefix(cmd, "open "):
		f.file = strings.TrimPrefix(cmd, "open ")
		f.slide = 0
	case cmd == "boom":
		errMsg = "comando desconocido"
	}
	st := Status{OK: errMsg == "", Error: errMsg, Root: f.root, Mode: "presenter",
		Tabs: []string{f.file, "/fuera/x.md"}, File: &f.file, Name: filepath.Base(f.file),
		Slide: f.slide, Count: f.count, Step: 1, Steps: 2, Rev: 7, Title: "Hola", Notes: "nota"}
	b, _ := json.Marshal(st)
	return string(b)
}

func (f *fakeSlides) lastCmd() string {
	f.mu.Lock()
	defer f.mu.Unlock()
	return f.cmds[len(f.cmds)-1]
}

func makeTree(t *testing.T) string {
	t.Helper()
	root, _ := filepath.EvalSymlinks(t.TempDir())
	files := map[string]string{
		"a.md":              "---\ntheme: dark\n---\n# Título **A**\n",
		"sub/b.markdown":    "```\n# no es título\n```\n## Bee\n",
		"sub/deep/c.md":     "sin título\n",
		"enlace.md":         "# Ver [C-Slides](https://x.y) ya\n",
		"notes.txt":         "# no\n",
		".hidden/x.md":      "# oculto\n",
		"node_modules/y.md": "# dep\n",
		"con espacios ñ.md": "# Ñandú\n",
	}
	for rel, body := range files {
		p := filepath.Join(root, rel)
		os.MkdirAll(filepath.Dir(p), 0o755)
		os.WriteFile(p, []byte(body), 0o644)
	}
	return root
}

type testEnv struct {
	srv   *Server
	http  *httptest.Server
	fake  *fakeSlides
	root  string
	token string
}

func newEnv(t *testing.T) *testEnv {
	t.Helper()
	root := makeTree(t)
	fake, sock := startFake(t, root)
	store, err := OpenStore(filepath.Join(t.TempDir(), "t.db"))
	if err != nil {
		t.Fatal(err)
	}
	t.Cleanup(func() { store.Close() })
	srv := NewServer(&SlidesClient{SocketPath: sock}, store, "test", nil)
	hs := httptest.NewServer(srv.Routes())
	t.Cleanup(hs.Close)
	env := &testEnv{srv: srv, http: hs, fake: fake, root: root}
	var out struct{ Token string }
	if code := env.do(t, "POST", "/api/pair", map[string]string{"pin": srv.Pin(), "device": "Pixel"}, &out); code != 200 {
		t.Fatalf("pair: %d", code)
	}
	env.token = out.Token
	return env
}

func (e *testEnv) do(t *testing.T, method, path string, body any, out any) int {
	t.Helper()
	var rd *strings.Reader
	if body != nil {
		b, _ := json.Marshal(body)
		rd = strings.NewReader(string(b))
	} else {
		rd = strings.NewReader("")
	}
	req, _ := http.NewRequest(method, e.http.URL+path, rd)
	if e.token != "" {
		req.Header.Set("Authorization", "Bearer "+e.token)
	}
	resp, err := http.DefaultClient.Do(req)
	if err != nil {
		t.Fatal(err)
	}
	defer resp.Body.Close()
	if out != nil {
		json.NewDecoder(resp.Body).Decode(out)
	}
	return resp.StatusCode
}

func TestResolvePath(t *testing.T) {
	root := makeTree(t)
	outside := filepath.Join(t.TempDir(), "o.md")
	os.WriteFile(outside, []byte("# x"), 0o644)
	os.Symlink(outside, filepath.Join(root, "link.md"))

	ok := []string{"a.md", "sub/b.markdown", "sub/deep/c.md", "sub/../a.md", "con espacios ñ.md"}
	for _, rel := range ok {
		if _, err := ResolvePath(root, rel); err != nil {
			t.Errorf("%q debería ser válido: %v", rel, err)
		}
	}
	bad := []string{"", "/etc/passwd", "../x.md", "sub/../../x.md", "notes.txt", "link.md", "nope.md", "sub", "a.md\n"}
	for _, rel := range bad {
		if _, err := ResolvePath(root, rel); err == nil {
			t.Errorf("%q debería rechazarse", rel)
		}
	}
}

func TestReadTitle(t *testing.T) {
	root := makeTree(t)
	cases := map[string]string{"enlace.md": "Ver C-Slides ya", "a.md": "Título A", "sub/b.markdown": "Bee", "sub/deep/c.md": ""}
	for rel, want := range cases {
		if got := readTitle(filepath.Join(root, rel)); got != want {
			t.Errorf("%s: %q, quería %q", rel, got, want)
		}
	}
}

func TestPairing(t *testing.T) {
	e := newEnv(t)
	e.token = ""
	if code := e.do(t, "GET", "/api/status", nil, nil); code != 401 {
		t.Fatalf("sin token: %d", code)
	}
	e.token = "inventado"
	if code := e.do(t, "GET", "/api/status", nil, nil); code != 401 {
		t.Fatalf("token falso: %d", code)
	}
	e.token = ""
	// El PIN rota tras emparejar: uno viejo no sirve
	for i := 0; i < maxPairFails; i++ {
		if code := e.do(t, "POST", "/api/pair", map[string]string{"pin": "x"}, nil); code != 403 {
			t.Fatalf("PIN malo: %d", code)
		}
	}
	// Bloqueado incluso con el PIN correcto
	if code := e.do(t, "POST", "/api/pair", map[string]string{"pin": e.srv.Pin()}, nil); code != 429 {
		t.Fatalf("tras %d fallos: %d", maxPairFails, code)
	}
}

func TestCommands(t *testing.T) {
	e := newEnv(t)
	var st AppStatus
	if code := e.do(t, "POST", "/api/command", map[string]string{"action": "next"}, &st); code != 200 {
		t.Fatalf("next: %d", code)
	}
	if st.Slide != 1 || st.Step != 1 || st.Steps != 2 || st.Rev != 7 || st.File != "a.md" || st.Root != filepath.Base(e.root) {
		t.Fatalf("estado: %+v", st)
	}
	if len(st.Tabs) != 1 || st.Tabs[0] != "a.md" {
		t.Fatalf("las pestañas fuera de la raíz no deben verse: %v", st.Tabs)
	}
	e.do(t, "POST", "/api/command", map[string]any{"action": "goto", "slide": 3}, &st)
	if e.fake.lastCmd() != "goto 3" || st.Slide != 3 {
		t.Fatalf("goto: %s %+v", e.fake.lastCmd(), st)
	}
	for _, body := range []any{
		map[string]string{"action": "rm"},
		map[string]any{"action": "goto"},
		map[string]any{"action": "goto", "slide": -1},
		map[string]any{"action": "next", "extra": 1},
	} {
		if code := e.do(t, "POST", "/api/command", body, nil); code != 400 {
			t.Errorf("%v: %d", body, code)
		}
	}
}

func TestPreview(t *testing.T) {
	e := newEnv(t)
	get := func(query, token string) (*http.Response, string) {
		req, _ := http.NewRequest("GET", e.http.URL+"/api/preview?"+query, nil)
		req.Header.Set("Authorization", "Bearer "+token)
		resp, err := http.DefaultClient.Do(req)
		if err != nil {
			t.Fatal(err)
		}
		defer resp.Body.Close()
		b, _ := io.ReadAll(resp.Body)
		return resp, string(b)
	}
	resp, body := get("slide=2&width=480", e.token)
	if resp.StatusCode != 200 || body != "\xff\xd8jpg" ||
		resp.Header.Get("Content-Type") != "image/jpeg" || resp.Header.Get("X-Slides-Rev") != "7" {
		t.Fatalf("preview: %d %v %q", resp.StatusCode, resp.Header, body)
	}
	if e.fake.lastCmd() != "preview 2 480" {
		t.Fatalf("comando: %s", e.fake.lastCmd())
	}
	if resp, _ := get("slide=2&width=480&step=1", e.token); resp.StatusCode != 200 || e.fake.lastCmd() != "preview 2 480 1" {
		t.Errorf("con parte: %d %s", resp.StatusCode, e.fake.lastCmd())
	}
	if resp, _ := get("slide=2&width=480", "inventado"); resp.StatusCode != 401 {
		t.Errorf("sin emparejar: %d", resp.StatusCode)
	}
	if resp, _ := get("slide=99&width=480", e.token); resp.StatusCode != 404 {
		t.Errorf("fuera de rango: %d", resp.StatusCode)
	}
	for _, q := range []string{"", "slide=1", "slide=-1&width=100", "slide=1&width=0", "slide=1&width=5000", "slide=1&width=100&step=", "slide=1&width=100&step=-1", "slide=1%0Aopen&width=9"} {
		if resp, _ := get(q, e.token); resp.StatusCode != 400 {
			t.Errorf("%q: %d", q, resp.StatusCode)
		}
	}
	e.fake.ln.Close()
	if resp, _ := get("slide=0&width=480", e.token); resp.StatusCode != 503 {
		t.Errorf("sin slides: %d", resp.StatusCode)
	}
}

func TestPresentationsAndOpen(t *testing.T) {
	e := newEnv(t)
	var list struct {
		Root  string
		Items []Presentation
	}
	if code := e.do(t, "GET", "/api/presentations", nil, &list); code != 200 {
		t.Fatalf("list: %d", code)
	}
	var paths []string
	for _, it := range list.Items {
		paths = append(paths, it.Path)
	}
	want := "a.md,con espacios ñ.md,enlace.md,sub/b.markdown,sub/deep/c.md"
	if strings.Join(paths, ",") != want {
		t.Fatalf("lista: %v", paths)
	}

	var st AppStatus
	if code := e.do(t, "POST", "/api/open", map[string]string{"path": "sub/b.markdown"}, &st); code != 200 {
		t.Fatalf("open: %d", code)
	}
	if e.fake.lastCmd() != "open "+filepath.Join(e.root, "sub/b.markdown") || st.File != "sub/b.markdown" {
		t.Fatalf("open: %s %+v", e.fake.lastCmd(), st)
	}
	for _, p := range []string{"../x.md", "/etc/passwd", "notes.txt", "nope.md"} {
		if code := e.do(t, "POST", "/api/open", map[string]string{"path": p}, nil); code != 400 {
			t.Errorf("open %q: %d", p, code)
		}
	}

	var recent struct{ Items []RecentItem }
	e.do(t, "GET", "/api/recent", nil, &recent)
	if len(recent.Items) != 1 || recent.Items[0].Path != "sub/b.markdown" {
		t.Fatalf("recientes: %+v", recent.Items)
	}
}

func TestSlidesNotRunning(t *testing.T) {
	e := newEnv(t)
	e.fake.ln.Close()
	var out struct {
		Error  string
		Status AppStatus
	}
	if code := e.do(t, "POST", "/api/command", map[string]string{"action": "next"}, &out); code != 503 {
		t.Fatalf("sin slides: %d", code)
	}
	if out.Status.Running {
		t.Fatal("running debería ser false")
	}
}

func TestEvents(t *testing.T) {
	e := newEnv(t)
	req, _ := http.NewRequest("GET", e.http.URL+"/api/events", nil)
	req.Header.Set("Authorization", "Bearer "+e.token)
	resp, err := http.DefaultClient.Do(req)
	if err != nil {
		t.Fatal(err)
	}
	defer resp.Body.Close()
	rd := bufio.NewReader(resp.Body)
	next := func() AppStatus {
		deadline := time.After(3 * time.Second)
		for {
			lineCh := make(chan string, 1)
			go func() { l, _ := rd.ReadString('\n'); lineCh <- l }()
			select {
			case <-deadline:
				t.Fatal("sin evento")
			case l := <-lineCh:
				if data, ok := strings.CutPrefix(l, "data: "); ok {
					var st AppStatus
					json.Unmarshal([]byte(data), &st)
					return st
				}
			}
		}
	}
	if st := next(); st.Slide != 0 {
		t.Fatalf("inicial: %+v", st)
	}
	// Cambio hecho "desde el teclado": lo detecta el sondeo
	e.fake.handle("goto 2")
	if st := next(); st.Slide != 2 {
		t.Fatalf("tras cambio: %+v", st)
	}
}

func TestUnpair(t *testing.T) {
	e := newEnv(t)
	if code := e.do(t, "POST", "/api/unpair", nil, nil); code != 200 {
		t.Fatalf("unpair: %d", code)
	}
	if code := e.do(t, "GET", "/api/status", nil, nil); code != 401 {
		t.Fatalf("tras unpair: %d", code)
	}
}
