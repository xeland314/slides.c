/-!
# Navegación

Modelo de `src/core/navigate.c`: avanzar y retroceder entre diapositivas y entre sus
`<!-- pause -->`, con las propiedades que se esperan del mando.
-/

namespace Slides

/-- Diapositiva actual y pausas ya pasadas en ella. -/
structure Pos where
  diapo : Nat
  parte : Nat
  deriving DecidableEq, Repr

/-- Pausas de cada diapositiva. -/
abbrev Pausas := List Nat

def Pausas.de (p : Pausas) (i : Nat) : Nat := p.getD i 0

/-- `slider_goto()` -/
def irA (p : Pausas) (destino : Int) : Pos :=
  { diapo := min destino.toNat (p.length - 1), parte := 0 }

/-- `slider_advance()`; `none` en el tope. -/
def avanza (p : Pausas) (x : Pos) : Option Pos :=
  if x.parte < p.de x.diapo then some { x with parte := x.parte + 1 }
  else if x.diapo + 1 < p.length then some { diapo := x.diapo + 1, parte := 0 }
  else none

/-- `slider_retreat()`; `none` en el tope. -/
def retrocede (p : Pausas) (x : Pos) : Option Pos :=
  if 0 < x.parte then some { x with parte := x.parte - 1 }
  else if 0 < x.diapo then some { diapo := x.diapo - 1, parte := p.de (x.diapo - 1) }
  else none

def Pos.Valida (p : Pausas) (x : Pos) : Prop := x.diapo < p.length ∧ x.parte ≤ p.de x.diapo

theorem irA_valida (p : Pausas) (h : p ≠ []) (d : Int) : (irA p d).Valida p := by
  have := List.length_pos_iff.mpr h
  simp only [irA, Pos.Valida]
  omega

theorem avanza_valida {p : Pausas} {x y : Pos} (h : x.Valida p) (ha : avanza p x = some y) :
    y.Valida p := by
  obtain ⟨d, k⟩ := x
  simp only [avanza, Pos.Valida] at *
  split at ha
  · cases ha; simp_all; omega
  · split at ha
    · cases ha; simp_all
    · simp at ha

theorem retrocede_valida {p : Pausas} {x y : Pos} (h : x.Valida p)
    (hr : retrocede p x = some y) : y.Valida p := by
  obtain ⟨d, k⟩ := x
  simp only [retrocede, Pos.Valida] at *
  split at hr
  · cases hr; simp_all; omega
  · split at hr
    · cases hr; simp; omega
    · simp at hr

/-- Retroceder deshace avanzar. -/
theorem retrocede_avanza {p : Pausas} {x y : Pos} (h : x.Valida p) (ha : avanza p x = some y) :
    retrocede p y = some x := by
  obtain ⟨d, k⟩ := x
  simp only [avanza, Pos.Valida] at *
  split at ha
  · cases ha; simp [retrocede]
  · split at ha
    · cases ha; simp [retrocede]; omega
    · simp at ha

/-- Avanzar deshace retroceder. -/
theorem avanza_retrocede {p : Pausas} {x y : Pos} (h : x.Valida p)
    (hr : retrocede p x = some y) : avanza p y = some x := by
  obtain ⟨d, k⟩ := x
  simp only [retrocede, Pos.Valida] at *
  split at hr
  · cases hr
    have : k - 1 < p.de d := by omega
    simp [avanza, this]; omega
  · split at hr
    · cases hr
      have : d - 1 + 1 < p.length := by omega
      simp [avanza, this]; omega
    · simp at hr

/-- Solo se deja de avanzar en la última parte de la última diapositiva. -/
theorem avanza_tope {p : Pausas} {x : Pos} (h : x.Valida p) :
    avanza p x = none ↔ x.diapo = p.length - 1 ∧ x.parte = p.de x.diapo := by
  obtain ⟨d, k⟩ := x
  simp only [avanza, Pos.Valida] at *
  split
  · simp; omega
  · split <;> simp <;> omega

end Slides
