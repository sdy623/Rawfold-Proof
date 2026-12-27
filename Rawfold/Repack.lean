import Rawfold.Sof3
import Rawfold.Static
import Rawfold.Plane

/-! Successful parsing suffices. We prove the *other* direction of each
    syntax lemma here, so the input need not be assumed to have been
    produced by our encoder. No compare-and-accept oracle is used. -/
namespace Rawfold.Repack
open Bits Scan Sof3

theorem fixed_get (n : Nat) (bs : Stream) (a : Nat) (rest : Stream)
    (ok : getFixed n bs = some (a,rest)) : a < 2^n ∧ fixed n a ++ rest = bs := by
  induction n generalizing a rest with
  | zero =>
    simp [getFixed] at ok
    obtain ⟨rfl,rfl⟩ := ok
    simp [fixed]
  | succ n ih =>
    cases q : getFixed n bs with
    | none => simp [getFixed,q] at ok
    | some result =>
      rcases result with ⟨hi, _ | ⟨b,more⟩⟩
      · simp [getFixed,q] at ok
      obtain ⟨bound,back⟩ := ih _ _ q
      simp [getFixed,q] at ok
      obtain ⟨rfl,rfl⟩ := ok
      rw [Nat.pow_succ]
      have div : (2*hi + b.toNat) / 2 = hi := by cases b <;> simp <;> omega
      have bit : decide ((2*hi + b.toNat) % 2 = 1) = b := by cases b <;> simp <;> omega
      exact ⟨by cases b <;> simp <;> omega, by rw [fixed,div,bit,List.append_assoc]; exact back⟩

theorem stuff_unstuff (xs ys : Bytes) (ok : unstuff xs = some ys) : stuff ys = xs := by
  match xs with
  | [] => simp [unstuff] at ok; subst ys; rfl
  | b :: rest =>
    by_cases h : b = 255
    · subst b
      match rest with
      | [] => simp [unstuff] at ok
      | c :: more =>
        by_cases z : c = 0
        · subst c
          cases q : unstuff more with
          | none => simp [unstuff,q] at ok
          | some zs =>
            simp [unstuff,q] at ok
            subst ys
            simp [stuff,stuff_unstuff more zs q]
        · simp [unstuff,z] at ok
    · rw [unstuff.eq_def] at ok
      simp only [if_neg h] at ok
      cases q : unstuff rest with
      | none => simp [q] at ok
      | some zs =>
        simp [q] at ok
        subst ys
        simp [stuff,h,stuff_unstuff rest zs q]

theorem code_parse (bs : Stream) (n : Nat) (tail : Stream)
    (ok : parse bs = some (n,tail)) : code n ++ tail = bs := by
  unfold parse at ok
  split at ok <;> simp at ok <;> obtain ⟨rfl,rfl⟩ := ok <;> rfl

private theorem category_of_bounds (d : Int) (k : Nat)
    (lo : 2^k ≤ d.natAbs) (hi : d.natAbs < 2^(k+1)) : category d = k+1 := by
  have pos := Nat.pow_pos (n := k) (a := 2) (by decide)
  have nz : d.natAbs ≠ 0 := by omega
  have lb : ¬ d.natAbs.log2 < k := fun lt => Nat.not_lt_of_ge lo ((Nat.log2_lt nz).1 lt)
  have ub := (Nat.log2_lt nz).2 hi
  simp [category, show d ≠ 0 by omega,show d.natAbs.log2 = k by omega]

theorem amplitude_extend (n a : Nat) (h : a < 2^n) :
    category (extend n a) = n ∧ amplitude (extend n a) = a := by
  cases n with
  | zero => have : a = 0 := by simpa using h
            subst a; decide
  | succ k =>
    have pos := Nat.pow_pos (n := k) (a := 2) (by decide)
    rw [Nat.pow_succ] at h
    rw [extend]
    split
    · have c := category_of_bounds ((a : Int) - ((2^(k+1)-1 : Nat) : Int)) k
        (by rw [Nat.pow_succ]; omega) (by rw [Nat.pow_succ]; omega)
      refine ⟨c, ?_⟩
      unfold amplitude
      rw [c, Nat.pow_succ]
      split <;> omega
    · have c := category_of_bounds (a : Int) k (by omega) (by rw [Nat.pow_succ]; omega)
      exact ⟨c, by simp [amplitude,show ¬(a : Int) < 0 by omega]⟩

