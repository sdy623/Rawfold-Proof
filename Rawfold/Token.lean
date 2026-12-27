import Rawfold.Bits
import Rawfold.Rans

namespace Rawfold.Token
open Rans

/-- codec.hpp: token = high part + 8 * number of bypass bits. -/
def width (v : Nat) := v.log2 - 3
def token (v : Nat) := v / 2^width v + 8 * width v
def low (v : Nat) := v % 2^width v
def lowBits (t : Nat) := if t < 16 then 0 else t / 8 - 1
def join (t l : Nat) := (t - 8 * lowBits t) * 2^lowBits t + l

theorem split_bounds (v : Nat) (h : v < 32768) :
    width v ≤ 11 ∧ token v < 104 ∧ lowBits (token v) = width v := by
  by_cases zero : v = 0
  · subst v; decide
  have klt : v.log2 < 15 := (Nat.log2_lt zero).2 h
  have upper := Nat.lt_log2_self (n := v)
  have lower := Nat.log2_self_le zero
  by_cases sm : v.log2 < 4
  · have hv : v < 16 := (Nat.log2_lt zero).1 sm
    have k : width v = 0 := by unfold width; omega
    simp [token, lowBits, k, hv]
    omega
  · have eq : v.log2 = width v + 3 := by unfold width; omega
    rw [eq, Nat.pow_add] at lower
    rw [eq, Nat.pow_succ, Nat.pow_add] at upper
    have pos : 0 < 2^width v := Nat.pow_pos (by decide)
    have a : 8 ≤ v / 2^width v := (Nat.le_div_iff_mul_le pos).2 (by omega)
    have b : v / 2^width v < 16 := (Nat.div_lt_iff_lt_mul pos).2 (by omega)
    unfold lowBits token
    split <;> omega

theorem join_split (v : Nat) (h : v < 32768) : join (token v) (low v) = v := by
  unfold join
  rw [(split_bounds v h).2.2]
  unfold token low
  rw [Nat.add_sub_cancel, Nat.mul_comm, Nat.div_add_mod]

def bypassFreq (k : Nat) := 4096 / 2^k

private theorem scale (k : Nat) (h : k ≤ 11) : bypassFreq k * 2^k = 4096 := by
  have eq : 2^(12-k) * 2^k = 4096 := by
    rw [← Nat.pow_add, Nat.sub_add_cancel (by omega : k ≤ 12)]
  have p : 0 < 2^k := Nat.pow_pos (by decide)
  unfold bypassFreq
  rw [← eq, Nat.mul_div_cancel _ p]

def putLow (k l : Nat) (t : State) : State :=
  let u := shrink (bypassFreq k) t
  ⟨u.x * 2^k + l, u.buf⟩

def getLow (k : Nat) (t : State) : Nat × State :=
  (t.x % 2^k, refill ⟨t.x / 2^k, t.buf⟩)

private def lowSlot (k : Nat) (h : k ≤ 11) : Slot :=
  ⟨0, bypassFreq k, by
    have eq := scale k h
    apply Nat.pos_of_ne_zero
    intro neg
    rw [neg, Nat.zero_mul] at eq
    contradiction, by simp only [Nat.zero_add]; exact Nat.div_le_self _ _⟩

private theorem low_bounds (y k l : Nat) (hk : k ≤ 11) (hl : l < 2^k)
    (a : bypassFreq k * 2048 ≤ y) (b : y < bypassFreq k * 524288) :
    8388608 ≤ y * 2^k + l ∧ y * 2^k + l < 2147483648 := by
  have lo := Nat.mul_le_mul_right (2^k) a
  have hi := Nat.mul_le_mul_right (2^k) (Nat.succ_le_of_lt b)
  rw [Nat.mul_right_comm, scale k hk] at lo
  rw [Nat.succ_mul, Nat.mul_right_comm (bypassFreq k), scale k hk] at hi
  omega

theorem low_normal (k l : Nat) (hk : k ≤ 11) (hl : l < 2^k)
    (t : State) (h : Normal t) : Normal (putLow k l t) := by
  have hlh := shrink_bounds (lowSlot k hk) t h
  simp only [lowSlot] at hlh
  exact low_bounds _ k l hk hl hlh.1 hlh.2

private theorem getLow_aux (k l : Nat) (hl : l < 2^k) (u : State) :
    getLow k ⟨u.x * 2^k + l, u.buf⟩ = (l, refill u) := by
  have p : 0 < 2^k := Nat.pow_pos (by decide)
  simp only [getLow, Nat.add_comm (u.x * _), Nat.add_mul_mod_self_right,
    Nat.mod_eq_of_lt hl, Nat.add_mul_div_right _ _ p, Nat.div_eq_of_lt hl, Nat.zero_add]

theorem getLow_putLow (k l : Nat) (hk : k ≤ 11) (hl : l < 2^k)
    (t : State) (h : Normal t) : getLow k (putLow k l t) = (l,t) := by
  unfold putLow
  rw [getLow_aux k l hl]
  have refillEq := refill_shrink (lowSlot k hk) t h
  simp only [lowSlot] at refillEq
  rw [refillEq]

/-- A transmitted table consists of a slot and a reverse lookup. Only the
    emitted token must have a positive slot. Zero-frequency entries are unused. -/
def pushValue (s : Slot) (v : Nat) (t : State) :=
  push s (putLow (width v) (low v) t)

def popValue (lookup : Nat → Nat × Slot) (t : State) : Nat × State :=
  let picked := lookup (t.x % 4096)
  let tail := getLow (lowBits picked.1) (pop picked.2 t)
  (join picked.1 tail.1, tail.2)

theorem value_roundTrip (s : Slot) (lookup : Nat → Nat × Slot)
    (v : Nat) (hv : v < 32768) (t : State) (h : Normal t)
    (table : ∀ i, s.start ≤ i → i < s.start + s.freq → lookup i = (token v,s)) :
    popValue lookup (pushValue s v t) = (v,t) := by
  have hk := (split_bounds v hv).1
  have hl : low v < 2^width v := Nat.mod_lt _ (Nat.pow_pos (by decide))
  have normal := low_normal _ _ hk hl t h
  have hit := push_slot s (putLow (width v) (low v) t)
  simp only [popValue, pushValue, table _ hit.1 hit.2, pop_push _ _ normal,
    (split_bounds v hv).2.2, getLow_putLow _ _ hk hl t h, join_split _ hv]

end Rawfold.Token
