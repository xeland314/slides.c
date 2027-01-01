/-!
# Cadenas de bytes

Equivalentes de las funciones de `string.h` que usa `src/core/parser.c`. Se trabaja con
bytes y no con `String` porque el C corta las líneas por bytes, aunque parta un carácter UTF-8.
-/

namespace Slides

abbrev Bytes := List UInt8

/-- Literal de texto como bytes. -/
def b (s : String) : Bytes := s.toUTF8.toList

def esBlanco (c : UInt8) : Bool := c == 32 || c == 9
def esSalto (c : UInt8) : Bool := c == 13 || c == 10

/-- Quita del final los bytes que cumplen `p`. -/
def recortaFin (p : UInt8 → Bool) (s : Bytes) : Bytes := (s.reverse.dropWhile p).reverse

/-- `trim()` del C: por el final nunca llega a quitar el primer byte, así que
`trim("\n")` sigue siendo `"\n"`. -/
def trim (s : Bytes) : Bytes :=
  match s.dropWhile esBlanco with
  | [] => []
  | c :: r => c :: recortaFin (fun x => esBlanco x || esSalto x) r

/-- `strncmp(s, p, strlen(p)) == 0` -/
def empieza (p s : Bytes) : Bool := p.isPrefixOf s

/-- `strstr(s, p)`: el resto de `s` desde la primera aparición de `p`. -/
def busca (p : Bytes) : Bytes → Option Bytes
  | [] => if p.isEmpty then some [] else none
  | c :: r => if empieza p (c :: r) then some (c :: r) else busca p r

def contiene (p s : Bytes) : Bool := (busca p s).isSome

/-- Lo que hay antes de la primera aparición de `p` (todo si no aparece). -/
def antesDe (p s : Bytes) : Bytes :=
  match busca p s with
  | some r => s.take (s.length - r.length)
  | none => s

end Slides
