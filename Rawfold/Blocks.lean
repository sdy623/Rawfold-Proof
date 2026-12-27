import Rawfold.Binary

namespace Rawfold.Rans

/-- Binary frequencies exclude 4096. A genuine push cannot produce the empty
    message state: either the stack grew, or the head strictly increased. -/
private theorem head_grows (s : Slot) (x : Nat) (lo : 8388608 ≤ x) (lt : s.freq < 4096) :
    x < x / s.freq * 4096 + (x % s.freq + s.start) := by
  have pos : 1 ≤ x / s.freq := (Nat.le_div_iff_mul_le s.pos).2 (by omega)
  have h := Nat.mul_le_mul_left (x / s.freq) lt
  rw [Nat.mul_succ] at h
  have eq := Nat.div_add_mod x s.freq
  rw [Nat.mul_comm s.freq] at eq
  omega

private theorem nonempty (s : Slot) (t : State) (h : Normal t) (lt : s.freq < 4096) :
    push s t ≠ initial := by
  unfold push shrink
  split
  · have g := head_grows s t.x h.1 lt
    have l := h.1
    simp only [initial, ne_eq, State.mk.injEq]
    omega
  · split <;> simp [spill,initial]

theorem bit_nonempty (q : Prob) (b : Bool) (t : State) (h : Normal t) :
    push (bin q b) t ≠ initial := by
  apply nonempty _ _ h
  cases b
  · have := q.property.1; simp only [bin]; omega
  · exact q.property.2

variable {σ : Type}

/-- A reference decoder that stops on the validated terminal state.
    The budget is an upper bound, not a hidden exact bit count. -/
def readUntil (m : Model σ) (s : σ) (t : State) : Nat → Option (List Bool)
  | 0 => if t = initial then some [] else none
  | n+1 =>
    if t = initial then some [] else
    let b := identify (m.prob s) t
    (readUntil m (m.next s b) (pop (bin (m.prob s) b) t) n).map (b :: ·)

theorem readUntil_encode (m : Model σ) (s : σ) (bs : List Bool) (limit : Nat)
    (fits : bs.length ≤ limit) : readUntil m s (encode m s bs) limit = some bs := by
  induction bs generalizing s limit with
  | nil => cases limit <;> simp [encode, readUntil]
  | cons b bs ih =>
    cases limit with
    | zero => simp at fits
    | succ n =>
      have h := encode_normal m (m.next s b) bs
      have rest := ih (m.next s b) n (Nat.le_of_succ_le_succ fits)
      simp only [encode, readUntil, if_neg (bit_nonempty _ _ _ h), identify_push,
        pop_push _ _ h, rest, Option.map_some]

def openBlock (m : Model σ) (s : σ) (limit : Nat) (wireBytes : Bytes) : Option (List Bool) :=
  (unwire wireBytes).bind fun t => readUntil m s t limit

theorem open_pack (m : Model σ) (s : σ) (bs : List Bool) (limit : Nat)
    (fits : bs.length ≤ limit) : openBlock m s limit (pack m s bs) = some bs := by
  simp [openBlock, pack, unwire_wire _ (encode_normal m s bs), readUntil_encode _ _ _ _ fits]

theorem pack_injective (m : Model σ) (s : σ) (a b : List Bool)
    (same : pack m s a = pack m s b) : a = b := by
  have h := open_pack m s a (max a.length b.length) (Nat.le_max_left _ _)
  rw [same, open_pack m s b _ (Nat.le_max_right _ _)] at h
  exact (Option.some.inj h).symm

/-- A fresh rANS state per chunk; model state continues across chunks. -/
def blocks (m : Model σ) (s : σ) : List (List Bool) → List Bytes
  | [] => []
  | bs :: rest => pack m s bs :: blocks m (bs.foldl m.next s) rest

def openBlocks (m : Model σ) (s : σ) : List Bytes → Option (List Bool)
  | [] => some []
  | buf :: rest => do
    let bs ← openBlock m s 262144 buf
    let more ← openBlocks m (bs.foldl m.next s) rest
    return bs ++ more

theorem blocks_roundTrip (m : Model σ) (s : σ) (parts : List (List Bool))
    (fits : ∀ bs ∈ parts, bs.length ≤ 262144) :
    openBlocks m s (blocks m s parts) = some parts.flatten := by
  induction parts generalizing s with
  | nil => rfl
  | cons bs more ih =>
    have rest := ih (bs.foldl m.next s) (fun a ha => fits a (by simp [ha]))
    simp [openBlocks, blocks, open_pack m s bs _ (fits bs (by simp)), rest]

end Rawfold.Rans
