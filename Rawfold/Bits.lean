import Std

/-! Two bounded, most-significant-bit-first codes used inside the CR3 paths.
All inversion theorems preserve an *arbitrary* unread suffix. -/
namespace Rawfold.Bits
abbrev Stream := List Bool

def fixed : Nat → Nat → Stream
  | 0, _ => []
  | n+1, x => fixed n (x / 2) ++ [decide (x % 2 = 1)]

def getFixed : Nat → Stream → Option (Nat × Stream)
  | 0, bs => some (0,bs)
  | n+1, bs => do
    let (hi, b :: rest) ← getFixed n bs | none
    return (2 * hi + b.toNat,rest)

theorem get_fixed (n x : Nat) (bs : Stream) (h : x < 2^n) :
    getFixed n (fixed n x ++ bs) = some (x,bs) := by
  induction n generalizing x bs with
  | zero =>
    have : x = 0 := by simpa using h
    subst x
    rfl
  | succ n ih =>
    rw [Nat.pow_succ] at h
    have small : x / 2 < 2^n := by omega
    have bit : 2 * (x / 2) + (decide (x % 2 = 1)).toNat = x := by
      by_cases hx : x % 2 = 1 <;> simp [hx] <;> omega
    simp [fixed, List.append_assoc, getFixed, ih _ _ small, bit]

/-- Repeat b, then !b, omitting the terminator at saturation. -/
def unary (b : Bool) : Nat → Nat → Stream
  | 0, _ => []
  | _+1, 0 => [!b]
  | k+1, n+1 => b :: unary b k n

def getUnary (b : Bool) : Nat → Stream → Option (Nat × Stream)
  | 0, xs => some (0,xs)
  | _+1, [] => none
  | k+1, v :: xs =>
    if b = v then (getUnary b k xs).map (fun t => (t.1+1,t.2))
    else some (0,xs)

theorem get_unary (b : Bool) (cap n : Nat) (xs : Stream) (h : n ≤ cap) :
    getUnary b cap (unary b cap n ++ xs) = some (n,xs) := by
  induction cap generalizing n with
  | zero => have : n = 0 := by omega
            subst n; rfl
  | succ k ih =>
    cases n with
    | zero => cases b <;> rfl
    | succ n => simp [unary, getUnary, ih n (by omega)]

/-- cr3_bits.hpp: 41 zeroes and a one signal a full 21-bit escape. -/
def rice (k x : Nat) : Stream :=
  let q := x / 2^k
  if q < 41 then unary false 42 q ++ fixed k (x % 2^k)
  else unary false 42 41 ++ fixed 21 x

def getRice (k : Nat) (xs : Stream) : Option (Nat × Stream) := do
  let (q,tail) ← getUnary false 42 xs
  if q < 41 then
    let (low,rest) ← getFixed k tail
    return (2^k * q + low,rest)
  else
    if q ≠ 41 then none else
    let (x,rest) ← getFixed 21 tail
    if x / 2^k < 41 then none else some (x,rest)

theorem get_rice (k x : Nat) (xs : Stream) (h : x < 2^21) :
    getRice k (rice k x ++ xs) = some (x,xs) := by
  have pos : 0 < 2^k := Nat.pow_pos (by decide)
  by_cases lt : x / 2^k < 41
  · have hq : x / 2^k ≤ 42 := by omega
    simp only [rice, if_pos lt, getRice, List.append_assoc, get_unary _ _ _ _ hq]
    simp [lt, get_fixed _ _ _ (Nat.mod_lt x pos), Nat.div_add_mod]
  · rw [rice]
    simp only [if_neg lt, getRice, List.append_assoc, get_unary _ 42 41 _ (by decide)]
    simp [get_fixed 21 x xs h,lt]

def zig (d : Int) : Nat := if d < 0 then (-2*d-1).toNat else (2*d).toNat

def unzig (v : Nat) : Int := if v % 2 = 1 then -((v / 2 : Nat) : Int) - 1 else (v / 2 : Nat)

theorem unzig_zig (d : Int) : unzig (zig d) = d := by
  unfold zig unzig
  split <;> split <;> omega

end Rawfold.Bits