theorem put_get (bs : Stream) (d : Int) (tail : Stream)
    (ok : getDiff bs = some (d,tail)) : putDiff d ++ tail = bs := by
  cases q : parse bs with
  | none => simp [getDiff,q] at ok
  | some p =>
    obtain ⟨n,more⟩ := p
    cases k : getFixed n more with
    | none => simp [getDiff,q,k] at ok
    | some pair =>
      obtain ⟨a,rest⟩ := pair
      simp [getDiff,q,k] at ok
      obtain ⟨rfl,rfl⟩ := ok
      have hit := fixed_get _ _ _ _ k
      obtain ⟨c,v⟩ := amplitude_extend _ _ hit.1
      simp only [putDiff,c,v,List.append_assoc,hit.2,code_parse _ _ _ q]

variable {σ τ υ : Type}
theorem scan_reemit (p : Predictor σ) (s : σ) (n : Nat) (bs : Stream)
    (xs : List Int) (tail : Stream) (ok : decode p s n bs = some (xs,tail)) :
    xs.length = n ∧ encode p s xs ++ tail = bs := by
  induction n generalizing s bs xs with
  | zero =>
    simp [decode] at ok
    obtain ⟨rfl,rfl⟩ := ok
    simp [encode]
  | succ n ih =>
    cases q : getDiff bs with
    | none => simp [decode,q] at ok
    | some pair =>
      obtain ⟨d,more⟩ := pair
      cases k : decode p (p.next s (p.guess s + d)) n more with
      | none => simp [decode,q,k] at ok
      | some result =>
        obtain ⟨ys,rest⟩ := result
        simp [decode,q,k] at ok
        obtain ⟨rfl,rfl⟩ := ok
        obtain ⟨len,back⟩ := ih _ _ _ k
        simp [encode,len,List.append_assoc,back,show p.guess s + d - p.guess s = d by omega,put_get _ _ _ q]

/-- Bytes before stuffing are expanded in most-significant-bit-first order. -/
def expand : Bytes → Stream
  | [] => []
  | b :: rest => fixed 8 b.val ++ expand rest

def collect : Nat → Stream → Option Bytes
  | 0, bs => if bs.isEmpty then some [] else none
  | n+1, bs => do
    let (a,tail) ← getFixed 8 bs
    return byte a :: (← collect n tail)

theorem collect_expand (raw : Bytes) : collect ((expand raw).length / 8) (expand raw) = some raw := by
  have len (xs : Bytes) : (expand xs).length = 8 * xs.length := by
    induction xs with
    | nil => rfl
    | cons b more ih =>
      simp only [expand,List.length_append,Coeff.emitted_length,ih,List.length_cons]
      omega
  rw [len,Nat.mul_div_cancel_left _ (by decide : 0 < 8)]
  induction raw with
  | nil => rfl
  | cons b rest ih =>
    have bb : byte b.val = b := Fin.ext (Nat.mod_eq_of_lt b.isLt)
    simp only [expand,List.length_cons,collect,get_fixed 8 _ _ b.isLt]
    simp [bb,ih]

/-- Parsed fields, not a claim about the C++ outer record serialization.
    Neither the input scan nor the decoded sample list is stored. -/
structure Packet where
  prefixBytes : Bytes
  suffixBytes : Bytes
  pad : Stream
  payload : Bytes
  deriving Repr, DecidableEq

structure Profile (σ τ υ : Type) where
  count : Nat
  camera : Predictor σ
  start : σ
  residual : Predictor τ
  seed : τ
  model : Static.Model υ
  context : υ

def transcode (p : Profile σ τ υ) (before scan after : Bytes) : Option Packet := do
  let raw ← unstuff scan
  let (xs,pad) ← decode p.camera p.start p.count (expand raw)
  if pad.length ≥ 8 || !xs.all (fun x => decide (0 ≤ x ∧ x < 16384)) then none else
    let body ← Static.pack p.residual p.seed p.model p.context xs
    return ⟨before,after,pad,body⟩

