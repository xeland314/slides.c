package main

import (
	"encoding/json"
	"log"
	"net"
	"os"
	"strings"
)

// Descubrimiento en la red local: la app envía "C-SLIDES-DISCOVER" por broadcast
// UDP y cada servidor contesta con su nombre y puerto HTTP.
const discoverMagic = "C-SLIDES-DISCOVER"

func serveDiscovery(udpAddr string, httpPort int, version string) {
	pc, err := net.ListenPacket("udp4", udpAddr)
	if err != nil {
		log.Printf("descubrimiento desactivado: %v", err)
		return
	}
	host, _ := os.Hostname()
	reply, _ := json.Marshal(map[string]any{
		"app": "c-slides-remote", "name": host, "port": httpPort, "version": version,
	})
	buf := make([]byte, 256)
	for {
		n, from, err := pc.ReadFrom(buf)
		if err != nil {
			log.Printf("descubrimiento: %v", err)
			return
		}
		if strings.TrimSpace(string(buf[:n])) == discoverMagic {
			_, _ = pc.WriteTo(reply, from)
		}
	}
}

// lanAddrs: IPv4 privadas de las interfaces activas, para mostrar la URL.
func lanAddrs() []string {
	var out []string
	ifaces, _ := net.Interfaces()
	for _, ifc := range ifaces {
		if ifc.Flags&net.FlagUp == 0 || ifc.Flags&net.FlagLoopback != 0 {
			continue
		}
		addrs, _ := ifc.Addrs()
		for _, a := range addrs {
			if ipn, ok := a.(*net.IPNet); ok {
				if ip4 := ipn.IP.To4(); ip4 != nil && ip4.IsPrivate() {
					out = append(out, ip4.String())
				}
			}
		}
	}
	return out
}
