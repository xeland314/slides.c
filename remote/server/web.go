package main

import (
	"embed"
	"io/fs"
	"mime"
	"net/http"
)

// La página de control: el presentador desde el navegador de otra computadora.
//
//go:embed web
var webFiles embed.FS

// Todo sale de este servidor: ni scripts en línea ni nada de fuera. Las
// miniaturas se piden con el token y se muestran como blob:.
const webCSP = "default-src 'none'; script-src 'self'; style-src 'self'; img-src 'self' blob:; " +
	"connect-src 'self'; base-uri 'none'; form-action 'none'; frame-ancestors 'none'"

// En Windows los tipos salen del registro, donde otro programa puede haber dejado
// .js como text/plain: con nosniff el navegador no ejecutaría la página.
func init() {
	for ext, typ := range map[string]string{
		".html": "text/html; charset=utf-8",
		".css":  "text/css; charset=utf-8",
		".js":   "text/javascript; charset=utf-8",
		".png":  "image/png",
	} {
		if err := mime.AddExtensionType(ext, typ); err != nil {
			panic(err)
		}
	}
}

// webHandler sirve la página. No pide token: no contiene datos, y sin
// emparejar solo muestra el formulario del PIN.
func webHandler() http.Handler {
	sub, err := fs.Sub(webFiles, "web")
	if err != nil {
		panic(err) // la carpeta va incrustada en el ejecutable
	}
	files := http.FileServerFS(sub)
	return http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		h := w.Header()
		h.Set("Content-Security-Policy", webCSP)
		h.Set("X-Content-Type-Options", "nosniff")
		h.Set("Referrer-Policy", "no-referrer")
		h.Set("Cache-Control", "no-cache")
		files.ServeHTTP(w, r)
	})
}
