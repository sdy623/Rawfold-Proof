import Rawfold

/-! Executable cross-check only. No theorem above imports these data. -/
open Rawfold

def nums (s : String) : List Nat :=
  if s.isEmpty then [] else (s.splitOn " ").map String.toNat!

def ints (s : String) : List Int :=
  if s.isEmpty then [] else (s.splitOn " ").map String.toInt!

def bits (s : String) : List Bool := (nums s).map (· == 1)

def qList : Rans.Model (List Nat) where
  prob qs := let q := qs.headD 0
             if h : 0 < q ∧ q < 4096 then ⟨q,h⟩ else ⟨2048, by decide⟩
  next qs _ := qs.tail

def prev (ll : Bool) : Coeff.Predictor Int where
  predict x := if h : ll = true ∧ -1048576 ≤ x ∧ x < 1048576 then ⟨x,h.2⟩ else ⟨0, by unfold Coeff.Valid; decide⟩
  advance _ x := x

def testSlot (t : Nat) : Rans.Slot :=
  if h : t < 103 then ⟨t * 39,39,by decide,by omega⟩ else ⟨4017,79,by decide,by decide⟩

def camera : Scan.Predictor (Int × Int) :=
  ⟨Prod.fst,fun s x => (s.2,x)⟩

def checkRow (line : String) : Bool := Id.run do
  match line.splitOn "|" with
  | [kind,values,freqs,events,w,framed] =>
    let qs := nums freqs
    let bs := bits events
    let xs := ints values
    let bytes := (nums w).map byte
    if !(bs.length == qs.length && qs.all (fun q => q > 0 && q < 4096)) then return false
    if Rans.pack qList qs bs != bytes then return false
    let wire := (nums framed).map byte
    if Chunked.write qList qs bs != wire || Chunked.read qList qs wire != some bs then return false
    if Rans.openBlock qList qs 262144 bytes != some bs then return false
    if kind == "A" then
      return Rans.pack Counter.model Counter.initial bs == bytes
    if kind == "B" then return xs.isEmpty
    if !(kind == "D" || kind == "L") then return false
    let p := prev (kind == "L")
    return Coeff.events p 0 xs == bs &&
      Coeff.restore p 0 qList qs xs.length bytes == some xs &&
      Chunked.restore p 0 qList qs xs.length wire == some xs
  | ["C",first,second,joined] =>
    let parts := [(nums first).map byte,(nums second).map byte]
    let wire := (nums joined).map byte
    return Chunked.frame parts == wire && Chunked.parse wire.length wire == some parts &&
      ((Chunked.cut (List.replicate 262145 false)).map List.length == [262144,1])
  | ["S",samples,scan] =>
    let s := (8192,8192)
    let xs := ints samples
    let wire := (nums scan).map byte
    let some raw := Scan.unstuff wire | return false
    let bs := Repack.expand raw
    return xs.length == 10 && raw.length == 20 && bs == Sof3.encode camera s xs &&
      Sof3.decode camera s 10 bs == some (xs,[]) && Scan.stuff raw == wire
  | ["R",params,ez] =>
    let [k,x] := nums params | return false
    let code := bits ez
    return Bits.rice k x == code && Bits.getRice k code == some (x,[])
  | ["H",category,raw] =>
    let n := category.toNat!
    return Sof3.code n == bits raw && Sof3.parse (bits raw) == some (n,[])
  | ["T",params,w] =>
    let [v,t,l,k] := nums params | return false
    let state := Token.pushValue (testSlot t) v Rans.initial
    return t == Token.token v && l == Token.low v && k == Token.lowBits t &&
      Token.join t l == v && (Rans.wire state).map Fin.val == nums w
  | _ => return false

def main (args : List String) : IO Unit := do
  let [file] := args | throw (IO.userError "pass the path to the C++ vector file")
  let rows ← IO.FS.lines file
  let mut counts := [0,0,0,0,0,0,0,0,0]
  let mut idx := 0
  for line in rows do
    idx := idx + 1
    let line := line.trim
    if line == "END" && idx == rows.size then break
    let i := ["B","A","L","D","R","T","H","S","C"].idxOf ((line.splitOn "|").headD "")
    if i == 5 && !(line.startsWith s!"T|{counts[5]!} ") then
      throw (IO.userError "missing or repeated residual")
    if i >= 9 || !(checkRow line) then throw (IO.userError s!"mismatch at line {idx}: {line.take 90}")
    counts := counts.modify i (·+1)
  unless counts == [67,3,1,1,128,32767,15,1,1] && rows.size == 32985 do
    throw (IO.userError s!"wrong coverage: {counts}, rows {rows.size}")
  IO.println s!"PASS: C++ vs Lean: {counts.sum} rows. Binary/adaptive/LL/detail/Rice/token/Huffman/SOF3/chunk = {counts}"
