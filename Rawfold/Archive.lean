import Rawfold.Rans

/-! Ordered, disjoint holes are represented by the preceding *gap length*.
This is an abstract view of the parsed directory, not a BMFF parser. -/
namespace Rawfold.Archive

abbrev Pieces := List (Bytes × Bytes)

def original (trailer : Bytes) : Pieces → Bytes
  | [] => trailer
  | (gap,raw) :: rest => gap ++ raw ++ original trailer rest

def shell (trailer : Bytes) : Pieces → Bytes
  | [] => trailer
  | (gap,_) :: rest => gap ++ shell trailer rest

variable {α : Type}
def directory (enc : Bytes → α) (parts : Pieces) : List (Nat × α) :=
  parts.map fun (gap,raw) => (gap.length, enc raw)

def rebuild (dec : α → Option Bytes) (kept : Bytes) : List (Nat × α) → Option Bytes
  | [] => some kept
  | (n,payload) :: more =>
    if n > kept.length then none else do
      let raw ← dec payload
      let tail ← rebuild dec (kept.drop n) more
      return kept.take n ++ raw ++ tail

theorem rebuild_exact (enc : Bytes → α) (dec : α → Option Bytes) (parts : Pieces)
    (trailer : Bytes) (localOK : ∀ part ∈ parts, dec (enc part.2) = some part.2) :
    rebuild dec (shell trailer parts) (directory enc parts) = some (original trailer parts) := by
  induction parts with
  | nil => rfl
  | cons head rest ih =>
    obtain ⟨gap,raw⟩ := head
    have hit : dec (enc raw) = some raw := localOK (gap,raw) (by simp)
    have tail := ih (fun part hp => localOK part (by simp [hp]))
    simp only [directory] at tail
    simp [shell, original, directory, rebuild, hit, tail]

/-- For exact camera syntax re-emission, a good decoded image alone is not
    enough. Either regenerate every byte, or decline that representation. -/
def canonical (enc : Bytes → α) (dec : α → Option Bytes) (parts : Pieces)
    (trailer : Bytes) : Option (Bytes × List (Nat × α)) :=
  if parts.all (fun p => decide (dec (enc p.2) = some p.2)) then
    some (shell trailer parts, directory enc parts)
  else none

theorem canonical_exact (enc : Bytes → α) (dec : α → Option Bytes) (parts : Pieces)
    (trailer : Bytes) (out : Bytes × List (Nat × α))
    (accepted : canonical enc dec parts trailer = some out) :
    rebuild dec out.1 out.2 = some (original trailer parts) := by
  unfold canonical at accepted
  split at accepted
  next h =>
    have localOK : ∀ part ∈ parts, dec (enc part.2) = some part.2 := by simpa using h
    cases accepted
    exact rebuild_exact enc dec parts trailer localOK
  next => contradiction

/-- Equality of the files/fields the application compares. Access time, ACLs,
    paths and arbitrary extra streams are deliberately not part of this type. -/
structure File where
  data : Bytes
  created : Nat
  modified : Nat
  attrs : Nat
  deriving DecidableEq

structure Observed where
  raw : File
  sidecars : List File
  deriving DecidableEq

abbrev Decoder := Bytes → Option Observed

/-- An abstract publication gate. A digest, if also checked, is redundant
    for the implication below; no property of a hash function is assumed. -/
def publish (decode : Decoder) (x : Observed) (candidate : Bytes) : Option Bytes :=
  if decode candidate = some x then some candidate else none

theorem publish_sound (decode : Decoder) (x : Observed) (candidate a : Bytes)
    (ok : publish decode x candidate = some a) :
    a = candidate ∧ decode a = some x := by
  unfold publish at ok
  split at ok
  next h => cases ok; exact ⟨rfl,h⟩
  next => contradiction

theorem later_restore (check later : Decoder) (x : Observed) (candidate a disk : Bytes)
    (ok : publish check x candidate = some a) (unchanged : disk = a)
    (compatible : later a = check a) : later disk = some x := by
  rw [unchanged, compatible, (publish_sound check x candidate a ok).2]

theorem unique_origin (decode : Decoder) (x y : Observed) (first second a : Bytes)
    (hx : publish decode x first = some a) (hy : publish decode y second = some a) :
    x = y := by
  exact Option.some.inj ((publish_sound _ _ _ _ hx).2.symm.trans (publish_sound _ _ _ _ hy).2)
end Rawfold.Archive
