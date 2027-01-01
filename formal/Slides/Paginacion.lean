import Slides.Linea

/-!
# Paginación

Modelo de `slider_load()`: separadores `---`, vallas de código, directivas `<!-- -->` y
auto-división. De las directivas solo interesa si consumen la línea; sus valores (transición,
opciones de imagen, texto de las notas) no se modelan.
-/

namespace Slides

def MAX_SLIDES : Nat := 256
def MAX_LINES : Nat := 128
def MAX_PAUSES : Nat := 32
def AUTOSPLIT_MAX_CONTENT : Nat := 12
def AUTOSPLIT_DENSE_SLACK : Nat := 4
def AUTOSPLIT_HARD_LINES : Nat := MAX_LINES - 4

inductive Diseno where
  | markdown | cover | fin
  deriving DecidableEq, Repr

structure Diapo where
  lineas : List Linea := []
  /-- Número de líneas que había en cada `<!-- pause -->`. -/
  pausas : List Nat := []
  diseno : Diseno := .markdown
  deriving Repr

/-- Variables del bucle de `slider_load()` y de su `AutoSplit`. -/
structure Estado where
  previas : List Diapo := []
  actual : Diapo := {}
  cuenta : Nat := 0
  corte : Bool := false
  alInicio : Bool := false
  ultimo : Tipo := .vacia
  ultContenido : Tipo := .vacia
  titulo : Option Bytes := none
  info : Bytes := []
  enCodigo : Bool := false
  enNotas : Bool := false
  /-- Se pasó de `MAX_SLIDES`: el resto del archivo se ignora. -/
  lleno : Bool := false
  deriving Repr

/-- `slide_store()` -/
def Estado.guarda (e : Estado) (l : Linea) : Estado :=
  if e.actual.lineas.length ≥ MAX_LINES then e
  else
    let e := { e with actual := { e.actual with lineas := e.actual.lineas ++ [l] }, ultimo := l.tipo }
    if l.tipo = .vacia then e
    else { e with cuenta := e.cuenta + 1, alInicio := false, ultContenido := l.tipo }

/-- `autosplit_nueva()` -/
def Estado.nueva (e : Estado) (sub : Option Bytes) : Estado :=
  if e.previas.length + 1 ≥ MAX_SLIDES then e
  else
    let e := { e with
      previas := e.previas ++ [e.actual], actual := {}, cuenta := 0, corte := false,
      ultimo := .vacia, ultContenido := .vacia }
    let e := match sub with
      | some t => e.guarda { tipo := .subtitulo, texto := t.take (MAX_LINE_LEN - 1), sintetica := true }
      | none => e
    { e with alInicio := true }

def esTitulo (t : Tipo) : Bool := t = .titulo || t = .subtitulo
def esTabla (t : Tipo) : Bool := t = .filaTabla || t = .sepTabla

/-- Elementos ante los que se puede cortar un bloque denso. -/
def cortaDenso : Tipo → Bool
  | .vineta1 | .numerada | .parrafo | .tareaSi | .tareaNo | .cita | .imagen => true
  | _ => false

/-- Corte forzado: cierra y reabre el bloque de código. La valla de cierre no lo provoca
(cabe en el margen); si lo hiciera, la diapositiva siguiente empezaría con un bloque vacío. -/
def Estado.corteForzado (e : Estado) (t : Tipo) : Estado :=
  if e.actual.lineas.length ≥ AUTOSPLIT_HARD_LINES ∧ t ≠ .codigoFin ∧
     e.previas.length + 1 < MAX_SLIDES then
    if e.enCodigo then
      ((e.guarda { tipo := .codigoFin, sintetica := true }).nueva none).guarda
        { tipo := .codigoIni, texto := e.info, sintetica := true }
    else e.nueva none
  else e

/-- Un H1/H2 abre diapositiva, salvo el H2 que sigue a un H1 (portada). -/
def Estado.cortePorTitulo (e : Estado) (t : Tipo) : Estado :=
  if !e.enCodigo && esTitulo t && e.cuenta > 0 &&
     !(t = .subtitulo && e.cuenta = 1 && e.ultContenido = .titulo) then e.nueva none
  else e

