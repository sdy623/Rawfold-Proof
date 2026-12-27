import Rawfold.Rans

namespace Rawfold.Rans

/-- The frequency of one is strictly between zero and 4096. -/
abbrev Prob := {q : Nat // 0 < q ∧ q < 4096}

def bin (q : Prob) (b : Bool) : Slot :=
  match b with
  | false => ⟨0, 4096 - q.val, Nat.sub_pos_of_lt q.property.2, by omega⟩
  | true => ⟨4096 - q.val, q.val, q.property.1, by have := q.property.2; omega⟩

def identify (q : Prob) (t : State) : Bool := decide (4096 - q.val ≤ t.x % 4096)

theorem identify_push (q : Prob) (b : Bool) (t : State) :
    identify q (push (bin q b) t) = b := by
  have h := push_slot (bin q b) t
  cases b
  · unfold identify
    apply decide_eq_false
    apply Nat.not_le_of_lt
    simpa only [bin, Nat.zero_add] using h.2
  · exact decide_eq_true h.1

/-- The model can use the entire decoded past. It has no input from the future. -/
structure Model (σ : Type) where
  prob : σ → Prob
  next : σ → Bool → σ

variable {σ : Type}

def encode (m : Model σ) (s : σ) : List Bool → State
  | [] => initial
  | b :: bs => push (bin (m.prob s) b) (encode m (m.next s b) bs)

def read (m : Model σ) (s : σ) (t : State) : Nat → List Bool × State
  | 0 => ([], t)
  | n + 1 =>
    let b := identify (m.prob s) t
    let tail := read m (m.next s b) (pop (bin (m.prob s) b) t) n
    (b :: tail.1, tail.2)

theorem encode_normal (m : Model σ) (s : σ) (bs : List Bool) :
    Normal (encode m s bs) := by
  induction bs generalizing s with
  | nil => change 8388608 ≤ 8388608 ∧ 8388608 < 2147483648; decide
  | cons b bs ih => exact push_normal _ _ (ih (m.next s b))

theorem read_encode (m : Model σ) (s : σ) (bs : List Bool) :
    read m s (encode m s bs) bs.length = (bs, initial) := by
  induction bs generalizing s with
  | nil => rfl
  | cons b bs ih =>
    simp only [List.length_cons, encode, read, identify_push,
      pop_push _ _ (encode_normal m (m.next s b) bs), ih]

/-- The 32-bit little-endian final state is stored *after* the emitted bytes. -/
def wire (t : State) : Bytes :=
  t.buf.reverse ++ [byte t.x, byte (t.x / 256), byte (t.x / 65536), byte (t.x / 16777216)]

def unwire (xs : Bytes) : Option State :=
  match xs.reverse with
  | d :: c :: b :: a :: stack =>
    let x := a.val + b.val * 256 + c.val * 65536 + d.val * 16777216
    if 8388608 ≤ x ∧ x < 2147483648 then some ⟨x,stack⟩ else none
  | _ => none

private theorem word (x : Nat) (h : x < 2147483648) :
    x % 256 + (x / 256 % 256) * 256 + (x / 65536 % 256) * 65536 +
      (x / 16777216 % 256) * 16777216 = x := by omega

theorem unwire_wire (t : State) (h : Normal t) : unwire (wire t) = some t := by
  rcases t with ⟨x, stack⟩
  change 8388608 ≤ x ∧ x < 2147483648 at h
  simp [wire, unwire, byte, word x h.2, h.1, h.2]

def pack (m : Model σ) (s : σ) (bs : List Bool) : Bytes := wire (encode m s bs)

def unpack (m : Model σ) (s : σ) (n : Nat) (xs : Bytes) : Option (List Bool) := do
  let t ← unwire xs
  let out := read m s t n
  if out.2 = initial then some out.1 else none

theorem roundTrip (m : Model σ) (s : σ) (bs : List Bool) :
    unpack m s bs.length (pack m s bs) = some bs := by
  simp [unpack, pack, unwire_wire _ (encode_normal m s bs), read_encode]

theorem injective (m : Model σ) (s : σ) (a b : List Bool)
    (count : a.length = b.length) (same : pack m s a = pack m s b) : a = b := by
  have h := roundTrip m s a
  rw [count, same, roundTrip] at h
  exact (Option.some.inj h).symm

end Rawfold.Rans
