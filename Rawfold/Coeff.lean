import Rawfold.Bits
import Rawfold.Binary

namespace Rawfold.Coeff
open Bits

/-- cr3_coeff.hpp, including the implicit leading one and the 21-bit cap.
    Zero has no sign or mantissa. -/
def emit (d : Int) : Stream :=
  if d = 0 then [false] else
  let x := d.natAbs
  let k := x.log2
  unary true 21 (k+1) ++ fixed k (x % 2^k) ++ [decide (d < 0)]

def take (bs : Stream) : Option (Int × Stream) := do
  let (n,tail) ← getUnary true 21 bs
  match n with
  | 0 => return (0, tail)
  | k+1 =>
    let (low, sign :: rest) ← getFixed k tail | none
    let mag : Int := ((2^k + low : Nat) : Int)
    return (if sign then -mag else mag, rest)

private theorem leading (x : Nat) (h : x ≠ 0) : 2^x.log2 + x % 2^x.log2 = x := by
  have lower := Nat.log2_self_le h
  have upper := Nat.lt_log2_self (n := x)
  rw [Nat.pow_succ] at upper
  have div : x / 2^x.log2 = 1 := by
    have p : 0 < 2^x.log2 := Nat.pow_pos (by decide)
    have lo := (Nat.le_div_iff_mul_le p (x := 1) (y := x)).2 (by simpa using lower)
    have hi : x / 2^x.log2 < 2 := (Nat.div_lt_iff_lt_mul p).2 (by omega)
    omega
  have eq := Nat.div_add_mod x (2^x.log2)
  rw [div, Nat.mul_one] at eq
  exact eq

theorem take_emit (d : Int) (tail : Stream) (h : d.natAbs < 2^21) :
    take (emit d ++ tail) = some (d,tail) := by
  by_cases hz : d = 0
  · subst d; rfl
  have hpos : d.natAbs ≠ 0 := by omega
  have len : d.natAbs.log2 + 1 ≤ 21 := (Nat.log2_lt hpos).2 h
  have rem := Nat.mod_lt d.natAbs (Nat.pow_pos (n := d.natAbs.log2) (a := 2) (by decide))
  simp only [emit, if_neg hz, take, List.append_assoc, get_unary _ _ _ _ len]
  have mag : (2 : Int)^d.natAbs.log2 + (d.natAbs : Int) % 2^d.natAbs.log2 = (d.natAbs : Int) := by
    simpa using congrArg (fun n : Nat => (n : Int)) (leading _ hpos)
  by_cases hs : d < 0 <;> simp [get_fixed _ _ _ rem, hs, mag] <;> omega

/-- The half-open interval is deliberate: a residual equal to 2^21 would
    require a 22nd significance event. -/
def Valid (x : Int) : Prop := -1048576 ≤ x ∧ x < 1048576
abbrev Level := {x : Int // Valid x}

structure Predictor (σ : Type) where
  predict : σ → Level
  advance : σ → Int → σ

variable {σ τ : Type}

def events (p : Predictor σ) (s : σ) : List Int → Stream
  | [] => []
  | x :: xs => emit (x - (p.predict s).val) ++ events p (p.advance s x) xs

def recover (p : Predictor σ) (s : σ) : Nat → Stream → Option (List Int × Stream)
  | 0, bs => some ([],bs)
  | n+1, bs => do
    let (d,tail) ← take bs
    let x := (p.predict s).val + d
    let (xs,rest) ← recover p (p.advance s x) n tail
    return (x :: xs,rest)

theorem diff_fits (x : Int) (y : Level) (hx : Valid x) : (x - y.val).natAbs < 2^21 := by
  have hy := y.property
  unfold Valid at hx hy
  change (x - y.val).natAbs < 2097152
  omega

theorem recover_events (p : Predictor σ) (s : σ) (xs : List Int) (tail : Stream)
    (ok : ∀ x ∈ xs, Valid x) :
    recover p s xs.length (events p s xs ++ tail) = some (xs,tail) := by
  induction xs generalizing s with
  | nil => rfl
  | cons x xs ih =>
    have bound := diff_fits x (p.predict s) (ok x (by simp))
    have back : (p.predict s).val + (x - (p.predict s).val) = x := by omega
    have recov := ih (p.advance s x) (fun y hy => ok y (by simp [hy]))
    simp [recover, events, List.append_assoc, take_emit _ _ bound, back, recov]

/-- A proof-level single block. The pair explicitly indexes the event count;
    in the application the syntax reader drives the bit requests. -/
def pack (p : Predictor σ) (s : σ) (m : Rans.Model τ) (t : τ)
    (xs : List Int) : Nat × Bytes :=
  let bs := events p s xs
  (bs.length, Rans.pack m t bs)

def unpack (p : Predictor σ) (s : σ) (m : Rans.Model τ) (t : τ)
    (n : Nat) (block : Nat × Bytes) : Option (List Int) := do
  let bs ← Rans.unpack m t block.1 block.2
  let (xs, []) ← recover p s n bs | none
  return xs

theorem roundTrip (p : Predictor σ) (s : σ) (m : Rans.Model τ) (t : τ)
    (xs : List Int) (ok : ∀ x ∈ xs, Valid x) :
    unpack p s m t xs.length (pack p s m t xs) = some xs := by
  have recov := recover_events p s xs [] ok
  rw [List.append_nil] at recov
  simp [pack, unpack, Rans.roundTrip, recov]

end Rawfold.Coeff
