import Slides

/-!
Volcado del modelo para compararlo con `libslider.so` (`ports/python/test_modelo_lean.py`).

    slides-modelo ARCHIVO...            diapositivas de cada archivo
    slides-modelo --nav PAUSAS ÓRDENES  posiciones; p. ej. --nav 2,0,1 a,r,g1

Los textos van en hexadecimal: una línea cortada puede no ser UTF-8 válido.
-/

open Slides

def hex (s : Bytes) : String :=
  String.ofList <| s.flatMap fun c => [Nat.digitChar (c.toNat / 16), Nat.digitChar (c.toNat % 16)]

def vuelcaLinea (l : Linea) : String :=
  s!"L {l.tipo.num} [{hex l.texto}] [{hex l.marca}] [{",".intercalate (l.cols.map hex)}]"

def vuelca (ruta : String) : IO Unit := do
  let out ← IO.getStdout
  let p := carga (← IO.FS.readBinFile ruta).toList
  out.putStrLn s!"A {p.auto.toNat} {p.diapos.length}"
  for d in p.diapos do
    out.putStrLn s!"D {d.diseno.ctorIdx} {d.nPausas}"
    for l in d.lineas do out.putStrLn (vuelcaLinea l)

def navega (pausas ordenes : String) : IO Unit := do
  let p : Pausas := (pausas.splitOn ",").filterMap String.toNat?
  let mut x := irA p 0
  for o in ordenes.splitOn "," do
    let y := match o.toList with
      | ['a'] => avanza p x
      | ['r'] => retrocede p x
      | 'g' :: n => (String.ofList n).toInt?.map (irA p)
      | _ => none
    x := y.getD x
    IO.println s!"{y.isSome.toNat} {x.diapo} {x.parte}"

def main (args : List String) : IO UInt32 := do
  match args with
  | ["--nav", pausas, ordenes] => navega pausas ordenes; return 0
  | [] => IO.eprintln "uso: slides-modelo ARCHIVO... | --nav PAUSAS ÓRDENES"; return 2
  | rutas => rutas.forM vuelca; return 0