def restore (p : Profile σ τ υ) (a : Packet) : Option Bytes := do
  let xs ← Static.unpack p.residual p.seed p.model p.context p.count a.payload
  let bs := encode p.camera p.start xs ++ a.pad
  let raw ← collect (bs.length / 8) bs
  return a.prefixBytes ++ stuff raw ++ a.suffixBytes

/-- The input scan is universally quantified, not defined to be the output
    of a reference encoder. No assumption about comparing the restored file. -/
theorem file_exact (p : Profile σ τ υ) (before scan after : Bytes) (a : Packet)
    (ok : transcode p before scan after = some a) :
    restore p a = some (before ++ scan ++ after) := by
  cases h : unstuff scan with
  | none => simp [transcode,h] at ok
  | some raw =>
    cases q : decode p.camera p.start p.count (expand raw) with
    | none => simp [transcode,h,q] at ok
    | some pair =>
      obtain ⟨xs,pad⟩ := pair
      have parsed := scan_reemit _ _ _ _ _ _ q
      cases k : Static.pack p.residual p.seed p.model p.context xs with
      | none => simp [transcode,h,q,k] at ok
      | some body =>
        have back := Static.band_roundTrip _ _ _ _ _ _ k
        rw [parsed.1] at back
        simp [transcode,h,q,k] at ok
        obtain ⟨_,rfl⟩ := ok
        simp [restore,back,parsed.2,collect_expand,stuff_unstuff _ _ h,-List.length_append]

theorem unique_input (p : Profile σ τ υ) (b c d e f g : Bytes) (a : Packet)
    (one : transcode p b c d = some a) (two : transcode p e f g = some a) :
    b ++ c ++ d = e ++ f ++ g :=
  Option.some.inj ((file_exact _ _ _ _ _ one).symm.trans (file_exact _ _ _ _ _ two))

/-- A stronger sufficient condition for existence: positive mass for all
    104 tokens, not only those actually encountered. -/
theorem static_total (p : Predictor τ) (u : τ) (m : Static.Model υ) (s : υ)
    (xs : List Int) (hx : ∀ x ∈ xs, 0 ≤ x ∧ x < 16384)
    (hp : ∀ q, 0 ≤ p.guess q ∧ p.guess q < 16384)
    (full : ∀ q t, t < 104 → ∃ slot, (m.table q).slot t = some slot) :
    ∃ st, Static.encode m s (delta p u xs) = some st := by
  induction xs generalizing s u with
  | nil => exact ⟨_,rfl⟩
  | cons x xs ih =>
    have ok := (category_fits x _ (hx x (by simp)) (hp u)).2
    obtain ⟨slot,h⟩ := full s _ (Token.split_bounds _ ok).2.1
    obtain ⟨st,tail⟩ := ih (p.next u x) (m.next s (zig (x - p.guess u)))
      (fun y hy => hx y (by simp [hy]))
    simp [delta,Static.encode,Nat.not_le_of_gt ok,h,tail]

theorem complete (p : Profile σ τ υ) (before raw after : Bytes) (xs : List Int) (pad : Stream)
    (n : xs.length = p.count) (hpad : pad.length < 8)
    (aligned : expand raw = encode p.camera p.start xs ++ pad)
    (hx : ∀ x ∈ xs, 0 ≤ x ∧ x < 16384)
    (camera : ∀ q, 0 ≤ p.camera.guess q ∧ p.camera.guess q < 16384)
    (residual : ∀ q, 0 ≤ p.residual.guess q ∧ p.residual.guess q < 16384)
    (full : ∀ q t, t < 104 → ∃ slot, (p.model.table q).slot t = some slot) :
    ∃ a, transcode p before (stuff raw) after = some a ∧
         restore p a = some (before ++ stuff raw ++ after) := by
  obtain ⟨st,hs⟩ := static_total _ p.seed _ p.context xs hx residual full
  have ok : transcode p before (stuff raw) after =
      some ⟨before,after,pad,Rans.wire st⟩ := by
    simp [transcode,unstuff_stuff,aligned,← n,scan_roundTrip _ _ _ _ camera hx,
      Nat.not_le_of_gt hpad,Static.pack,hs]
    exact hx
  exact ⟨_,ok,file_exact _ _ _ _ _ ok⟩

end Rawfold.Repack
