package main

import (
	"bytes"
	"context"
	"crypto/rand"
	"crypto/subtle"
	"encoding/json"
	"errors"
	"fmt"
	"log"
	"math/big"
	"net/http"
	"path/filepath"
	"strconv"
	"strings"
	"sync"
	"time"
)

const (
	maxBody       = 16 * 1024
	maxPairFails  = 5
	pairLockout   = 60 * time.Second
	pollInterval  = 400 * time.Millisecond
	sseKeepalive  = 15 * time.Second
	deviceNameMax = 64
	recentLimit   = 10
	pinDigits     = 6

	maxPreviewWidth = 1280 // REMOTE_PREVIEW_MAX en src/ui/remote.h
)

type ctxKey int

const deviceKey ctxKey = 0

// Server es el puente HTTP entre la app móvil y slides.c.
type Server struct {
	slides  *SlidesClient
	store   *Store
	index   *Indexer
	hub     *Hub
	version string

	pinMu     sync.Mutex
	pin       string
	fails     int
	lockUntil time.Time
	onPin     func(pin string) // avisa del PIN nuevo (lo imprime main)
}

func NewServer(sc *SlidesClient, st *Store, version string, onPin func(string)) *Server {
	s := &Server{slides: sc, store: st, index: NewIndexer(st), version: version}
	s.hub = NewHub(sc)
	s.rotatePin() // el primer PIN lo imprime main junto a la URL
	s.onPin = onPin
	return s
}

func (s *Server) Pin() string {
	s.pinMu.Lock()
	defer s.pinMu.Unlock()
	return s.pin
}

func (s *Server) rotatePin() {
	max := big.NewInt(1)
	for i := 0; i < pinDigits; i++ {
		max.Mul(max, big.NewInt(10))
	}
	n, err := rand.Int(rand.Reader, max)
	if err != nil {
		panic(err)
	}
	s.pinMu.Lock()
	s.pin = fmt.Sprintf("%0*d", pinDigits, n.Int64())
	s.pinMu.Unlock()
	if s.onPin != nil {
		s.onPin(s.pin)
	}
}

func (s *Server) Routes() http.Handler {
	mux := http.NewServeMux()
	mux.HandleFunc("GET /api/info", s.handleInfo)
	mux.HandleFunc("POST /api/pair", s.handlePair)
	mux.Handle("POST /api/unpair", s.auth(s.handleUnpair))
	mux.Handle("GET /api/status", s.auth(s.handleStatus))
	mux.Handle("GET /api/events", s.auth(s.handleEvents))
	mux.Handle("GET /api/preview", s.auth(s.handlePreview))
	mux.Handle("POST /api/command", s.auth(s.handleCommand))
	mux.Handle("GET /api/presentations", s.auth(s.handlePresentations))
	mux.Handle("POST /api/open", s.auth(s.handleOpen))
	mux.Handle("GET /api/recent", s.auth(s.handleRecent))
	mux.Handle("GET /", webHandler())
	return logRequests(mux)
}

// ── Utilidades ───────────────────────────────────────────────────────────────

func writeJSON(w http.ResponseWriter, code int, v any) {
	w.Header().Set("Content-Type", "application/json; charset=utf-8")
	w.Header().Set("Cache-Control", "no-store")
	w.WriteHeader(code)
	_ = json.NewEncoder(w).Encode(v)
}

func writeErr(w http.ResponseWriter, code int, msg string) {
	writeJSON(w, code, map[string]string{"error": msg})
}

func readJSON(w http.ResponseWriter, r *http.Request, v any) bool {
	r.Body = http.MaxBytesReader(w, r.Body, maxBody)
	dec := json.NewDecoder(r.Body)
	dec.DisallowUnknownFields()
	if err := dec.Decode(v); err != nil {
		writeErr(w, http.StatusBadRequest, "JSON inválido")
		return false
	}
	return true
}

func logRequests(h http.Handler) http.Handler {
	return http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		start := time.Now()
		h.ServeHTTP(w, r)
		switch r.URL.Path {
		case "/api/events", "/api/status", "/api/preview": // demasiado frecuentes
		case "/app.js", "/style.css", "/logo.png":
		default:
			log.Printf("%s %s %s (%s)", r.RemoteAddr, r.Method, r.URL.Path, time.Since(start).Round(time.Millisecond))
		}
	})
}

