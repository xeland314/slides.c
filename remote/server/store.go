package main

import (
	"crypto/rand"
	"crypto/sha256"
	"database/sql"
	"encoding/hex"
	"errors"
	"time"

	_ "modernc.org/sqlite"
)

// Store guarda en SQLite los dispositivos emparejados, el índice de
// presentaciones de la carpeta abierta y el historial de aperturas.
type Store struct {
	db *sql.DB
}

const schema = `
CREATE TABLE IF NOT EXISTS devices (
	id         INTEGER PRIMARY KEY AUTOINCREMENT,
	name       TEXT    NOT NULL,
	token_hash TEXT    NOT NULL UNIQUE,
	created_at INTEGER NOT NULL,
	last_seen  INTEGER NOT NULL
);
CREATE TABLE IF NOT EXISTS presentations (
	root       TEXT    NOT NULL,
	rel        TEXT    NOT NULL,
	title      TEXT    NOT NULL DEFAULT '',
	size       INTEGER NOT NULL,
	mtime      INTEGER NOT NULL,
	scanned_at INTEGER NOT NULL,
	PRIMARY KEY (root, rel)
);
CREATE TABLE IF NOT EXISTS history (
	id        INTEGER PRIMARY KEY AUTOINCREMENT,
	root      TEXT    NOT NULL,
	rel       TEXT    NOT NULL,
	device_id INTEGER REFERENCES devices(id) ON DELETE SET NULL,
	opened_at INTEGER NOT NULL
);
CREATE INDEX IF NOT EXISTS history_root ON history(root, opened_at DESC);
`

func OpenStore(path string) (*Store, error) {
	db, err := sql.Open("sqlite", "file:"+path+"?_pragma=foreign_keys(1)&_pragma=journal_mode(WAL)&_pragma=busy_timeout(3000)")
	if err != nil {
		return nil, err
	}
	db.SetMaxOpenConns(1) // SQLite: un escritor; evita SQLITE_BUSY
	if _, err := db.Exec(schema); err != nil {
		db.Close()
		return nil, err
	}
	return &Store{db: db}, nil
}

func (s *Store) Close() error { return s.db.Close() }

func hashToken(tok string) string {
	h := sha256.Sum256([]byte(tok))
	return hex.EncodeToString(h[:])
}

// ── Dispositivos ──────────────────────────────────────────────────────────────

type Device struct {
	ID       int64  `json:"id"`
	Name     string `json:"name"`
	Created  int64  `json:"created_at"`
	LastSeen int64  `json:"last_seen"`
}

// AddDevice registra un dispositivo y devuelve su token (solo se guarda el hash).
func (s *Store) AddDevice(name string) (string, *Device, error) {
	buf := make([]byte, 32)
	if _, err := rand.Read(buf); err != nil {
		return "", nil, err
	}
	tok := hex.EncodeToString(buf)
	now := time.Now().Unix()
	res, err := s.db.Exec(`INSERT INTO devices(name, token_hash, created_at, last_seen) VALUES(?,?,?,?)`,
		name, hashToken(tok), now, now)
	if err != nil {
		return "", nil, err
	}
	id, _ := res.LastInsertId()
	return tok, &Device{ID: id, Name: name, Created: now, LastSeen: now}, nil
}

var ErrUnknownToken = errors.New("token desconocido")

// DeviceByToken valida el token y actualiza last_seen.
func (s *Store) DeviceByToken(tok string) (*Device, error) {
	var d Device
	err := s.db.QueryRow(`SELECT id, name, created_at, last_seen FROM devices WHERE token_hash = ?`,
		hashToken(tok)).Scan(&d.ID, &d.Name, &d.Created, &d.LastSeen)
	if errors.Is(err, sql.ErrNoRows) {
		return nil, ErrUnknownToken
	}
	if err != nil {
		return nil, err
	}
	now := time.Now().Unix()
	if now-d.LastSeen >= 30 { // no escribir en cada petición
		_, _ = s.db.Exec(`UPDATE devices SET last_seen = ? WHERE id = ?`, now, d.ID)
		d.LastSeen = now
	}
	return &d, nil
}