/-- Corte por longitud, preferentemente tras una línea vacía. -/
def Estado.cortePorLongitud (e : Estado) (t : Tipo) (contTabla : Bool) : Estado :=
  if e.enCodigo then e
  else if t = .vacia then
    if e.cuenta ≥ AUTOSPLIT_MAX_CONTENT then { e with corte := true } else e
  else if ((e.corte && e.cuenta ≥ AUTOSPLIT_MAX_CONTENT) ||
           (e.cuenta ≥ AUTOSPLIT_MAX_CONTENT + AUTOSPLIT_DENSE_SLACK && cortaDenso t)) &&
          t ≠ .vineta2 && !contTabla then
    e.nueva (e.titulo.map (· ++ b " (cont.)"))
  else e

/-- `autosplit_antes()` seguido de `slide_store()`. Las líneas vacías al principio de una
diapositiva automática se descartan. -/
def Estado.guardaAuto (e : Estado) (l : Linea) : Estado :=
  let contTabla := esTabla l.tipo && esTabla e.ultimo
  let e := if !e.enCodigo && esTitulo l.tipo then { e with titulo := some l.texto } else e
  if l.tipo = .vacia ∧ e.alInicio then e
  else
    let cortada := e.corteForzado l.tipo
    if l.tipo = .vacia ∧ cortada.previas.length ≠ e.previas.length then cortada
    else ((cortada.cortePorTitulo l.tipo).cortePorLongitud l.tipo contTabla).guarda l

def Estado.agrega (auto : Bool) (e : Estado) (l : Linea) : Estado :=
  if auto then e.guardaAuto l else e.guarda l

def esSep (cruda : Bytes) : Bool := trim cruda == b "---"
def esValla (cruda : Bytes) : Bool := empieza (b "```") (trim cruda)

inductive Directiva where
  | diseno (d : Diseno) | pausa | otra
  /-- Notas; `true` si siguen en la línea siguiente. -/
  | notas (abiertas : Bool)

/-- Primera directiva reconocida en una línea con `<!--`. -/
def directiva (cruda : Bytes) : Option Directiva := do
  let ini ← busca (b "<!--") cruda
  let dir := (ini.drop 4).dropWhile (· == 32)
  let sola := empieza (b "<!--") (trim cruda)
  if sola && empieza (b "slide-type:") dir then
    let val := ((dir.drop 11).dropWhile (fun c => c == 32 || (9 ≤ c && c ≤ 13))).takeWhile
      (fun c => 97 ≤ c && c ≤ 122) |>.take 15
    return .diseno (if val == b "cover" then .cover else if val == b "end" then .fin else .markdown)
  if sola && empieza (b "pause") dir && empieza (b "-->") ((dir.drop 5).dropWhile (· == 32)) then
    return .pausa
  if contiene (b "transition:") ini || contiene (b "img:") ini then return .otra
  let notas ← [b "notes:", b "note:", b "NOTES:", b "NOTE:"].findSome? (busca · ini)
  return .notas (!contiene (b "-->") (notas.drop 5))

def Estado.aplica (e : Estado) : Directiva → Estado
  | .diseno d => { e with actual := { e.actual with diseno := d } }
  | .pausa =>
    if e.actual.pausas.length < MAX_PAUSES then
      { e with actual := { e.actual with pausas := e.actual.pausas ++ [e.actual.lineas.length] } }
    else e
  | .otra => e
  | .notas abiertas => { e with enNotas := abiertas }

/-- En cover/end solo se guardan títulos, imágenes y líneas vacías. -/
def descartaEnPortada (cruda : Bytes) : Bool :=
  let t := trim cruda
  !(t.dropWhile esSalto).isEmpty && !empieza (b "!") t && !empieza (b "# ") t && !empieza (b "## ") t

/-- Una valla o una línea de contenido. La valla cambia `enCodigo` siempre, quepa o no. -/
def Estado.contenido (auto : Bool) (e : Estado) (cruda : Bytes) : Estado :=
  if e.actual.diseno ≠ .markdown ∧ descartaEnPortada cruda then e
  else if esValla cruda then
    if e.enCodigo then { e.agrega auto { tipo := .codigoFin } with enCodigo := false }
    else
      let info := (trim cruda).drop 3
      { { e with info }.agrega auto { tipo := .codigoIni, texto := info } with enCodigo := true }
  else if e.enCodigo then e.agrega auto { tipo := .codigo, texto := recortaFin esSalto cruda }
  else e.agrega auto (analiza cruda)