func (s *Server) auth(next http.HandlerFunc) http.Handler {
	return http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		tok, ok := strings.CutPrefix(r.Header.Get("Authorization"), "Bearer ")
		if !ok || tok == "" {
			writeErr(w, http.StatusUnauthorized, "falta el token: empareja el dispositivo")
			return
		}
		d, err := s.store.DeviceByToken(tok)
		if err != nil {
			writeErr(w, http.StatusUnauthorized, "dispositivo no emparejado")
			return
		}
		next(w, r.WithContext(context.WithValue(r.Context(), deviceKey, d)))
	})
}

func deviceFrom(r *http.Request) *Device {
	d, _ := r.Context().Value(deviceKey).(*Device)
	return d
}

// ── Estado para la app ───────────────────────────────────────────────────────

// AppStatus es el estado que ve el móvil: rutas relativas a la carpeta abierta.
type AppStatus struct {
	Running bool     `json:"running"`
	Root    string   `json:"root"` // nombre de la carpeta abierta
	Mode    string   `json:"mode"`
	File    string   `json:"file"` // relativa a la raíz ("" si ninguna)
	Name    string   `json:"name"`
	Slide   int      `json:"slide"`
	Count   int      `json:"count"`
	Step    int      `json:"step"`  // pausas ya pasadas en la diapositiva
	Steps   int      `json:"steps"` // pausas en total (0 = se muestra de una vez)
	Rev     int      `json:"rev"`   // cambia con el aspecto: invalida las miniaturas
	Title   string   `json:"title"`
	Notes   string   `json:"notes"`
	Tabs    []string `json:"tabs"` // relativas (las de fuera de la raíz se omiten)
}

func toAppStatus(st *Status) AppStatus {
	if st == nil {
		return AppStatus{Running: false, Tabs: []string{}}
	}
	a := AppStatus{
		Running: true, Root: filepath.Base(st.Root), Mode: st.Mode,
		Slide: st.Slide, Count: st.Count, Step: st.Step, Steps: st.Steps, Rev: st.Rev, Title: st.Title, Notes: st.Notes, Tabs: []string{},
	}
	if st.File != nil {
		a.File = RelPath(st.Root, *st.File)
		a.Name = st.Name
	}
	for _, t := range st.Tabs {
		if rel := RelPath(st.Root, t); rel != "" {
			a.Tabs = append(a.Tabs, rel)
		}
	}
	return a
}

// ── Handlers ─────────────────────────────────────────────────────────────────

func (s *Server) handleInfo(w http.ResponseWriter, r *http.Request) {
	_, err := s.slides.Send("status")
	writeJSON(w, http.StatusOK, map[string]any{
		"app": "c-slides-remote", "version": s.version, "slides_running": err == nil,
	})
}

func (s *Server) handlePair(w http.ResponseWriter, r *http.Request) {
	var req struct {
		Pin    string `json:"pin"`
		Device string `json:"device"`
	}
	if !readJSON(w, r, &req) {
		return
	}
	name := strings.TrimSpace(req.Device)
	if name == "" {
		name = "móvil"
	}
	if len([]rune(name)) > deviceNameMax {
		name = string([]rune(name)[:deviceNameMax])
	}

	s.pinMu.Lock()
	if time.Now().Before(s.lockUntil) {
		wait := time.Until(s.lockUntil).Round(time.Second)
		s.pinMu.Unlock()
		writeErr(w, http.StatusTooManyRequests, fmt.Sprintf("demasiados intentos; espera %s", wait))
		return
	}
	good := subtle.ConstantTimeCompare([]byte(strings.TrimSpace(req.Pin)), []byte(s.pin)) == 1
	if !good {
		s.fails++
		if s.fails >= maxPairFails {
			s.fails = 0
			s.lockUntil = time.Now().Add(pairLockout)
		}
		s.pinMu.Unlock()
		log.Printf("emparejamiento fallido desde %s", r.RemoteAddr)
		writeErr(w, http.StatusForbidden, "PIN incorrecto")
		return
	}
	s.fails = 0
	s.pinMu.Unlock()

	tok, dev, err := s.store.AddDevice(name)
	if err != nil {
		writeErr(w, http.StatusInternalServerError, "no se pudo registrar el dispositivo")
		return
	}
	log.Printf("dispositivo emparejado: %q (id %d) desde %s", dev.Name, dev.ID, r.RemoteAddr)
	s.rotatePin() // un PIN sirve para un solo emparejamiento
	writeJSON(w, http.StatusOK, map[string]any{"token": tok, "device": dev})
}

