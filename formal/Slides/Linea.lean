import Slides.Bytes

/-!
# Lexer de líneas

Modelo de `parse_line()` (`src/core/parser.c`).
-/

namespace Slides

/-- `LineType` de `src/core/internal.h`, en el mismo orden. -/
inductive Tipo where
  | vacia | titulo | subtitulo | h3 | h4 | h5 | h6 | parrafo | vineta1 | vineta2 | imagen
  | filaTabla | sepTabla | cita | codigoIni | codigoFin | codigo | tareaNo | tareaSi | numerada
  deriving DecidableEq, Repr

/-- Valor del enum en C. -/
def Tipo.num (t : Tipo) : Nat := t.ctorIdx

structure Linea where
  tipo : Tipo
  texto : Bytes := []
  marca : Bytes := []
  cols : List Bytes := []
  /-- La añadió la auto-división (título «(cont.)», valla reabierta): no está en el archivo. -/
  sintetica : Bool := false
  deriving DecidableEq, Repr

def MAX_LINE_LEN : Nat := 1024
def MAX_COLS : Nat := 16

def parteEn (c : UInt8) : Bytes → List Bytes
  | [] => [[]]
  | x :: r =>
    if x == c then [] :: parteEn c r
    else match parteEn c r with
      | [] => [[x]]
      | p :: ps => (x :: p) :: ps

/-- `parse_table_row()`: celdas de hasta 255 bytes, sin las vacías. -/
def celdas (s : Bytes) : List Bytes :=
  (((parteEn 124 s).drop 1).map (fun c => trim (c.take 255))
    |>.filter (fun c => !c.isEmpty)).take MAX_COLS

/-- `is_table_sep2()` -/
def esSepTabla (s : Bytes) : Bool :=
  s.all (fun c => c == 45 || c == 124 || c == 58 || c == 32 || c == 9) && s.contains 45

/-- Ruta de `](ruta)` hasta su `)`, admitiendo paréntesis emparejados. -/
def hastaCierre : Nat → Bytes → Option Bytes
  | _, [] => none
  | n, c :: r =>
    if c == 40 then (hastaCierre (n + 1) r).map (c :: ·)
    else if c == 41 then
      match n with
      | 0 => some []
      | m + 1 => (hastaCierre m r).map (c :: ·)
    else (hastaCierre n r).map (c :: ·)

/-- Ruta de una imagen; `r` es lo que sigue a `!`. -/
def rutaImagen (r : Bytes) : Bytes :=
  if empieza (b "[") r then
    match busca (b "](") r with
    | some m =>
      match hastaCierre 0 (m.drop 2) with
      | some url => trim (antesDe (b " \"") url)
      | none => r
    | none => r
  else r

def esCifra (c : UInt8) : Bool := 48 ≤ c && c ≤ 57
def esLetra (c : UInt8) : Bool := (97 ≤ c && c ≤ 122) || (65 ≤ c && c ≤ 90)
def esRomano (c : UInt8) : Bool := (b "ivxIVX").contains c

/-- `is_list_marker()`: número, una letra o un romano corto; «Sr» no lo es. -/
def esMarca (s : Bytes) : Bool :=
  0 < s.length && s.length ≤ 3 &&
    (s.all esCifra || s.all esRomano || (s.length == 1 && s.all esLetra))

/-- Lista numerada («1. », «a) »): marca y texto. -/
def listaNumerada (s : Bytes) : Option (Bytes × Bytes) :=
  let pre := s.takeWhile (fun c => !(c == 46 || c == 41))
  match s.drop pre.length with
  | punto :: sig :: r =>
    if esMarca pre && esBlanco sig then
      some (pre ++ [punto], trim (sig :: r))
    else none
  | _ => none

/-- Tipo y contenido de una línea; `s` es `buf` sin sangría. -/
def clasifica (buf s : Bytes) : Linea :=
  let sangria := buf.length - s.length
  if s.isEmpty then { tipo := .vacia }
  else if empieza (b "###### ") s then { tipo := .h6, texto := s.drop 7 }
  else if empieza (b "##### ") s then { tipo := .h5, texto := s.drop 6 }
  else if empieza (b "#### ") s then { tipo := .h4, texto := s.drop 5 }
  else if empieza (b "### ") s then { tipo := .h3, texto := s.drop 4 }
  else if empieza (b "## ") s then { tipo := .subtitulo, texto := s.drop 3 }
  else if empieza (b "# ") s then { tipo := .titulo, texto := s.drop 2 }
  else if empieza (b "> ") s then { tipo := .cita, texto := s.drop 2 }
  else if empieza (b "!") s then { tipo := .imagen, texto := rutaImagen (s.drop 1) }
  else if empieza (b "|") s then
    if esSepTabla s then { tipo := .sepTabla }
    else { tipo := .filaTabla, texto := s, cols := celdas s }
  else if empieza (b "- [ ] ") s then { tipo := .tareaNo, texto := s.drop 6 }
  else if empieza (b "- [x] ") s || empieza (b "- [X] ") s then
    { tipo := .tareaSi, texto := s.drop 6 }
  else match listaNumerada s with
    | some (marca, texto) => { tipo := .numerada, marca, texto }
    | none =>
      if empieza (b "- ") s then
        { tipo := if sangria ≥ 2 || empieza [9] buf then .vineta2 else .vineta1, texto := s.drop 2 }
      else { tipo := .parrafo, texto := s }

/-- `parse_line()` -/
def analiza (cruda : Bytes) : Linea :=
  let buf := recortaFin esSalto (cruda.take (MAX_LINE_LEN - 1))
  clasifica buf (buf.dropWhile esBlanco)

end Slides