/-- Una vuelta del bucle principal de `slider_load()`. -/
def paso (auto : Bool) (e : Estado) (cruda : Bytes) : Estado :=
  if e.lleno then e
  else if e.enCodigo then e.contenido auto cruda
  else if esSep cruda then
    if e.previas.length + 1 ≥ MAX_SLIDES then { e with lleno := true }
    else { e with previas := e.previas ++ [e.actual], actual := {}, enNotas := false }
  else if e.enNotas then { e with enNotas := !contiene (b "-->") cruda }
  else match directiva cruda with
    | some d => e.aplica d
    | none => e.contenido auto cruda

/-- Preescaneo: ¿hay un `---` fuera de los bloques de código? -/
def haySep : Bool → List Bytes → Bool
  | _, [] => false
  | enValla, l :: ls =>
    if esValla l then haySep (!enValla) ls
    else (!enValla && esSep l) || haySep enValla ls

def ejecuta (auto : Bool) (e : Estado) (ls : List Bytes) : Estado := ls.foldl (paso auto) e

/-! ## Archivo completo -/

/-- Trozos que devuelve `fgets()`: hasta un salto de línea o `tam` bytes. -/
def trocea (tam : Nat) (s : Bytes) : List Bytes :=
  let rec go : Bytes → Bytes → Nat → List Bytes → List Bytes
    | [], ac, _, res => (if ac.isEmpty then res else ac.reverse :: res).reverse
    | c :: r, ac, n, res =>
      if c == 10 || n + 1 ≥ tam then go r [] 0 ((c :: ac).reverse :: res)
      else go r (c :: ac) (n + 1) res
  go s [] 0 []

def clavesFrontmatter : List Bytes :=
  ["theme", "palette", "font", "font-family", "scale", "font-scale", "transition-ms", "autosplit",
   "colors", "logo", "logo-height", "background", "background-opacity"].map b

/-- Del frontmatter solo afecta a la paginación `autosplit`. Devuelve también el resto. -/
def frontmatter : List Bytes → (enColores auto : Bool) → Bool × List Bytes
  | [], _, auto => (auto, [])
  | l :: ls, enColores, auto =>
    let t := trim l
    if t == b "---" then (auto, ls)
    else if !t.contains 58 then frontmatter ls enColores auto
    else
      let clave := trim (t.takeWhile (· != 58))
      let val := trim ((t.dropWhile (· != 58)).drop 1)
      let sangrada := (l.head?.map esBlanco).getD false
      if enColores && (sangrada || !clavesFrontmatter.contains clave) then
        frontmatter ls enColores auto
      else if clave == b "autosplit" then
        frontmatter ls false (!(val == b "false" || val == b "off" || val == b "no"))
      else frontmatter ls (clave == b "colors" && val.isEmpty) auto

/-- `pauses_clean()`: pausas que muestran algo nuevo (sin contar los fondos de imagen). -/
def Diapo.nPausas (d : Diapo) : Nat :=
  if d.diseno ≠ .markdown then 0
  else
    let fines := d.pausas.drop 1 ++ [d.lineas.length]
    (d.pausas.zip fines).countP fun (ini, fin) =>
      ((d.lineas.take fin).drop ini).any (·.tipo ≠ .vacia)

structure Presentacion where
  auto : Bool
  diapos : List Diapo

/-- Líneas del cuerpo y si el frontmatter permite la auto-división. -/
def cuerpo (archivo : Bytes) : Bool × List Bytes :=
  match trocea (MAX_LINE_LEN - 1) archivo with
  | l :: ls => if esSep l then frontmatter ls false true else (true, l :: ls)
  | [] => (true, [])

/-- `slider_load()` -/
def carga (archivo : Bytes) : Presentacion :=
  let (pref, ls) := cuerpo archivo
  let auto := pref && !haySep false ls
  let e := ejecuta auto {} ls
  { auto, diapos := e.previas ++ [e.actual] }

end Slides
