import Rawfold.Scan
import Rawfold.Binary

namespace Rawfold.Static
open Rans Token

/-- Contexts with zero mass for a token are allowed, but the encoder cannot
    emit such a token. Agreement is a local finite table condition. -/
structure Table where
  slot : Nat → Option Slot
  lookup : Nat → Nat × Slot
  agrees : ∀ tok s, slot tok = some s →
    ∀ i, s.start ≤ i → i < s.start + s.freq → lookup i = (tok,s)

structure Model (σ : Type) where
  table : σ → Table
  next : σ → Nat → σ

variable {σ τ : Type}
def encode (m : Model σ) (s : σ) : List Nat → Option State
  | [] => some initial
  | v :: vs => do
    if 32768 ≤ v then none else
    let sym ← (m.table s).slot (token v)
    let r ← encode m (m.next s v) vs
    return pushValue sym v r

def decode (m : Model σ) (s : σ) (st : State) : Nat → List Nat × State
  | 0 => ([], st)
  | n+1 =>
    let v := popValue (m.table s).lookup st
    let tail := decode m (m.next s v.1) v.2 n
    (v.1 :: tail.1,tail.2)

theorem decode_encode (m : Model σ) (s : σ) (vs : List Nat) (st : State)
    (ok : encode m s vs = some st) : Normal st ∧ decode m s st vs.length = (vs, initial) := by
  induction vs generalizing s st with
  | nil =>
    simp [encode] at ok
    subst st
    exact ⟨by unfold Normal initial; decide, rfl⟩
  | cons v vs ih =>
    by_cases large : 32768 ≤ v
    · simp [encode, large] at ok
    cases sym : (m.table s).slot (token v) with
    | none => simp [encode, large, sym] at ok
    | some slot =>
      cases tail : encode m (m.next s v) vs with
      | none => simp [encode, large, sym, tail] at ok
      | some t =>
        simp [encode, large, sym, tail] at ok
        subst st
        have h := ih _ _ tail
        have hv := Nat.lt_of_not_ge large
        have step := value_roundTrip slot _ v hv t h.1 ((m.table s).agrees _ _ sym)
        have hl : low v < 2^width v := Nat.mod_lt _ (Nat.pow_pos (by decide))
        constructor
        · exact push_normal _ _ (low_normal _ _ (split_bounds v hv).1 hl t h.1)
        · simp only [List.length_cons, decode, step, h.2]

def pack (p : Scan.Predictor τ) (u : τ) (m : Model σ) (s : σ) (xs : List Int) :=
  (encode m s (Scan.delta p u xs)).map wire

def unpack (p : Scan.Predictor τ) (u : τ) (m : Model σ) (s : σ)
    (n : Nat) (bs : Bytes) : Option (List Int) := do
  let st ← unwire bs
  let v := decode m s st n
  if v.2 = initial then some (Scan.integrate p u v.1) else none

theorem band_roundTrip (p : Scan.Predictor τ) (u : τ) (m : Model σ) (s : σ)
    (xs : List Int) (bs : Bytes) (ok : pack p u m s xs = some bs) :
    unpack p u m s xs.length bs = some xs := by
  have length (ys : List Int) (i : τ) : (Scan.delta p i ys).length = ys.length := by
    induction ys generalizing i with
    | nil => rfl
    | cons y ys ih => simp [Scan.delta, ih]
  cases enc : encode m s (Scan.delta p u xs) with
  | none => simp [pack, enc] at ok
  | some st =>
    simp [pack, enc] at ok
    subst bs
    have h := decode_encode _ _ _ _ enc
    rw [length] at h
    simp [unpack, unwire_wire _ h.1, h.2, Scan.integrate_delta]

end Rawfold.Static
