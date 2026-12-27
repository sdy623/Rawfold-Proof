import Rawfold.Scan

/-! The *fixed* 5D Mark III lossless JPEG table in canon::hdr. Both
components have this table. Not a claim about arbitrary JPEG tables. -/
namespace Rawfold.Sof3
open Bits Scan

def code : Nat → Stream
  | 0 => [true, true, true, false, false]
  | 1 => [true, true, true, true, true, false]
  | 2 => [true, true, true, true, false]
  | 3 => [true, true, false, false]
  | 4 => [false, true, false]
  | 5 => [true, false, false]
  | 6 => [false, false]
  | 7 => [true, false, true]
  | 8 => [false, true, true]
  | 9 => [true, true, false, true]
  | 10 => [true, true, true, false, true]
  | 11 => [true, true, true, true, true, true, true, false]
  | 12 => [true, true, true, true, true, true, false]
  | 13 => [true, true, true, true, true, true, true, true, false]
  | 14 => [true, true, true, true, true, true, true, true, true, false]
  | _ => []

def parse : Stream → Option (Nat × Stream)
  | true :: true :: true :: false :: false :: tail => some (0,tail)
  | true :: true :: true :: true :: true :: false :: tail => some (1,tail)
  | true :: true :: true :: true :: false :: tail => some (2,tail)
  | true :: true :: false :: false :: tail => some (3,tail)
  | false :: true :: false :: tail => some (4,tail)
  | true :: false :: false :: tail => some (5,tail)
  | false :: false :: tail => some (6,tail)
  | true :: false :: true :: tail => some (7,tail)
  | false :: true :: true :: tail => some (8,tail)
  | true :: true :: false :: true :: tail => some (9,tail)
  | true :: true :: true :: false :: true :: tail => some (10,tail)
  | true :: true :: true :: true :: true :: true :: true :: false :: tail => some (11,tail)
  | true :: true :: true :: true :: true :: true :: false :: tail => some (12,tail)
  | true :: true :: true :: true :: true :: true :: true :: true :: false :: tail => some (13,tail)
  | true :: true :: true :: true :: true :: true :: true :: true :: true :: false :: tail => some (14,tail)
  | _ => none

theorem parse_code (n : Nat) (tail : Stream) (h : n < 15) :
    parse (code n ++ tail) = some (n,tail) := by
  have cases15 : n = 0 ∨ n = 1 ∨ n = 2 ∨ n = 3 ∨ n = 4 ∨ n = 5 ∨ n = 6 ∨ n = 7 ∨ n = 8 ∨ n = 9 ∨ n = 10 ∨ n = 11 ∨ n = 12 ∨ n = 13 ∨ n = 14 := by omega
  rcases cases15 with rfl|rfl|rfl|rfl|rfl|rfl|rfl|rfl|rfl|rfl|rfl|rfl|rfl|rfl|rfl <;> rfl

def putDiff (d : Int) : Stream := code (category d) ++ fixed (category d) (amplitude d)

def getDiff (bs : Stream) : Option (Int × Stream) := do
  let (n,tail) ← parse bs
  let (a,rest) ← getFixed n tail
  return (extend n a,rest)

theorem amplitude_fits (d : Int) : amplitude d < 2^category d := by
  by_cases hz : d = 0
  · subst d; decide
  have h := Nat.lt_log2_self (n := d.natAbs)
  simp only [amplitude, category, if_neg hz]
  split <;> omega

theorem get_put (d : Int) (suffix : Stream) (h : category d < 15) :
    getDiff (putDiff d ++ suffix) = some (d,suffix) := by
  simp [getDiff, putDiff, List.append_assoc, parse_code _ _ h,
    get_fixed _ _ _ (amplitude_fits d), extend_amplitude]

variable {σ : Type}
def encode (p : Predictor σ) (s : σ) : List Int → Stream
  | [] => []
  | x :: xs => putDiff (x - p.guess s) ++ encode p (p.next s x) xs

def decode (p : Predictor σ) (s : σ) : Nat → Stream → Option (List Int × Stream)
  | 0, bs => some ([],bs)
  | n+1, bs => do
    let (d,tail) ← getDiff bs
    let x := p.guess s + d
    let (xs,rest) ← decode p (p.next s x) n tail
    return (x :: xs,rest)

theorem scan_roundTrip (p : Predictor σ) (s : σ) (xs : List Int) (pad : Stream)
    (hp : ∀ q, 0 ≤ p.guess q ∧ p.guess q < 16384)
    (hx : ∀ x ∈ xs, 0 ≤ x ∧ x < 16384) :
    decode p s xs.length (encode p s xs ++ pad) = some (xs,pad) := by
  induction xs generalizing s with
  | nil => rfl
  | cons x xs ih =>
    have bound : category (x - p.guess s) < 15 :=
      Nat.lt_succ_of_le (category_fits x _ (hx x (by simp)) (hp s)).1
    have back : p.guess s + (x - p.guess s) = x := by omega
    have tail := ih (p.next s x) (fun y hy => hx y (by simp [hy]))
    simp [encode, decode, List.append_assoc, get_put _ _ bound, back, tail]

end Rawfold.Sof3