func (s *Server) handleUnpair(w http.ResponseWriter, r *http.Request) {
	d := deviceFrom(r)
	if err := s.store.RemoveDevice(d.ID); err != nil {
		writeErr(w, http.StatusInternalServerError, err.Error())
		return
	}
	log.Printf("dispositivo desemparejado: %q (id %d)", d.Name, d.ID)
	writeJSON(w, http.StatusOK, map[string]bool{"ok": true})
}

// slidesResult responde con el estado tras un comando, o con su error.
func (s *Server) slidesResult(w http.ResponseWriter, st *Status, err error) {
	if errors.Is(err, ErrNotRunning) {
		writeJSON(w, http.StatusServiceUnavailable, map[string]any{"error": err.Error(), "status": toAppStatus(nil)})
		return
	}
	if err != nil && st == nil {
		writeErr(w, http.StatusBadGateway, err.Error())
		return
	}
	app := toAppStatus(st)
	s.hub.Publish(app)
	if err != nil {
		writeJSON(w, http.StatusUnprocessableEntity, map[string]any{"error": err.Error(), "status": app})
		return
	}
	writeJSON(w, http.StatusOK, app)
}

func (s *Server) handleStatus(w http.ResponseWriter, r *http.Request) {
	st, err := s.slides.Send("status")
	s.slidesResult(w, st, err)
}

func (s *Server) handleCommand(w http.ResponseWriter, r *http.Request) {
	var req struct {
		Action string `json:"action"`
		Slide  *int   `json:"slide,omitempty"`
	}
	if !readJSON(w, r, &req) {
		return
	}
	var cmd string
	switch req.Action {
	case "next", "prev", "first", "last":
		cmd = req.Action
	case "goto":
		if req.Slide == nil || *req.Slide < 0 {
			writeErr(w, http.StatusBadRequest, "goto necesita 'slide' >= 0")
			return
		}
		cmd = fmt.Sprintf("goto %d", *req.Slide)
	default:
		writeErr(w, http.StatusBadRequest, "acción desconocida: usa next, prev, first, last o goto")
		return
	}
	st, err := s.slides.Send(cmd)
	s.slidesResult(w, st, err)
}

// handlePreview: miniatura JPG de una diapositiva de la presentación en pantalla.
// No admite rutas: solo se ve lo que ya está abierto en slides.
func (s *Server) handlePreview(w http.ResponseWriter, r *http.Request) {
	q := r.URL.Query()
	slide, err1 := strconv.Atoi(q.Get("slide"))
	width, err2 := strconv.Atoi(q.Get("width"))
	if err1 != nil || err2 != nil || slide < 0 || slide > 1000000 || width <= 0 || width > maxPreviewWidth {
		writeErr(w, http.StatusBadRequest, "preview necesita 'slide' >= 0 y 'width' de 1 a 1280")
		return
	}
	step := -1 // completa
	if q.Has("step") {
		var err error
		if step, err = strconv.Atoi(q.Get("step")); err != nil || step < 0 || step > 1000 {
			writeErr(w, http.StatusBadRequest, "'step' debe ser un número >= 0")
			return
		}
	}
	p, err := s.slides.Preview(slide, width, step)
	switch {
	case errors.Is(err, ErrNotRunning):
		writeErr(w, http.StatusServiceUnavailable, err.Error())
	case errors.Is(err, ErrPreview):
		writeErr(w, http.StatusNotFound, err.Error())
	case err != nil:
		writeErr(w, http.StatusBadGateway, err.Error())
	default:
		w.Header().Set("Content-Type", "image/jpeg")
		w.Header().Set("Cache-Control", "no-store")
		w.Header().Set("X-Slides-Rev", strconv.Itoa(p.Rev))
		_, _ = w.Write(p.JPG)
	}
}

// root pide a slides.c la carpeta abierta: es la única fuente de verdad.
func (s *Server) root(w http.ResponseWriter) (*Status, bool) {
	st, err := s.slides.Send("status")
	if err != nil {
		s.slidesResult(w, st, err)
		return nil, false
	}
	return st, true
}

func (s *Server) handlePresentations(w http.ResponseWriter, r *http.Request) {
	st, ok := s.root(w)
	if !ok {
		return
	}
	items, err := s.index.List(st.Root, r.URL.Query().Get("refresh") == "1")
	if err != nil {
		writeErr(w, http.StatusInternalServerError, "no se pudo leer la carpeta: "+err.Error())
		return
	}
	writeJSON(w, http.StatusOK, map[string]any{
		"root": filepath.Base(st.Root), "items": items, "status": toAppStatus(st),
	})
}

