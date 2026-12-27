import Rawfold
open Rawfold

/-! These are executable checks, not inputs to any theorem.
    A single supported residual and a full-frequency slot make a tiny
    witness. Category 0 = 11100, so E5 and E7 differ only in the pad. -/
private def fullSlot : Rans.Slot := ⟨0,4096,by decide,by decide⟩
private def zeroOnly : Static.Table where
  slot t := if t = 0 then some fullSlot else none
  lookup _ := (0,fullSlot)
  agrees t s ok _ _ _ := by
    by_cases h : t = 0
    · simp [h] at ok
      rw [h,ok]
    · simp [h] at ok

private def profile : Repack.Profile Unit Unit Unit where
  count := 1
  camera := ⟨fun _ => 8192,fun _ _ => ()⟩
  start := ()
  residual := ⟨fun _ => 8192,fun _ _ => ()⟩
  seed := ()
  model := ⟨fun _ => zeroOnly,fun _ _ => ()⟩
  context := ()

private def run (v : Nat) := Repack.transcode profile [1,2] [byte v] [255,217]
#guard (run 229).bind (Repack.restore profile) == some [1,2,229,255,217]
#guard (run 231).bind (Repack.restore profile) == some [1,2,231,255,217]
#guard run 229 != run 231
#guard (run 229).map Repack.Packet.payload == (run 231).map Repack.Packet.payload
#guard Repack.transcode profile [] [229,0] [] == none
#guard Repack.transcode profile [] [255,1] [] == none
#guard Scan.unstuff [255] == none
#guard Scan.unstuff [255,0] == some [255]
#guard Rans.unwire [0,0,128] == none
#guard Rans.unwire [0,0,0,128] == none
#guard Rans.openBlock Counter.model Counter.initial 0
  (Rans.pack Counter.model Counter.initial [true]) == none
#guard Chunked.parse 12 [5,0,0,0,0,0,128,0] == none
#guard Chunked.parse 9 [3,0,0,0,0,0,128] == none
#guard Bits.getRice 0 (List.replicate 41 false) == none
#guard Bayer.undoGuide (fun _ => 2) 0 (Bayer.applyGuide (fun _ => 1) 0 [0]) == [1]

private def obs : Archive.Observed := ⟨⟨[0],1,2,32⟩,[]⟩
#guard Archive.publish (fun _ => some {obs with raw.modified := 3}) obs [44] == none
#guard Archive.publish (fun _ => some {obs with sidecars := [obs.raw]}) obs [44] == none
#guard Archive.publish (fun _ => none) obs [44] == none
