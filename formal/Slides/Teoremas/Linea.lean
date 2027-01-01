import Slides.Linea

/-!
# Límites del lexer

Los textos, marcas y columnas caben en los búferes fijos de `ParsedLine`
(`text[1024]`, `marker[16]`, `cols[16][256]`), sea cual sea la línea.
-/

namespace Slides

theorem recortaFin_length (p : UInt8 → Bool) (s : Bytes) : (recortaFin p s).length ≤ s.length := by
  have := (List.dropWhile_suffix p (l := s.reverse)).length_le
  simpa [recortaFin] using this

theorem dropWhile_length (p : UInt8 → Bool) (s : Bytes) : (s.dropWhile p).length ≤ s.length :=
  (List.dropWhile_suffix p).length_le

theorem trim_length (s : Bytes) : (trim s).length ≤ s.length := by
  have h := dropWhile_length esBlanco s
  unfold trim
  split
  · simp
  · rename_i c r heq
    have := recortaFin_length (fun x => esBlanco x || esSalto x) r
    simp [heq] at h ⊢
    omega

theorem busca_length {p s r : Bytes} (h : busca p s = some r) : r.length ≤ s.length := by
  induction s with
  | nil => simp only [busca] at h; split at h <;> simp_all
  | cons c s ih =>
    simp only [busca] at h
    split at h
    · cases h; simp
    · have := ih h; simp; omega

theorem antesDe_length (p s : Bytes) : (antesDe p s).length ≤ s.length := by
  unfold antesDe; split <;> simp

theorem hastaCierre_length {n : Nat} {s r : Bytes} (h : hastaCierre n s = some r) :
    r.length ≤ s.length := by
  induction s generalizing n r with
  | nil => simp [hastaCierre] at h
  | cons c s ih =>
    simp only [hastaCierre] at h
    split at h
    · obtain ⟨a, ha, rfl⟩ := Option.map_eq_some_iff.mp h
      have := ih ha; simp; omega
    · split at h
      · split at h
        · cases h; simp
        · obtain ⟨a, ha, rfl⟩ := Option.map_eq_some_iff.mp h
          have := ih ha; simp; omega
      · obtain ⟨a, ha, rfl⟩ := Option.map_eq_some_iff.mp h
        have := ih ha; simp; omega

theorem rutaImagen_length (r : Bytes) : (rutaImagen r).length ≤ r.length := by
  unfold rutaImagen
  split
  · split
    · rename_i m hm
      split
      · rename_i url hu
        have h1 := busca_length hm
        have h2 := hastaCierre_length hu
        have h3 := antesDe_length (b " \"") url
        have h4 := trim_length (antesDe (b " \"") url)
        simp at h2
        omega
      · simp
    · simp
  · simp

theorem listaNumerada_length {s m t : Bytes} (h : listaNumerada s = some (m, t)) :
    m.length ≤ 4 ∧ t.length ≤ s.length := by
  simp only [listaNumerada] at h
  split at h
  · rename_i punto sig r heq
    split at h
    · rename_i hc
      simp only [Option.some.injEq, Prod.mk.injEq] at h
      obtain ⟨rfl, rfl⟩ := h
      simp only [esMarca, Bool.and_eq_true, decide_eq_true_eq] at hc
      have h1 := trim_length (sig :: r)
      have h2 := congrArg List.length heq
      simp only [List.length_drop, List.length_cons, List.length_append, List.length_nil] at *
      omega
    · simp at h
  · simp at h

theorem clasifica_texto_length {buf s : Bytes} (h : s.length ≤ buf.length) :
    (clasifica buf s).texto.length ≤ buf.length := by
  have hr := rutaImagen_length (s.drop 1)
  simp only [List.length_drop] at hr
  fun_cases clasifica buf s <;> simp_all only [List.length_drop, List.length_nil] <;> try omega
  rename_i hl
  have := (listaNumerada_length hl).2
  omega

/-- El texto cabe en `text[MAX_LINE_LEN]` con su `\0`. -/
theorem analiza_texto_cabe (s : Bytes) : (analiza s).texto.length < MAX_LINE_LEN := by
  have h0 := recortaFin_length esSalto (s.take (MAX_LINE_LEN - 1))
  have h1 := clasifica_texto_length
    (dropWhile_length esBlanco (recortaFin esSalto (s.take (MAX_LINE_LEN - 1))))
  have h2 : MAX_LINE_LEN = 1024 := rfl
  simp only [List.length_take] at h0
  simp only [analiza]
  omega

/-- La marca cabe en `marker[16]`. -/
theorem analiza_marca_cabe (s : Bytes) : (analiza s).marca.length < 16 := by
  simp only [analiza]
  generalize recortaFin esSalto (s.take (MAX_LINE_LEN - 1)) = buf
  generalize buf.dropWhile esBlanco = s
  fun_cases clasifica buf s <;> try (simp only [List.length_nil]; omega)
  rename_i hl
  have := (listaNumerada_length hl).1
  dsimp only; omega

/-- Las columnas caben en `cols[MAX_COLS][256]`. -/
theorem celdas_caben (s : Bytes) :
    (celdas s).length ≤ MAX_COLS ∧ ∀ c ∈ celdas s, c.length < 256 := by
  refine ⟨by simp only [celdas, List.length_take]; omega, fun c hc => ?_⟩
  have hc := List.mem_of_mem_take hc
  simp only [List.mem_filter, List.mem_map] at hc
  obtain ⟨⟨a, _, rfl⟩, _⟩ := hc
  have := trim_length (a.take 255)
  simp only [List.length_take] at this
  omega

end Slides