func (s *Store) Devices() ([]Device, error) {
	rows, err := s.db.Query(`SELECT id, name, created_at, last_seen FROM devices ORDER BY last_seen DESC`)
	if err != nil {
		return nil, err
	}
	defer rows.Close()
	out := []Device{}
	for rows.Next() {
		var d Device
		if err := rows.Scan(&d.ID, &d.Name, &d.Created, &d.LastSeen); err != nil {
			return nil, err
		}
		out = append(out, d)
	}
	return out, rows.Err()
}

func (s *Store) RemoveDevice(id int64) error {
	_, err := s.db.Exec(`DELETE FROM devices WHERE id = ?`, id)
	return err
}

func (s *Store) RemoveAllDevices() (int64, error) {
	res, err := s.db.Exec(`DELETE FROM devices`)
	if err != nil {
		return 0, err
	}
	return res.RowsAffected()
}

// ── Índice de presentaciones ─────────────────────────────────────────────────

type indexedFile struct {
	Rel   string
	Title string
	Size  int64
	Mtime int64
}

// cachedTitles devuelve lo ya indexado para root, para no releer archivos sin cambios.
func (s *Store) cachedTitles(root string) (map[string]indexedFile, error) {
	rows, err := s.db.Query(`SELECT rel, title, size, mtime FROM presentations WHERE root = ?`, root)
	if err != nil {
		return nil, err
	}
	defer rows.Close()
	m := map[string]indexedFile{}
	for rows.Next() {
		var f indexedFile
		if err := rows.Scan(&f.Rel, &f.Title, &f.Size, &f.Mtime); err != nil {
			return nil, err
		}
		m[f.Rel] = f
	}
	return m, rows.Err()
}

// replaceIndex sustituye el índice de root por files en una transacción.
func (s *Store) replaceIndex(root string, files []indexedFile) error {
	tx, err := s.db.Begin()
	if err != nil {
		return err
	}
	defer tx.Rollback()
	if _, err := tx.Exec(`DELETE FROM presentations WHERE root = ?`, root); err != nil {
		return err
	}
	stmt, err := tx.Prepare(`INSERT INTO presentations(root, rel, title, size, mtime, scanned_at) VALUES(?,?,?,?,?,?)`)
	if err != nil {
		return err
	}
	defer stmt.Close()
	now := time.Now().Unix()
	for _, f := range files {
		if _, err := stmt.Exec(root, f.Rel, f.Title, f.Size, f.Mtime, now); err != nil {
			return err
		}
	}
	return tx.Commit()
}

func (s *Store) indexed(root string) ([]indexedFile, error) {
	rows, err := s.db.Query(`SELECT rel, title, size, mtime FROM presentations WHERE root = ? ORDER BY rel`, root)
	if err != nil {
		return nil, err
	}
	defer rows.Close()
	out := []indexedFile{}
	for rows.Next() {
		var f indexedFile
		if err := rows.Scan(&f.Rel, &f.Title, &f.Size, &f.Mtime); err != nil {
			return nil, err
		}
		out = append(out, f)
	}
	return out, rows.Err()
}

// ── Historial ────────────────────────────────────────────────────────────────

func (s *Store) AddHistory(root, rel string, deviceID int64) error {
	_, err := s.db.Exec(`INSERT INTO history(root, rel, device_id, opened_at) VALUES(?,?,?,?)`,
		root, rel, deviceID, time.Now().Unix())
	return err
}

type RecentItem struct {
	Path     string `json:"path"`
	OpenedAt int64  `json:"opened_at"`
}

// Recent: últimas presentaciones distintas abiertas en root (solo las que siguen indexadas).
func (s *Store) Recent(root string, limit int) ([]RecentItem, error) {
	rows, err := s.db.Query(`
		SELECT h.rel, MAX(h.opened_at) AS last
		FROM history h JOIN presentations p ON p.root = h.root AND p.rel = h.rel
		WHERE h.root = ?
		GROUP BY h.rel ORDER BY last DESC LIMIT ?`, root, limit)
	if err != nil {
		return nil, err
	}
	defer rows.Close()
	out := []RecentItem{}
	for rows.Next() {
		var r RecentItem
		if err := rows.Scan(&r.Path, &r.OpenedAt); err != nil {
			return nil, err
		}
		out = append(out, r)
	}
	return out, rows.Err()
}
