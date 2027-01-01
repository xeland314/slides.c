import Slides.Paginacion

/-!
# Propiedades de la paginación

* `carga_limites`: nunca se superan `MAX_SLIDES`, `MAX_LINES` ni `MAX_PAUSES`.
* `valla_cierra`, `valla_abre`: una valla siempre abre o cierra el bloque, aunque la diapositiva esté llena.
* `autodivision_conserva`: la auto-división no pierde, duplica ni reordena contenido.
-/

namespace Slides

/-! ## Límites -/

def Diapo.Cabe (d : Diapo) : Prop := d.lineas.length ≤ MAX_LINES ∧ d.pausas.length ≤ MAX_PAUSES

def Estado.Cabe (e : Estado) : Prop :=
  e.previas.length + 1 ≤ MAX_SLIDES ∧ e.actual.Cabe ∧ ∀ d ∈ e.previas, d.Cabe

theorem diapo_vacia_cabe : ({} : Diapo).Cabe := by simp [Diapo.Cabe]

/-- `Cabe` solo depende de las diapositivas. -/
theorem Estado.Cabe.congr {e f : Estado} (h : e.Cabe) (hp : f.previas = e.previas)
    (ha : f.actual.lineas = e.actual.lineas) (hq : f.actual.pausas = e.actual.pausas) : f.Cabe := by
  simpa [Estado.Cabe, Diapo.Cabe, hp, ha, hq] using h

theorem cabe_alInicio {e : Estado} {x : Bool} (h : e.Cabe) :
    ({ e with alInicio := x } : Estado).Cabe := h

theorem cabe_enCodigo {e : Estado} {x : Bool} (h : e.Cabe) :
    ({ e with enCodigo := x } : Estado).Cabe := h

theorem guarda_cabe {e : Estado} (h : e.Cabe) (l : Linea) : (e.guarda l).Cabe := by
  unfold Estado.guarda
  split
  · exact h
  · have : ({ e with actual := { e.actual with lineas := e.actual.lineas ++ [l] } } : Estado).Cabe := by
      obtain ⟨h1, h2, h3⟩ := h
      refine ⟨h1, ⟨?_, h2.2⟩, h3⟩
      simp; omega
    dsimp only
    split <;> exact this.congr rfl rfl rfl

theorem abre_cabe {e : Estado} (h : e.Cabe) (hn : ¬ e.previas.length + 1 ≥ MAX_SLIDES) :
    ({ e with previas := e.previas ++ [e.actual], actual := {} } : Estado).Cabe := by
  obtain ⟨_, h2, h3⟩ := h
  refine ⟨by simp; omega, diapo_vacia_cabe, fun d hd => ?_⟩
  rcases List.mem_append.mp hd with hd | hd
  · exact h3 d hd
  · rw [List.mem_singleton.mp hd]; exact h2

theorem nueva_cabe {e : Estado} (h : e.Cabe) (sub : Option Bytes) : (e.nueva sub).Cabe := by
  unfold Estado.nueva
  split
  · exact h
  · rename_i hn
    have ha := abre_cabe h hn
    cases sub with
    | none => exact ha.congr rfl rfl rfl
    | some t =>
      apply cabe_alInicio
      apply guarda_cabe
      exact ha.congr rfl rfl rfl

theorem corteForzado_cabe {e : Estado} (h : e.Cabe) (t : Tipo) : (e.corteForzado t).Cabe := by
  unfold Estado.corteForzado
  split
  · split
    · exact guarda_cabe (nueva_cabe (guarda_cabe h _) _) _
    · exact nueva_cabe h _
  · exact h

theorem cortePorTitulo_cabe {e : Estado} (h : e.Cabe) (t : Tipo) : (e.cortePorTitulo t).Cabe := by
  unfold Estado.cortePorTitulo
  split
  · exact nueva_cabe h _
  · exact h

