import Rawfold.Plane

/-! A complete inner payload for bounded binary rANS: cut a causal event
    sequence, reset only the rANS state, serialize each length as u32 LE.
    Decoding uses the length of the byte string for fuel, not a side channel. -/
namespace Rawfold.Chunked
open Rans

def cut : List Bool → List (List Bool)
  | [] => []
  | b :: bs => (b :: bs.take 262143) :: cut (bs.drop 262143)
termination_by bs => bs.length
decreasing_by simp; omega

theorem cut_spec (bs : List Bool) :
    (cut bs).flatten = bs ∧ ∀ part ∈ cut bs, part.length ≤ 262144 := by
  match bs with
  | [] => simp [cut]
  | b :: more =>
    obtain ⟨back,bound⟩ := cut_spec (more.drop 262143)
    rw [cut]
    constructor
    · simp [back]
    · intro part h
      rcases List.mem_cons.mp h with eq | tail
      · subst part; simp only [List.length_cons,List.length_take]; omega
      · exact bound part tail
termination_by bs.length
decreasing_by simp; omega

def word (n : Nat) : Bytes :=
  [byte n, byte (n/256), byte (n/65536), byte (n/16777216)]

def frame : List Bytes → Bytes
  | [] => []
  | buf :: rest => word buf.length ++ (buf ++ frame rest)

def peel : Bytes → Option (Bytes × Bytes)
  | a :: b :: c :: d :: xs =>
    let n := a.val + 256*b.val + 65536*c.val + 16777216*d.val
    if n < 4 || xs.length < n then none else some (xs.take n, xs.drop n)
  | _ => none

theorem peel_append (buf tail : Bytes) (lo : 4 ≤ buf.length) (hi : buf.length < 2^32) :
    peel (word buf.length ++ (buf ++ tail)) = some (buf,tail) := by
  have eq : buf.length % 256 + 256 * (buf.length / 256 % 256) +
      65536 * (buf.length / 65536 % 256) + 16777216 * (buf.length / 16777216 % 256) =
      buf.length := by omega
  simp [word,peel,byte,eq,Nat.not_lt_of_ge lo]

def parse : Nat → Bytes → Option (List Bytes)
  | 0, xs => if xs.isEmpty then some [] else none
  | n+1, xs => if xs.isEmpty then some [] else do
    let (buf,tail) ← peel xs
    return buf :: (← parse n tail)

theorem parse_frame (xs : List Bytes) (n : Nat) (fits : xs.length ≤ n)
    (ok : ∀ x ∈ xs, 4 ≤ x.length ∧ x.length < 2^32) :
    parse n (frame xs) = some xs := by
  induction xs generalizing n with
  | nil => cases n <;> rfl
  | cons buf rest ih =>
    cases n with
    | zero => simp at fits
    | succ n =>
      have h := ok buf (by simp)
      have hit := peel_append buf (frame rest) h.1 h.2
      have tail := ih n (Nat.le_of_succ_le_succ fits) (fun x hx => ok x (by simp [hx]))
      have nonempty : (frame (buf :: rest)).isEmpty = false := rfl
      rw [parse,nonempty,frame]
      simp [hit,tail]

theorem frame_bound (xs : List Bytes) : xs.length ≤ (frame xs).length := by
  induction xs with
  | nil => exact Nat.zero_le _
  | cons buf rest ih =>
    simp only [frame,word,List.length_cons,List.length_append,List.length_nil]
    omega

variable {σ τ : Type}

theorem pack_bound (m : Model σ) (s : σ) (bs : List Bool) :
    4 ≤ (pack m s bs).length ∧ (pack m s bs).length ≤ 2 * bs.length + 4 := by
  have grow (slot : Slot) (t : State) : (push slot t).buf.length ≤ t.buf.length + 2 := by
    unfold push shrink
    split
    · simp
    · split <;> simp [spill]
  have bound (q : σ) (ys : List Bool) : (encode m q ys).buf.length ≤ 2 * ys.length := by
    induction ys generalizing q with
    | nil => simp [encode, initial]
    | cons b rest ih =>
      rw [encode,List.length_cons]
      have a := grow (bin (m.prob q) b) (encode m (m.next q b) rest)
      have c := ih (m.next q b)
      omega
  simp only [pack,wire,List.length_append,List.length_reverse,List.length_cons,List.length_nil]
  have := bound s bs
  omega

theorem blocks_fit (m : Model σ) (s : σ) (parts : List (List Bool))
    (fits : ∀ bs ∈ parts, bs.length ≤ 262144) :
    ∀ buf ∈ blocks m s parts, 4 ≤ buf.length ∧ buf.length < 2^32 := by
  induction parts generalizing s with
  | nil => simp [blocks]
  | cons bs more ih =>
    intro buf h
    rw [blocks] at h
    rcases List.mem_cons.mp h with eq | tail
    · subst buf
      have k := pack_bound m s bs
      have := fits bs (by simp)
      omega
    · exact ih _ (fun x hx => fits x (by simp [hx])) _ tail

def write (m : Model σ) (s : σ) (bs : List Bool) : Bytes := frame (blocks m s (cut bs))

def read (m : Model σ) (s : σ) (xs : Bytes) : Option (List Bool) :=
  (parse xs.length xs).bind (openBlocks m s)

theorem read_write (m : Model σ) (s : σ) (bs : List Bool) :
    read m s (write m s bs) = some bs := by
  have h := cut_spec bs
  have ok := blocks_fit m s _ h.2
  simp only [read,write,parse_frame _ _ (frame_bound _) ok,Option.bind_some,
    blocks_roundTrip _ _ _ h.2,h.1]

def compress (p : Coeff.Predictor τ) (u : τ) (m : Model σ) (s : σ) (xs : List Int) : Bytes :=
  write m s (Coeff.events p u xs)

def restore (p : Coeff.Predictor τ) (u : τ) (m : Model σ) (s : σ) (n : Nat)
    (xs : Bytes) : Option (List Int) := do
  let bs ← read m s xs
  let (values, []) ← Coeff.recover p u n bs | none
  return values

theorem coefficient_stream (p : Coeff.Predictor τ) (u : τ) (m : Model σ) (s : σ)
    (xs : List Int) (ok : ∀ x ∈ xs, Coeff.Valid x) :
    restore p u m s xs.length (compress p u m s xs) = some xs := by
  have back := Coeff.recover_events p u xs [] ok
  rw [List.append_nil] at back
  simp [restore,compress,read_write,back]

end Rawfold.Chunked
