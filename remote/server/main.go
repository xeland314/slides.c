// slides-remote: puente entre la app móvil y slides.c (--remote).
//
//	slides --remote presentacion.md      # en una terminal
//	slides-remote                        # en otra: imprime URL y PIN
//
// Subcomandos: devices (lista los emparejados), revoke ID|all.
package main

import (
	"context"
	"errors"
	"flag"
	"fmt"
	"log"
	"net"
	"net/http"
	"os"
	"os/signal"
	"path/filepath"
	"strconv"
	"syscall"
	"time"
)

const version = "0.2.0"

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

func main() {
	addr := flag.String("addr", ":8765", "dirección HTTP de escucha")
	discover := flag.String("discover", ":8766", "dirección UDP de descubrimiento (vacío = desactivado)")
	sock := flag.String("socket", DefaultSocketPath(), "socket de slides.c (--remote-socket)")
	dbPath := flag.String("db", defaultDBPath(), "base de datos SQLite")
	showVersion := flag.Bool("version", false, "muestra la versión")
	flag.Usage = func() {
		fmt.Fprintf(os.Stderr, "Uso: %s [opciones] [devices | revoke ID|all]\n\n", os.Args[0])
		flag.PrintDefaults()
	}
	flag.Parse()
	if *showVersion {
		fmt.Println("slides-remote", version)
		return
	}

	if err := os.MkdirAll(filepath.Dir(*dbPath), 0o700); err != nil {
		log.Fatal(err)
	}
	store, err := OpenStore(*dbPath)
	if err != nil {
		log.Fatalf("abriendo %s: %v", *dbPath, err)
	}
	defer store.Close()

	if flag.NArg() > 0 {
		os.Exit(runAdmin(store, flag.Args()))
	}

	_, portStr, err := net.SplitHostPort(*addr)
	if err != nil {
		log.Fatalf("-addr inválida: %v", err)
	}
	port, _ := strconv.Atoi(portStr)

	sc := &SlidesClient{SocketPath: *sock}
	srv := NewServer(sc, store, version, func(pin string) {
		fmt.Printf("\n  PIN de emparejamiento: \033[1m%s\033[0m\n\n", pin)
	})

	ln, err := net.Listen("tcp", *addr)
	if err != nil {
		log.Fatal(err)
	}
	fmt.Printf("C-Slides remote %s\n", version)
	fmt.Printf("  Socket de slides: %s", *sock)
	if _, err := sc.Send("status"); err != nil {
		fmt.Printf("  (aún no hay ningún slides --remote corriendo)")
	}
	fmt.Println()
	fmt.Printf("  Base de datos:    %s\n", *dbPath)
	fmt.Println("  Conecta la app, o abre en un navegador:")
	for _, ip := range lanAddrs() {
		fmt.Printf("    http://%s:%d\n", ip, port)
	}
	fmt.Printf("\n  PIN de emparejamiento: \033[1m%s\033[0m\n\n", srv.Pin())

	if *discover != "" {
		go serveDiscovery(*discover, port, version)
	}

	httpSrv := &http.Server{
		Handler:           srv.Routes(),
		ReadHeaderTimeout: 5 * time.Second,
		ReadTimeout:       10 * time.Second,
		IdleTimeout:       60 * time.Second,
		// Sin WriteTimeout: /api/events es un stream largo
	}
	ctx, stop := signal.NotifyContext(context.Background(), os.Interrupt, syscall.SIGTERM)
	defer stop()
	go func() {
		<-ctx.Done()
		shutdown, cancel := context.WithTimeout(context.Background(), 2*time.Second)
		defer cancel()
		_ = httpSrv.Shutdown(shutdown)
	}()
	if err := httpSrv.Serve(ln); err != nil && !errors.Is(err, http.ErrServerClosed) {
		log.Fatal(err)
	}
}

func runAdmin(store *Store, args []string) int {
	switch args[0] {
	case "devices":
		devs, err := store.Devices()
		if err != nil {
			fmt.Fprintln(os.Stderr, err)
			return 1
		}
		if len(devs) == 0 {
			fmt.Println("No hay dispositivos emparejados.")
		}
		for _, d := range devs {
			fmt.Printf("%4d  %-24s  emparejado %s  visto %s\n", d.ID, d.Name,
				time.Unix(d.Created, 0).Format("2006-01-02 15:04"),
				time.Unix(d.LastSeen, 0).Format("2006-01-02 15:04"))
		}
		return 0
	case "revoke":
		if len(args) < 2 {
			fmt.Fprintln(os.Stderr, "uso: revoke ID|all")
			return 2
		}
		if args[1] == "all" {
			n, err := store.RemoveAllDevices()
			if err != nil {
				fmt.Fprintln(os.Stderr, err)
				return 1
			}
			fmt.Printf("%d dispositivo(s) revocados.\n", n)
			return 0
		}
		id, err := strconv.ParseInt(args[1], 10, 64)
		if err != nil {
			fmt.Fprintln(os.Stderr, "ID inválido")
			return 2
		}
		if err := store.RemoveDevice(id); err != nil {
			fmt.Fprintln(os.Stderr, err)
			return 1
		}
		fmt.Println("Revocado.")
		return 0
	}
	fmt.Fprintf(os.Stderr, "subcomando desconocido: %s\n", args[0])
	return 2
}
