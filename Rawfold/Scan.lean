import Rawfold.Token

namespace Rawfold.Scan

/-- Zero is a category of its own. For a negative SOF3 difference the
    amplitude is the complement of its magnitude in n bits. -/
def category (d : Int) : Nat := if d = 0 then 0 else d.natAbs.log2 + 1

def amplitude (d : Int) : Nat :=
  if d < 0 then 2^category d - 1 - d.natAbs else d.natAbs

def extend : Nat → Nat → Int
  | 0, _ => 0
  | k+1, a => if a < 2^k then (a : Int) - ((2^(k+1) - 1 : Nat) : Int) else a

theorem extend_amplitude (d : Int) : extend (category d) (amplitude d) = d := by
  by_cases hz : d = 0
  · subst d; rfl
  have h : d.natAbs ≠ 0 := by omega
  have lo := Nat.log2_self_le h
  have hi := Nat.lt_log2_self (n := d.natAbs)
  rw [Nat.pow_succ] at hi
  simp only [category, hz, if_false, amplitude, extend, Nat.pow_succ]
  split <;> split <;> omega

theorem category_fits (x p : Int) (hx : 0 ≤ x ∧ x < 16384)
    (hp : 0 ≤ p ∧ p < 16384) : category (x-p) ≤ 14 ∧ Bits.zig (x-p) < 32768 := by
  have small : (x-p).natAbs < 2^14 := by change (x-p).natAbs < 16384; omega
  constructor
  · unfold category
    split
    · decide
    · exact (Nat.log2_lt (by omega)).2 small
  · unfold Bits.zig; split <;> omega

/-- JPEG byte stuffing applies after bit packing, including the last pad byte. -/
def stuff : Bytes → Bytes
  | [] => []
  | b :: rest => if b = 255 then b :: 0 :: stuff rest else b :: stuff rest

def unstuff : Bytes → Option Bytes
  | [] => some []
  | b :: rest =>
    if b = 255 then
      match rest with
      | [] => none
      | marker :: tail =>
        if marker = 0 then (unstuff tail).map (b :: ·) else none
    else (unstuff rest).map (b :: ·)

theorem unstuff_stuff (xs : Bytes) : unstuff (stuff xs) = some xs := by
  induction xs with
  | nil => rfl
  | cons b bs ih =>
    by_cases h : b = 255
    · subst b; simp [stuff, unstuff, ih]
    · rw [stuff, if_neg h]
      cases e : stuff bs <;> rw [unstuff, if_neg h, ← e, ih] <;> rfl

/-- Causal differential coding, including a history-based scan predictor.
    The two sides must agree on the initial state and transition. -/
structure Predictor (σ : Type) where
  guess : σ → Int
  next : σ → Int → σ

variable {σ : Type}
def delta (p : Predictor σ) (s : σ) : List Int → List Nat
  | [] => []
  | x :: xs => Bits.zig (x - p.guess s) :: delta p (p.next s x) xs

def integrate (p : Predictor σ) (s : σ) : List Nat → List Int
  | [] => []
  | v :: vs =>
    let x := p.guess s + Bits.unzig v
    x :: integrate p (p.next s x) vs

theorem integrate_delta (p : Predictor σ) (s : σ) (xs : List Int) :
    integrate p s (delta p s xs) = xs := by
  induction xs generalizing s with
  | nil => rfl
  | cons x xs ih =>
    have add : p.guess s + (x - p.guess s) = x := by omega
    simp only [delta, integrate, Bits.unzig_zig, add, ih]
end Rawfold.Scan
