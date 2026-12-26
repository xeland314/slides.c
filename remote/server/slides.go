package main

import (
	"bufio"
	"encoding/json"
	"errors"
	"fmt"
	"net"
	"os"
	"strings"
	"time"
)

// Status es la respuesta de slides.c a cualquier comando (ver src/ui/remote.h).
type Status struct {
	OK    bool     `json:"ok"`
	Error string   `json:"error,omitempty"`
	Root  string   `json:"root"`
	Mode  string   `json:"mode"`
	Tabs  []string `json:"tabs"`
	File  *string  `json:"file"`
	Name  string   `json:"name"`
	Slide int      `json:"slide"`
	Count int      `json:"count"`
	Step  int      `json:"step"`  // <!-- pause --> ya pasadas en la diapositiva actual
	Steps int      `json:"steps"` // y en total
	Rev   int      `json:"rev"`   // cambia con el aspecto de la presentación (0 = slides antiguo)
	Title string   `json:"title"`
	Notes string   `json:"notes"`
}

// ErrNotRunning: no hay ningún slides escuchando en el socket.
var ErrNotRunning = errors.New("slides no está en ejecución con --remote")

// SlidesClient habla con slides.c por su socket Unix: una línea por conexión.
type SlidesClient struct {
	SocketPath string
	Timeout    time.Duration
}

func DefaultSocketPath() string {
	if rt := os.Getenv("XDG_RUNTIME_DIR"); rt != "" {
		return rt + "/c-slides.sock"
	}
	return fmt.Sprintf("/tmp/c-slides-%d.sock", os.Getuid())
}

// roundTrip envía una línea y devuelve la línea JSON de respuesta.
func (c *SlidesClient) roundTrip(cmd string) ([]byte, error) {
	if strings.ContainsAny(cmd, "\r\n") {
		return nil, errors.New("comando inválido")
	}
	timeout := c.Timeout
	if timeout == 0 {
		timeout = 2 * time.Second
	}
	conn, err := net.DialTimeout("unix", c.SocketPath, timeout)
	if err != nil {
		return nil, ErrNotRunning
	}
	defer conn.Close()
	_ = conn.SetDeadline(time.Now().Add(timeout))
	if _, err := conn.Write([]byte(cmd + "\n")); err != nil {
		return nil, fmt.Errorf("enviando a slides: %w", err)
	}
	line, err := bufio.NewReaderSize(conn, 64*1024).ReadBytes('\n')
	if err != nil && len(line) == 0 {
		return nil, fmt.Errorf("leyendo de slides: %w", err)
	}
	return line, nil
}

// Send envía un comando (status, next, prev, first, last, goto N, open RUTA).
// Si slides.c rechaza el comando devuelve el estado junto con un error.
func (c *SlidesClient) Send(cmd string) (*Status, error) {
	line, err := c.roundTrip(cmd)
	if err != nil {
		return nil, err
	}
	var st Status
	if err := json.Unmarshal(line, &st); err != nil {
		return nil, fmt.Errorf("respuesta inválida de slides: %w", err)
	}
	if !st.OK {
		return &st, errors.New(st.Error)
	}
	return &st, nil
}

// Preview es la miniatura JPG de una diapositiva de la presentación activa.
type Preview struct {
	OK    bool   `json:"ok"`
	Error string `json:"error"`
	Rev   int    `json:"rev"`
	JPG   []byte `json:"jpg"` // base64 en el JSON
}

// ErrPreview: slides.c está en marcha pero no pudo dar la miniatura.
var ErrPreview = errors.New("miniatura no disponible")

// Preview pide la miniatura completa o, con step >= 0, tras esas pausas.
func (c *SlidesClient) Preview(slide, width, step int) (*Preview, error) {
	cmd := fmt.Sprintf("preview %d %d", slide, width)
	if step >= 0 {
		cmd += fmt.Sprintf(" %d", step)
	}
	line, err := c.roundTrip(cmd)
	if err != nil {
		return nil, err
	}
	var p Preview
	if err := json.Unmarshal(line, &p); err != nil {
		return nil, fmt.Errorf("respuesta inválida de slides: %w", err)
	}
	if !p.OK || len(p.JPG) == 0 {
		return nil, fmt.Errorf("%w: %s", ErrPreview, p.Error)
	}
	return &p, nil
}