func (s *Server) handleOpen(w http.ResponseWriter, r *http.Request) {
	var req struct {
		Path string `json:"path"`
	}
	if !readJSON(w, r, &req) {
		return
	}
	st, ok := s.root(w)
	if !ok {
		return
	}
	abs, err := ResolvePath(st.Root, req.Path)
	if err != nil {
		writeErr(w, http.StatusBadRequest, err.Error())
		return
	}
	st2, err := s.slides.Send("open " + abs)
	if err == nil {
		rel := RelPath(st.Root, abs)
		if herr := s.store.AddHistory(st.Root, rel, deviceFrom(r).ID); herr != nil {
			log.Printf("historial: %v", herr)
		}
	}
	s.slidesResult(w, st2, err)
}

func (s *Server) handleRecent(w http.ResponseWriter, r *http.Request) {
	st, ok := s.root(w)
	if !ok {
		return
	}
	items, err := s.store.Recent(st.Root, recentLimit)
	if err != nil {
		writeErr(w, http.StatusInternalServerError, err.Error())
		return
	}
	writeJSON(w, http.StatusOK, map[string]any{"items": items})
}

// handleEvents: Server-Sent Events con el estado cada vez que cambia (también
// cuando se navega desde el teclado del ordenador).
func (s *Server) handleEvents(w http.ResponseWriter, r *http.Request) {
	fl, ok := w.(http.Flusher)
	if !ok {
		writeErr(w, http.StatusInternalServerError, "streaming no soportado")
		return
	}
	w.Header().Set("Content-Type", "text/event-stream")
	w.Header().Set("Cache-Control", "no-store")
	w.Header().Set("X-Accel-Buffering", "no")

	ch, cancel := s.hub.Subscribe()
	defer cancel()

	send := func(st AppStatus) bool {
		b, _ := json.Marshal(st)
		if _, err := fmt.Fprintf(w, "event: status\ndata: %s\n\n", b); err != nil {
			return false
		}
		fl.Flush()
		return true
	}
	st, _ := s.slides.Send("status")
	if !send(toAppStatus(st)) {
		return
	}
	ka := time.NewTicker(sseKeepalive)
	defer ka.Stop()
	for {
		select {
		case <-r.Context().Done():
			return
		case st := <-ch:
			if !send(st) {
				return
			}
		case <-ka.C:
			if _, err := fmt.Fprint(w, ": ping\n\n"); err != nil {
				return
			}
			fl.Flush()
		}
	}
}

// ── Hub: un único sondeo a slides.c compartido por todos los suscriptores ────

type Hub struct {
	slides *SlidesClient
	mu     sync.Mutex
	subs   map[chan AppStatus]struct{}
	last   []byte
	stop   chan struct{}
}

func NewHub(sc *SlidesClient) *Hub {
	return &Hub{slides: sc, subs: map[chan AppStatus]struct{}{}}
}

func (h *Hub) Subscribe() (chan AppStatus, func()) {
	ch := make(chan AppStatus, 4)
	h.mu.Lock()
	h.subs[ch] = struct{}{}
	if h.stop == nil {
		h.stop = make(chan struct{})
		go h.poll(h.stop)
	}
	h.mu.Unlock()
	return ch, func() {
		h.mu.Lock()
		delete(h.subs, ch)
		if len(h.subs) == 0 && h.stop != nil {
			close(h.stop)
			h.stop = nil
			h.last = nil
		}
		h.mu.Unlock()
	}
}

// Publish reparte st si es distinto del último enviado.
func (h *Hub) Publish(st AppStatus) {
	b, _ := json.Marshal(st)
	h.mu.Lock()
	defer h.mu.Unlock()
	if bytes.Equal(b, h.last) {
		return
	}
	h.last = b
	for ch := range h.subs {
		select {
		case ch <- st:
		default: // suscriptor lento: se salta este estado, recibirá el siguiente
		}
	}
}

func (h *Hub) poll(stop chan struct{}) {
	t := time.NewTicker(pollInterval)
	defer t.Stop()
	for {
		select {
		case <-stop:
			return
		case <-t.C:
			st, err := h.slides.Send("status")
			if err != nil && st == nil {
				h.Publish(toAppStatus(nil))
			} else {
				h.Publish(toAppStatus(st))
			}
		}
	}
}
