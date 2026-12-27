import Rawfold.Coeff
import Rawfold.Blocks

namespace Rawfold
namespace Coeff
open Bits

theorem emitted_length (n x : Nat) : (fixed n x).length = n := by
  induction n generalizing x with
  | zero => rfl
  | succ n ih => simp [fixed, ih]

theorem unary_length (b : Bool) (cap n : Nat) : (unary b cap n).length ≤ cap := by
  induction cap generalizing n with
  | zero => simp [unary]
  | succ cap ih =>
    cases n with
    | zero => simp [unary]
    | succ n => simp [unary, ih]

theorem emit_bound (d : Int) (h : d.natAbs < 2^21) : (emit d).length ≤ 42 := by
  by_cases hz : d = 0
  · subst d; decide
  have len := (Nat.log2_lt (n := d.natAbs) (k := 21) (by omega)).2 h
  have u := unary_length true 21 (d.natAbs.log2+1)
  simp only [emit, if_neg hz, List.length_append, emitted_length, List.length_cons, List.length_nil]
  omega

variable {σ τ : Type}
theorem event_bound (p : Predictor σ) (s : σ) (xs : List Int) (ok : ∀ x ∈ xs, Valid x) :
    (events p s xs).length ≤ 42 * xs.length := by
  induction xs generalizing s with
  | nil => simp [events]
  | cons x xs ih =>
    have b := emit_bound _ (diff_fits x (p.predict s) (ok x (by simp)))
    have c := ih (p.advance s x) (fun y hy => ok y (by simp [hy]))
    simp only [events, List.length_append, List.length_cons]
    omega

/-- No event count, prediction trace, coefficient signs or residuals are passed
    to the decoder. The known number of coefficients fixes a safe fuel bound. -/
def compress (p : Predictor σ) (s : σ) (m : Rans.Model τ) (t : τ) (xs : List Int) : Bytes :=
  Rans.pack m t (events p s xs)

def restore (p : Predictor σ) (s : σ) (m : Rans.Model τ) (t : τ)
    (n : Nat) (block : Bytes) : Option (List Int) := do
  let bs ← Rans.openBlock m t (42*n) block
  let (xs, []) ← recover p s n bs | none
  return xs

theorem plane_roundTrip (p : Predictor σ) (s : σ) (m : Rans.Model τ) (t : τ)
    (xs : List Int) (ok : ∀ x ∈ xs, Valid x) :
    restore p s m t xs.length (compress p s m t xs) = some xs := by
  have r := recover_events p s xs [] ok
  rw [List.append_nil] at r
  simp [compress, restore, Rans.open_pack _ _ _ _ (event_bound p s xs ok), r]

theorem plane_injective (p : Predictor σ) (s : σ) (m : Rans.Model τ) (t : τ)
    (xs ys : List Int) (hx : ∀ x ∈ xs, Valid x) (hy : ∀ y ∈ ys, Valid y)
    (hlen : xs.length = ys.length) (heq : compress p s m t xs = compress p s m t ys) :
    xs = ys := by
  have h := plane_roundTrip p s m t xs hx
  rw [hlen, heq, plane_roundTrip _ _ _ _ _ hy] at h
  exact (Option.some.inj h).symm
end Coeff

namespace Bayer
/-- JPEG taps and masks induce one signed correction per position; an
    unselected band or border pixel simply uses zero. -/
def applyGuide (guide : Nat → Int) (i : Nat) : List Int → List Int
  | [] => []
  | x :: xs => ((x - guide i) % 16384) :: applyGuide guide (i+1) xs

def undoGuide (guide : Nat → Int) (i : Nat) : List Int → List Int
  | [] => []
  | x :: xs => ((x + guide i) % 16384) :: undoGuide guide (i+1) xs

def Pixel (x : Int) : Prop := 0 ≤ x ∧ x < 16384

theorem guide_roundTrip (g : Nat → Int) (i : Nat) (xs : List Int)
    (valid : ∀ x ∈ xs, Pixel x) : undoGuide g i (applyGuide g i xs) = xs := by
  induction xs generalizing i with
  | nil => rfl
  | cons x xs ih =>
    have hx := valid x (by simp)
    unfold Pixel at hx
    have back : ((x - g i) % 16384 + g i) % 16384 = x := by omega
    simp [applyGuide, undoGuide, back, ih _ (fun y hy => valid y (by simp [hy]))]

theorem guided_valid (g : Nat → Int) (i : Nat) (xs : List Int) :
    ∀ x ∈ applyGuide g i xs, Coeff.Valid x := by
  induction xs generalizing i with
  | nil => simp [applyGuide]
  | cons a xs ih =>
    intro x hx
    simp only [applyGuide, List.mem_cons] at hx
    rcases hx with e|e
    · unfold Coeff.Valid; omega
    · exact ih (i+1) x e

/-- Composition demo, not a claim that the ID 24 FLZ code uses the C-RAW grammar. -/
theorem guided_plane {σ τ : Type} (g : Nat → Int) (p : Coeff.Predictor σ) (s : σ)
    (m : Rans.Model τ) (t : τ) (xs : List Int) (valid : ∀ x ∈ xs, Pixel x) :
    (Coeff.restore p s m t xs.length (Coeff.compress p s m t (applyGuide g 0 xs))).map
      (undoGuide g 0) = some xs := by
  have len (i : Nat) (ys : List Int) : (applyGuide g i ys).length = ys.length := by
    induction ys generalizing i <;> simp_all only [applyGuide, List.length_cons, List.length_nil]
  have r := Coeff.plane_roundTrip p s m t _ (guided_valid g 0 xs)
  rw [len] at r
  rw [r, Option.map_some, guide_roundTrip g 0 xs valid]
end Bayer
end Rawfold
