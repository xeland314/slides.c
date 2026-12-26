package main

import (
	"io"
	"net/http"
	"net/http/httptest"
	"path/filepath"
	"strings"
	"testing"
)

func TestWebPage(t *testing.T) {
	st, err := OpenStore(filepath.Join(t.TempDir(), "t.db"))
	if err != nil {
		t.Fatal(err)
	}
	defer st.Close()
	s := NewServer(&SlidesClient{SocketPath: "/no/existe"}, st, "test", nil)
	srv := httptest.NewServer(s.Routes())
	defer srv.Close()

	get := func(path string) (*http.Response, string) {
		t.Helper()
		r, err := http.Get(srv.URL + path)
		if err != nil {
			t.Fatal(err)
		}
		defer r.Body.Close()
		b, _ := io.ReadAll(r.Body)
		return r, string(b)
	}
	for path, kind := range map[string]string{
		"/": "text/html", "/app.js": "text/javascript", "/style.css": "text/css", "/logo.png": "image/png",
	} {
		r, body := get(path)
		if r.StatusCode != 200 || !strings.HasPrefix(r.Header.Get("Content-Type"), kind) || body == "" {
			t.Errorf("%s: %d %q", path, r.StatusCode, r.Header.Get("Content-Type"))
		}
		if r.Header.Get("Content-Security-Policy") != webCSP {
			t.Errorf("%s sin CSP", path)
		}
		if strings.Contains(body, s.Pin()) {
			t.Errorf("%s contiene el PIN", path)
		}
	}
	// La CSP prohíbe lo que va en línea: no funcionaría
	if _, body := get("/"); strings.Contains(body, "<style") || strings.Contains(body, " style=") || strings.Contains(body, " onclick=") {
		t.Error("index.html lleva estilos o código en línea")
	}
	if r, _ := get("/main.go"); r.StatusCode != 404 {
		t.Errorf("/main.go: %d", r.StatusCode)
	}
	// La API sigue pidiendo token y no cae en la página
	if r, _ := get("/api/status"); r.StatusCode != 401 {
		t.Errorf("/api/status sin token: %d", r.StatusCode)
	}
	if r, _ := get("/api/nada"); r.StatusCode != 404 {
		t.Errorf("/api/nada: %d", r.StatusCode)
	}
}
