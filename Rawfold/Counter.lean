import Rawfold.Binary

namespace Rawfold.Counter
open Rans

/-- cr3_coeff.hpp:Counts (the unsmoothed contexts, not the optional JPEG mixer). -/
structure Count where
  ones : Nat
  total : Nat
  pos : 0 < ones
  zeros : ones < total
  bound : total < 1024

def initial : Count := ⟨1,2,by decide,by decide,by decide⟩

def observe (c : Count) (b : Bool) : Count :=
  let u := c.ones + b.toNat
  let t := c.total + 1
  have p := c.pos
  have z := c.zeros
  have k := c.bound
  have bit : b.toNat ≤ 1 := by cases b <;> decide
  if h : t ≥ 1024 then
    let a := (u+1)/2
    let d := (t-u+1)/2
    ⟨a, d+a, by dsimp [a,u]; omega, by dsimp [d,t,u]; omega,
      by dsimp [d,a,t,u]; omega⟩
  else ⟨u,t,by dsimp [u]; omega,by dsimp [t,u]; omega,by omega⟩

theorem probability_range (c : Count) :
    let q := (c.ones * 4096 + c.total/2) / c.total
    0 < q ∧ q < 4096 := by
  have p := c.pos
  have z := c.zeros
  have k := c.bound
  have pt : 0 < c.total := by omega
  exact ⟨(Nat.le_div_iff_mul_le pt).2 (by omega),
         (Nat.div_lt_iff_lt_mul pt).2 (by omega)⟩

def probability (c : Count) : Prob := ⟨_,probability_range c⟩
def model : Model Count := ⟨probability, observe⟩

theorem adaptive_roundTrip (bs : List Bool) :
    unpack model initial bs.length (pack model initial bs) = some bs :=
  roundTrip _ _ _

end Rawfold.Counter