theorem cortePorLongitud_cabe {e : Estado} (h : e.Cabe) (t : Tipo) (c : Bool) :
    (e.cortePorLongitud t c).Cabe := by
  unfold Estado.cortePorLongitud
  repeat' split
  all_goals first | exact h | exact nueva_cabe h _ | exact h.congr rfl rfl rfl

theorem agrega_cabe {e : Estado} (h : e.Cabe) (auto : Bool) (l : Linea) : (e.agrega auto l).Cabe := by
  unfold Estado.agrega
  split
  · unfold Estado.guardaAuto
    extract_lets ct e'
    have h' : e'.Cabe := by
      show Estado.Cabe (if _ then _ else _)
      split
      · exact h.congr rfl rfl rfl
      · exact h
    split
    · exact h'
    · split
      · exact corteForzado_cabe h' _
      · exact guarda_cabe (cortePorLongitud_cabe (cortePorTitulo_cabe (corteForzado_cabe h' _) _) _ _) _
  · exact guarda_cabe h l

theorem contenido_cabe {e : Estado} (h : e.Cabe) (auto : Bool) (l : Bytes) :
    (e.contenido auto l).Cabe := by
  unfold Estado.contenido
  repeat' split
  · exact h
  · exact cabe_enCodigo (agrega_cabe h _ _)
  · apply cabe_enCodigo
    apply agrega_cabe
    exact h.congr rfl rfl rfl
  · exact agrega_cabe h _ _
  · exact agrega_cabe h _ _

theorem aplica_cabe {e : Estado} (h : e.Cabe) (d : Directiva) : (e.aplica d).Cabe := by
  cases d with
  | pausa =>
    simp only [Estado.aplica]
    split
    · obtain ⟨h1, h2, h3⟩ := h
      refine ⟨h1, ⟨h2.1, ?_⟩, h3⟩
      simp; omega
    · exact h
  | _ => exact h.congr rfl rfl rfl

theorem paso_cabe {e : Estado} (h : e.Cabe) (auto : Bool) (l : Bytes) : (paso auto e l).Cabe := by
  unfold paso
  split
  · exact h
  split
  · exact contenido_cabe h _ _
  split
  · split
    · exact h.congr rfl rfl rfl
    · rename_i hn
      exact (abre_cabe h hn).congr rfl rfl rfl
  split
  · exact h.congr rfl rfl rfl
  split
  · exact aplica_cabe h _
  · exact contenido_cabe h _ _

theorem ejecuta_cabe (auto : Bool) (ls : List Bytes) {e : Estado} (h : e.Cabe) :
    (ejecuta auto e ls).Cabe := by
  induction ls generalizing e with
  | nil => exact h
  | cons l ls ih => exact ih (paso_cabe h auto l)

/-- Ningún archivo supera los límites del presentador y siempre hay una diapositiva. -/
theorem carga_limites (archivo : Bytes) :
    0 < (carga archivo).diapos.length ∧ (carga archivo).diapos.length ≤ MAX_SLIDES ∧
    ∀ d ∈ (carga archivo).diapos, d.Cabe := by
  have h0 : ({} : Estado).Cabe := ⟨by decide, diapo_vacia_cabe, by simp⟩
  simp only [carga]
  generalize cuerpo archivo = x
  obtain ⟨h1, h2, h3⟩ := ejecuta_cabe (x.1 && !haySep false x.2) x.2 h0
  refine ⟨by simp, by simpa using h1, fun d hd => ?_⟩
  rcases List.mem_append.mp hd with hd | hd
  · exact h3 d hd
  · rw [List.mem_singleton.mp hd]; exact h2

/-! ## Vallas de código -/

/-- Con una valla de cierre el bloque se cierra, esté como esté la diapositiva. -/
theorem valla_cierra (auto : Bool) {e : Estado} {l : Bytes} (hv : esValla l)
    (hl : e.lleno = false) (hd : e.actual.diseno = .markdown) (hc : e.enCodigo = true) :
    (paso auto e l).enCodigo = false := by
  simp [paso, Estado.contenido, hl, hd, hc, hv]

theorem valla_no_es_sep {l : Bytes} (hv : esValla l = true) : esSep l = false := by
  have h : empieza (b "```") (b "---") = false := by decide +kernel
  cases hs : esSep l with
  | false => rfl
  | true => simp_all [esValla, esSep]

/-- Con una valla de apertura el bloque se abre, esté como esté la diapositiva. -/
theorem valla_abre (auto : Bool) {e : Estado} {l : Bytes} (hv : esValla l)
    (hl : e.lleno = false) (hd : e.actual.diseno = .markdown) (hc : e.enCodigo = false)
    (hn : e.enNotas = false) (hi : directiva l = none) : (paso auto e l).enCodigo = true := by
  simp [paso, Estado.contenido, hl, hd, hc, hv, hn, hi, valla_no_es_sep hv]

/-! ## La auto-división conserva el contenido -/

/-- Líneas de un documento sin directivas ni separadores, sin repartir en diapositivas. -/
def lexa : Bool → List Bytes → List Linea
  | _, [] => []
  | true, l :: ls =>
    if esValla l then { tipo := .codigoFin } :: lexa false ls
    else { tipo := .codigo, texto := recortaFin esSalto l } :: lexa true ls
  | false, l :: ls =>
    if esValla l then { tipo := .codigoIni, texto := (trim l).drop 3 } :: lexa true ls
    else analiza l :: lexa false ls

def esReal (l : Linea) : Bool := !l.sintetica && l.tipo ≠ .vacia

/-- Líneas no vacías que vienen del archivo, en orden. -/
def reales (ds : List Diapo) : List Linea := (ds.flatMap (·.lineas)).filter esReal

def Estado.reales (e : Estado) : List Linea := Slides.reales (e.previas ++ [e.actual])

def Estado.nLineas (e : Estado) : Nat := e.actual.lineas.length

theorem reales_congr {e f : Estado} (hp : f.previas = e.previas)
    (ha : f.actual.lineas = e.actual.lineas) : f.reales = e.reales := by
  simp [Estado.reales, Slides.reales, hp, ha]

/-- Lo que no cambia al guardar líneas o abrir diapositivas automáticas. -/
def Estado.Normal (e : Estado) : Prop :=
  e.lleno = false ∧ e.enNotas = false ∧ e.actual.diseno = .markdown

theorem guarda_spec (e : Estado) (l : Linea) (h : e.nLineas < MAX_LINES) :
    (e.guarda l).reales = e.reales ++ [l].filter esReal ∧ (e.guarda l).nLineas = e.nLineas + 1 ∧
    (e.guarda l).previas = e.previas ∧ (e.guarda l).enCodigo = e.enCodigo ∧
    (e.Normal → (e.guarda l).Normal) := by
  have h' : ¬ e.actual.lineas.length ≥ MAX_LINES := by simp only [Estado.nLineas] at h; omega
  unfold Estado.guarda
  rw [ite_eq_right h']
  dsimp only
  split <;> refine ⟨?_, ?_, rfl, rfl, id⟩ <;>
    simp [Estado.reales, Slides.reales, Estado.nLineas, List.filter_append]

theorem nueva_spec (e : Estado) (sub : Option Bytes) (h : e.previas.length + 1 < MAX_SLIDES) :
    (e.nueva sub).reales = e.reales ∧ (e.nueva sub).nLineas ≤ 1 ∧
    (e.nueva sub).previas.length = e.previas.length + 1 ∧ (e.nueva sub).enCodigo = e.enCodigo ∧
    (e.Normal → (e.nueva sub).Normal) := by
  unfold Estado.nueva
  rw [ite_eq_right (by omega)]
  cases sub with
  | none =>
    refine ⟨?_, ?_, ?_, rfl, fun h => ⟨h.1, h.2.1, rfl⟩⟩ <;>
      simp [Estado.reales, Slides.reales, Estado.nLineas]
  | some t =>
    dsimp only
    generalize hf : ({ e with
      previas := e.previas ++ [e.actual], actual := {}, cuenta := 0, corte := false,
      ultimo := .vacia, ultContenido := .vacia } : Estado) = f
    have hn : f.nLineas = 0 := by subst hf; rfl
    obtain ⟨h1, h2, h3, h4, h5⟩ := guarda_spec f
      { tipo := .subtitulo, texto := t.take (MAX_LINE_LEN - 1), sintetica := true } (by rw [hn]; decide)
    refine ⟨?_, ?_, ?_, ?_, fun h => ?_⟩
    · refine (reales_congr rfl rfl).trans (h1.trans ?_)
      subst hf
      simp [Estado.reales, Slides.reales, esReal]
    · show (f.guarda _).nLineas ≤ 1
      omega
    · show (f.guarda _).previas.length = _
      rw [h3]; subst hf; simp
    · show (f.guarda _).enCodigo = _
      rw [h4]; subst hf; rfl
    · exact h5 (by subst hf; exact ⟨h.1, h.2.1, rfl⟩)

/-- Un corte no toca el contenido: o no hace nada o abre una diapositiva casi vacía. -/
structure Corta (e f : Estado) : Prop where
  reales : f.reales = e.reales
  codigo : f.enCodigo = e.enCodigo
  normal : e.Normal → f.Normal
  previas : e.previas.length ≤ f.previas.length
  lineas : f.nLineas ≤ max e.nLineas 1

theorem Corta.refl (e : Estado) : Corta e e := ⟨rfl, rfl, id, Nat.le_refl _, by omega⟩

theorem Corta.trans {e f g : Estado} (h : Corta e f) (k : Corta f g) : Corta e g :=
  ⟨k.reales.trans h.reales, k.codigo.trans h.codigo, k.normal ∘ h.normal,
   Nat.le_trans h.previas k.previas, by have := h.lineas; have := k.lineas; omega⟩

theorem nueva_corta (e : Estado) (sub : Option Bytes) : Corta e (e.nueva sub) := by
  by_cases h : e.previas.length + 1 < MAX_SLIDES
  · obtain ⟨h1, h2, h3, h4, h5⟩ := nueva_spec e sub h
    exact ⟨h1, h4, h5, by omega, by omega⟩
  · have : e.nueva sub = e := by unfold Estado.nueva; rw [ite_eq_left (by omega)]
    rw [this]; exact .refl e

theorem cortePorTitulo_corta (e : Estado) (t : Tipo) : Corta e (e.cortePorTitulo t) := by
  unfold Estado.cortePorTitulo
  split
  · exact nueva_corta e _
  · exact .refl e

theorem cortePorLongitud_corta (e : Estado) (t : Tipo) (c : Bool) :
    Corta e (e.cortePorLongitud t c) := by
  unfold Estado.cortePorLongitud
  repeat' split
  all_goals first
    | exact .refl e
    | exact nueva_corta e _
    | exact ⟨reales_congr rfl rfl, rfl, id, Nat.le_refl _, by simp only [Estado.nLineas]; omega⟩

/-- El corte forzado deja sitio para la línea siguiente. -/
theorem corteForzado_corta (e : Estado) (t : Tipo) (h : e.nLineas ≤ 125) :
    Corta e (e.corteForzado t) ∧
    (e.previas.length + 1 < MAX_SLIDES → t ≠ .codigoFin → (e.corteForzado t).nLineas < 124) := by
  have hm : MAX_LINES = 128 := rfl
  have hd : AUTOSPLIT_HARD_LINES = 124 := rfl
  unfold Estado.corteForzado
  split
  · rename_i hc
    split
    · obtain ⟨a1, a2, a3, a4, a5⟩ :=
        guarda_spec e { tipo := .codigoFin, sintetica := true } (by omega)
      obtain ⟨b1, b2, b3, b4, b5⟩ :=
        nueva_spec (e.guarda { tipo := .codigoFin, sintetica := true }) none (by rw [a3]; exact hc.2.2)
      obtain ⟨c1, c2, c3, c4, c5⟩ :=
        guarda_spec ((e.guarda { tipo := .codigoFin, sintetica := true }).nueva none)
          { tipo := .codigoIni, texto := e.info, sintetica := true } (by omega)
      have hl : e.nLineas ≥ 124 := hd ▸ hc.1
      refine ⟨⟨?_, by rw [c4, b4, a4], c5 ∘ b5 ∘ a5, by rw [c3, b3, a3]; omega, by omega⟩,
        fun _ _ => by omega⟩
      rw [c1, b1, a1]; simp [esReal]
    · have := (nueva_spec e none hc.2.2).2.1
      exact ⟨nueva_corta e none, fun _ _ => by omega⟩
  · rename_i hc
    refine ⟨.refl e, fun h1 h2 => ?_⟩
    have : ¬ e.nLineas ≥ AUTOSPLIT_HARD_LINES := fun h3 => hc ⟨h3, h2, h1⟩
    omega

/-- Hay sitio para una línea más (y, dentro de un bloque, para su valla de cierre). -/
def Estado.Holgado (e : Estado) : Prop := e.nLineas ≤ 125 ∧ (e.enCodigo = true → e.nLineas ≤ 124)

theorem guardaAuto_spec (e : Estado) (l : Linea) (h : e.Holgado)
    (hp : e.previas.length + 1 < MAX_SLIDES) (hf : l.tipo = .codigoFin → e.enCodigo = true) :
    (e.guardaAuto l).reales = e.reales ++ [l].filter esReal ∧
    (e.guardaAuto l).enCodigo = e.enCodigo ∧ (e.Normal → (e.guardaAuto l).Normal) ∧
    e.previas.length ≤ (e.guardaAuto l).previas.length ∧
    (e.guardaAuto l).nLineas ≤ 125 ∧
    (l.tipo ≠ .codigoFin → l.tipo ≠ .vacia → (e.guardaAuto l).nLineas ≤ 124) := by
  have hm : MAX_LINES = 128 := rfl
  unfold Estado.guardaAuto
  extract_lets ct e'
  have he : Corta e e' ∧ e'.nLineas = e.nLineas ∧ e'.previas = e.previas := by
    show Corta e (if _ then _ else _) ∧ Estado.nLineas (if _ then _ else _) = _ ∧
      Estado.previas (if _ then _ else _) = _
    split
    · exact ⟨⟨reales_congr rfl rfl, rfl, id, Nat.le_refl _, by simp only [Estado.nLineas]; omega⟩,
        rfl, rfl⟩
    · exact ⟨.refl e, rfl, rfl⟩
  obtain ⟨he, hn, hpr⟩ := he
  clear_value e' ct
  have vacia : l.tipo = .vacia → [l].filter esReal = [] := by intro h; simp [esReal, h]
  have h125 := h.1
  split
  · rename_i hv
    rw [vacia hv.1]
    exact ⟨by simp [he.reales], he.codigo, he.normal, he.previas, by omega, fun _ h => absurd hv.1 h⟩
  · rename_i cortada _
    subst cortada
    obtain ⟨c1, c2⟩ := corteForzado_corta e' l.tipo (by omega)
    have c := he.trans c1
    split
    · rename_i hv
      have := c2 (by rw [hpr]; exact hp) (by rw [hv.1]; decide)
      rw [vacia hv.1]
      exact ⟨by simp [c.reales], c.codigo, c.normal, c.previas, by omega, fun _ h => absurd hv.1 h⟩
    · have d := (cortePorTitulo_corta (e'.corteForzado l.tipo) l.tipo).trans
        (cortePorLongitud_corta _ l.tipo ct)
      have t := c.trans d
      have dl := d.lineas
      have cl := c1.lineas
      have hlt : ((e'.corteForzado l.tipo).cortePorTitulo l.tipo |>.cortePorLongitud l.tipo ct).nLineas
          ≤ 124 := by
        by_cases hfin : l.tipo = .codigoFin
        · have := h.2 (hf hfin); omega
        · have := c2 (by rw [hpr]; exact hp) hfin; omega
      obtain ⟨g1, g2, g3, g4, g5⟩ := guarda_spec _ l (Nat.lt_of_le_of_lt hlt (by decide))
      refine ⟨by rw [g1, t.reales], by rw [g4, t.codigo], g5 ∘ t.normal, by rw [g3]; exact t.previas,
        by omega, fun hfin _ => ?_⟩
      have := c2 (by rw [hpr]; exact hp) hfin
      omega

theorem analiza_tipo (l : Bytes) : (analiza l).sintetica = false ∧ (analiza l).tipo ≠ .codigoFin := by
  simp only [analiza]
  generalize recortaFin esSalto (l.take (MAX_LINE_LEN - 1)) = buf
  generalize buf.dropWhile esBlanco = s
  fun_cases clasifica buf s <;> simp
  split <;> simp

/-! Las diapositivas cerradas no se vuelven a tocar: su número nunca baja. -/

def Crece (e f : Estado) : Prop := e.previas.length ≤ f.previas.length

theorem Crece.trans {e f g : Estado} (h : Crece e f) (k : Crece f g) : Crece e g := Nat.le_trans h k

theorem guarda_crece (e : Estado) (l : Linea) : Crece e (e.guarda l) := by
  unfold Estado.guarda
  split
  · exact Nat.le_refl _
  · dsimp only; split <;> exact Nat.le_refl _

theorem nueva_crece (e : Estado) (sub : Option Bytes) : Crece e (e.nueva sub) := (nueva_corta e sub).previas

theorem corteForzado_crece (e : Estado) (t : Tipo) : Crece e (e.corteForzado t) := by
  unfold Estado.corteForzado
  split
  · split
    · exact ((guarda_crece e _).trans (nueva_crece _ _)).trans (guarda_crece _ _)
    · exact nueva_crece e _
  · exact Nat.le_refl _

theorem agrega_crece (auto : Bool) (e : Estado) (l : Linea) : Crece e (e.agrega auto l) := by
  unfold Estado.agrega
  split
  · unfold Estado.guardaAuto
    extract_lets ct e'
    have h : Crece e e' := by
      show Crece e (if _ then _ else _)
      split <;> exact Nat.le_refl _
    clear_value e' ct
    split
    · exact h
    · split
      · exact h.trans (corteForzado_crece _ _)
      · exact (((h.trans (corteForzado_crece _ _)).trans (cortePorTitulo_corta _ _).previas).trans
          (cortePorLongitud_corta _ _ _).previas).trans (guarda_crece _ _)
  · exact guarda_crece e l

theorem contenido_crece (auto : Bool) (e : Estado) (l : Bytes) : Crece e (e.contenido auto l) := by
  unfold Estado.contenido
  repeat' split
  · exact Nat.le_refl _
  · exact agrega_crece auto e _
  · exact agrega_crece auto { e with info := (trim l).drop 3 } _
  · exact agrega_crece auto e _
  · exact agrega_crece auto e _

theorem paso_crece (auto : Bool) (e : Estado) (l : Bytes) : Crece e (paso auto e l) := by
  unfold paso
  split
  · exact Nat.le_refl _
  split
  · exact contenido_crece auto e l
  split
  · split
    · exact Nat.le_refl _
    · simp [Crece]
  split
  · exact Nat.le_refl _
  split
  · rename_i d _
    cases d with
    | pausa => simp only [Estado.aplica]; split <;> exact Nat.le_refl _
    | _ => exact Nat.le_refl _
  · exact contenido_crece auto e l

theorem ejecuta_crece (auto : Bool) (ls : List Bytes) (e : Estado) : Crece e (ejecuta auto e ls) := by
  induction ls generalizing e with
  | nil => exact Nat.le_refl _
  | cons l ls ih => exact (paso_crece auto e l).trans (ih _)

/-- Efecto de una línea: añade al contenido lo que dice `lexa`. -/
theorem paso_spec {e : Estado} {l : Bytes} {ls : List Bytes} (h : e.Holgado) (hN : e.Normal)
    (hp : e.previas.length + 1 < MAX_SLIDES) (hs : haySep e.enCodigo (l :: ls) = false)
    (hi : directiva l = none) :
    ∃ x, lexa e.enCodigo (l :: ls) = x :: lexa (paso true e l).enCodigo ls ∧
      (paso true e l).reales = e.reales ++ [x].filter esReal ∧
      (paso true e l).Holgado ∧ (paso true e l).Normal ∧
      haySep (paso true e l).enCodigo ls = false := by
  obtain ⟨n1, n2, n3⟩ := hN
  have hpaso : paso true e l = e.contenido true l := by
    cases hc : e.enCodigo with
    | true => simp [paso, n1, hc]
    | false =>
      have : esSep l = false := by
        cases hv : esValla l with
        | true => exact valla_no_es_sep hv
        | false => simp [haySep, hc, hv] at hs; exact hs.1
      simp [paso, n1, n2, hc, this, hi]
  rw [hpaso]
  cases hv : esValla l with
  | true =>
    cases hc : e.enCodigo with
    | true =>
      obtain ⟨s1, _, s3, _, s5, _⟩ := guardaAuto_spec e { tipo := .codigoFin } h hp (fun _ => hc)
      have hr : e.contenido true l =
          { e.guardaAuto { tipo := .codigoFin } with enCodigo := false } := by
        simp [Estado.contenido, n3, hv, hc, Estado.agrega]
      rw [hr]
      exact ⟨_, by simp [lexa, hv], (reales_congr rfl rfl).trans s1, ⟨s5, by simp⟩,
        s3 ⟨n1, n2, n3⟩, by simpa [haySep, hv, hc] using hs⟩
    | false =>
      obtain ⟨s1, _, s3, _, s5, s6⟩ := guardaAuto_spec { e with info := (trim l).drop 3 }
        { tipo := .codigoIni, texto := (trim l).drop 3 } h hp (by simp)
      have hr : e.contenido true l =
          { ({ e with info := (trim l).drop 3 } : Estado).guardaAuto
              { tipo := .codigoIni, texto := (trim l).drop 3 } with enCodigo := true } := by
        simp [Estado.contenido, n3, hv, hc, Estado.agrega]
      have s6 := s6 (by simp) (by simp)
      have s3 := s3 ⟨n1, n2, n3⟩
      rw [hr]
      clear hr hpaso
      -- Opaco: si no, el comprobador despliega `guardaAuto` entero
      generalize ({ e with info := (trim l).drop 3 } : Estado).guardaAuto _ = f at *
      exact ⟨_, by simp [lexa, hv], (reales_congr rfl rfl).trans s1, ⟨s5, fun _ => s6⟩, s3,
        by simpa [haySep, hv, hc] using hs⟩
  | false =>
    cases hc : e.enCodigo with
    | true =>
      obtain ⟨s1, s2, s3, _, s5, s6⟩ := guardaAuto_spec e
        { tipo := .codigo, texto := recortaFin esSalto l } h hp (by simp)
      have hr : e.contenido true l =
          e.guardaAuto { tipo := .codigo, texto := recortaFin esSalto l } := by
        simp [Estado.contenido, n3, hv, hc, Estado.agrega]
      rw [hr, s2, hc]
      exact ⟨_, by simp [lexa, hv], s1, ⟨s5, fun _ => s6 (by simp) (by simp)⟩,
        s3 ⟨n1, n2, n3⟩, by simpa [haySep, hv, hc] using hs⟩
    | false =>
      obtain ⟨s1, s2, s3, _, s5, _⟩ := guardaAuto_spec e (analiza l) h hp
        (fun hf => absurd hf (analiza_tipo l).2)
      have hr : e.contenido true l = e.guardaAuto (analiza l) := by
        simp [Estado.contenido, n3, hv, hc, Estado.agrega]
      rw [hr, s2, hc]
      exact ⟨_, by simp [lexa, hv], s1, ⟨s5, by simp [s2, hc]⟩, s3 ⟨n1, n2, n3⟩, by
        simp [haySep, hv, hc] at hs; exact hs.2⟩

theorem ejecuta_conserva (ls : List Bytes) {e : Estado} (h : e.Holgado) (hN : e.Normal)
    (hs : haySep e.enCodigo ls = false) (hi : ∀ l ∈ ls, directiva l = none)
    (hp : (ejecuta true e ls).previas.length + 1 < MAX_SLIDES) :
    (ejecuta true e ls).reales = e.reales ++ (lexa e.enCodigo ls).filter esReal := by
  induction ls generalizing e with
  | nil => cases e.enCodigo <;> simp [ejecuta, lexa]
  | cons l ls ih =>
    have hc : e.previas.length + 1 < MAX_SLIDES := by
      have := ejecuta_crece true (l :: ls) e
      simp only [Crece] at this; omega
    obtain ⟨x, h1, h2, h3, h4, h5⟩ := paso_spec h hN hc hs (hi l (by simp))
    have := ih h3 h4 h5 (fun l hl => hi l (by simp [hl])) hp
    show (ejecuta true (paso true e l) ls).reales = _
    rw [this, h2, h1, List.append_assoc, ← List.filter_append]
    rfl

theorem lexa_no_sintetica (ls : List Bytes) (c : Bool) : ∀ l ∈ lexa c ls, l.sintetica = false := by
  induction ls generalizing c with
  | nil => cases c <;> simp [lexa]
  | cons l ls ih =>
    cases c <;> simp only [lexa] <;> split <;> intro x hx <;>
      rcases List.mem_cons.mp hx with rfl | hx <;>
      first | rfl | exact (analiza_tipo l).1 | exact ih _ x hx

/-- La auto-división solo reparte: quitando los títulos «(cont.)» y las vallas que añade, las
diapositivas contienen las líneas no vacías del archivo, todas y en orden. Vale para documentos
sin directivas `<!-- -->` que no agoten `MAX_SLIDES`. -/
theorem autodivision_conserva (archivo : Bytes) (ha : (carga archivo).auto = true)
    (hi : ∀ l ∈ (cuerpo archivo).2, directiva l = none)
    (hp : (carga archivo).diapos.length < MAX_SLIDES) :
    reales (carga archivo).diapos =
      (lexa false (cuerpo archivo).2).filter (fun l => l.tipo ≠ .vacia) := by
  simp only [carga] at ha hp ⊢
  generalize cuerpo archivo = x at *
  rw [ha] at hp ⊢
  have hs : haySep false x.2 = false := by simp at ha; exact ha.2
  have := ejecuta_conserva x.2 (e := {}) (by simp [Estado.Holgado, Estado.nLineas])
    ⟨rfl, rfl, rfl⟩ hs hi (by simpa using hp)
  refine Eq.trans this ?_
  simp only [Estado.reales, reales, List.nil_append]
  refine List.filter_congr fun l hl => ?_
  simp [esReal, lexa_no_sintetica _ _ l hl]

end Slides
