import Std

/-! Byte rANS as used by Rawfold Build 18. The stack lists the next byte first;
    the disk order is reversed only at the serialization boundary. -/
namespace Rawfold

abbrev Byte := Fin 256
abbrev Bytes := List Byte
def byte (x : Nat) : Byte := ⟨x % 256, Nat.mod_lt _ (by decide)⟩

namespace Rans
local notation "L" => (8388608 : Nat)
local notation "M" => (4096 : Nat)

structure State where
  x : Nat
  buf : Bytes
  deriving Repr, DecidableEq

def initial : State := ⟨L, []⟩
def Normal (t : State) : Prop := L ≤ t.x ∧ t.x < 256 * L

structure Slot where
  start : Nat
  freq : Nat
  pos : 0 < freq
  bound : start + freq ≤ M

def spill (t : State) : State := ⟨t.x / 256, byte t.x :: t.buf⟩
def pull (t : State) : State :=
  if t.x < L then
    match t.buf with
    | [] => t
    | b :: bs => ⟨t.x * 256 + b.val, bs⟩
  else t

def shrink (f : Nat) (t : State) : State :=
  if t.x < f * 524288 then t
  else if (spill t).x < f * 524288 then spill t
  else spill (spill t)

def refill (t : State) : State := pull (pull t)

theorem pull_spill (t : State) (h : t.x < 256 * L) : pull (spill t) = t := by
  have h' : t.x / 256 < L := by omega
  have back : t.x / 256 * 256 + t.x % 256 = t.x := by omega
  simp [pull, spill, byte, h', back]

theorem refill_shrink (s : Slot) (t : State) (h : Normal t) :
    refill (shrink s.freq t) = t := by
  have hi := h.2
  have lo := h.1
  have same : pull t = t := by simp [pull, Nat.not_lt.mpr lo]
  have small : (spill t).x < 256 * L := by simp only [spill]; omega
  unfold shrink refill
  split
  · rw [same, same]
  · split
    · rw [pull_spill _ hi, same]
    · rw [pull_spill _ small, pull_spill _ hi]

theorem shrink_bounds (s : Slot) (t : State) (h : Normal t) :
    let y := (shrink s.freq t).x
    s.freq * 2048 ≤ y ∧ y < s.freq * 524288 := by
  have pos := s.pos
  have bound := s.bound
  unfold Normal at h
  simp only [shrink, spill]
  split
  · omega
  · split <;> dsimp <;> omega

def push (s : Slot) (t : State) : State :=
  let u := shrink s.freq t
  ⟨(u.x / s.freq) * M + (u.x % s.freq + s.start), u.buf⟩

def pop (s : Slot) (t : State) : State :=
  refill ⟨(t.x / M) * s.freq + (t.x % M - s.start), t.buf⟩

theorem push_normal (s : Slot) (t : State) (h : Normal t) : Normal (push s t) := by
  let y := (shrink s.freq t).x
  have b := shrink_bounds s t h
  have lo : 2048 ≤ y / s.freq := (Nat.le_div_iff_mul_le s.pos).2 (by
    rw [Nat.mul_comm]; exact b.1)
  have hi : y / s.freq < 524288 := (Nat.div_lt_iff_lt_mul s.pos).2 (by
    rw [Nat.mul_comm]; exact b.2)
  have r := Nat.mod_lt y s.pos
  have bound := s.bound
  change L ≤ y / s.freq * M + (y % s.freq + s.start) ∧
    y / s.freq * M + (y % s.freq + s.start) < 256 * L
  omega

theorem push_slot (s : Slot) (t : State) :
    s.start ≤ (push s t).x % M ∧ (push s t).x % M < s.start + s.freq := by
  have r := Nat.mod_lt (shrink s.freq t).x s.pos
  have bound := s.bound
  simp only [push]
  omega

private theorem uncode (x : Nat) (s : Slot) :
    let z := x / s.freq * 4096 + (x % s.freq + s.start)
    z / 4096 * s.freq + (z % 4096 - s.start) = x := by
  have h := Nat.mod_lt x s.pos
  have b := s.bound
  have d : (x / s.freq * 4096 + (x % s.freq + s.start)) / 4096 = x / s.freq := by omega
  have r : (x / s.freq * 4096 + (x % s.freq + s.start)) % 4096 - s.start = x % s.freq := by omega
  dsimp only
  rw [d, r, Nat.mul_comm]
  exact Nat.div_add_mod x s.freq

private theorem pop_aux (s : Slot) (u : State) :
    pop s ⟨u.x / s.freq * M + (u.x % s.freq + s.start), u.buf⟩ = refill u := by
  cases u with
  | mk x bs => exact congrArg (fun y => refill ⟨y,bs⟩) (uncode x s)

theorem pop_push (s : Slot) (t : State) (h : Normal t) :
    pop s (push s t) = t := by
  exact (pop_aux s (shrink s.freq t)).trans (refill_shrink s t h)

end Rans
end Rawfold
