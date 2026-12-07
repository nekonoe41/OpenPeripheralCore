import ExtractedBinaries

namespace DsPIC33AKVerify

/-- Exact dsPIC33AK512MPS506 machine state for PWM safety gate verification. -/
structure MachineState where
  pc : Nat
  halted : Bool
  w0 : UInt32
  w1 : UInt32
  w2 : UInt32
  w3 : UInt32
  w4 : UInt32
  w5 : UInt32
  w6 : UInt32
  flagZ : Bool
  flagC : Bool
  pg1dc : UInt32
  pg2dc : UInt32
  pg3dc : UInt32
  pg1dt : UInt32
  pg2dt : UInt32
  pg3dt : UInt32
  pg1OvrH : Bool
  pg1OvrL : Bool
  pg2OvrH : Bool
  pg2OvrL : Bool
  pg3OvrH : Bool
  pg3OvrL : Bool
  pg1OvrDat : UInt8
  pg2OvrDat : UInt8
  pg3OvrDat : UInt8
  pg1Upd : Bool
  pg2Upd : Bool
  pg3Upd : Bool
  deriving Repr, DecidableEq

inductive Cond where
  | always | Z | NZ | NC | GTU
  deriving Repr, DecidableEq

inductive Reg where
  | w0 | w1 | w2 | w3 | w4 | w5 | w6
  deriving Repr, DecidableEq

inductive Instr where
  | neop
  | ret
  | cpImm (r : Reg) (imm : UInt32)
  | cpReg (ra rb : Reg)
  | movImm32 (r : Reg) (imm : UInt32)
  | movSl (imm : UInt8)
  | bra (cond : Cond) (target : Nat)
  | storeSfr32 (r : Reg) (sfrAddr : Nat)
  | bclrSfr (sfrAddr : Nat) (bit : Nat)
  | bsetSfr (sfrAddr : Nat) (bit : Nat)
  | andByteSfrW0 (sfrAddr : Nat)
  deriving Repr, DecidableEq

def decodeBraTarget (pc : Nat) (lo hi : UInt16) : Nat :=
  let raw24 : Nat := (((hi.toNat &&& 0xFF) <<< 16) ||| lo.toNat)
  let disp20 : Nat := raw24 >>> 4
  if disp20 < 0x80000 then
    pc + 4 + disp20 * 2
  else
    let neg : Nat := 0x100000 - disp20
    pc + 4 - neg * 2

def decodeAt (mem : Nat → UInt16) (pc : Nat) : Option (Instr × Nat) :=
  let w0 := mem pc
  let w1 := mem (pc + 2)
  let w2 := mem (pc + 4)
  let w3 := mem (pc + 6)
  match w0.toNat with
  | 0x0000 => some (.neop, 2)
  | 0x7201 => some (.ret, 2)
  | 0x3983 => some (.cpImm .w3 8, 2)
  | 0x3904 => some (.cpImm .w4 0, 2)
  | 0x3d05 => some (.cpReg .w0 .w5, 2)
  | 0x3d06 => some (.cpReg .w0 .w6, 2)
  | 0x3d15 => some (.cpReg .w1 .w5, 2)
  | 0x3d16 => some (.cpReg .w1 .w6, 2)
  | 0x3d25 => some (.cpReg .w2 .w5, 2)
  | 0x3d26 => some (.cpReg .w2 .w6, 2)
  | _ =>
    if w0 == 0x0781 && w1 == 0x8000 && w2 == 0x0005 && w3 == 0x8050 then
      some (.movImm32 .w5 120, 8)
    else if w0 == 0xf281 && w1 == 0x8000 && w2 == 0x0005 && w3 == 0x8060 then
      some (.movImm32 .w6 3880, 8)
    else if w0 == 0x0501 && w1 == 0x8000 && w2 == 0x0055 && w3 == 0x8050 then
      some (.movImm32 .w5 0x00500050, 8)
    else if w0 == 0x033f && w1 == 0x8000 then
      some (.movSl 0xcf, 4)
    else if (w1.toNat >>> 8) == 0xa6 && (w0.toNat &&& 0xF) == 0xa then
      some (.bra .Z (decodeBraTarget pc w0 w1), 4)
    else if (w1.toNat >>> 8) == 0xa6 && (w0.toNat &&& 0xF) == 0xe then
      some (.bra .NZ (decodeBraTarget pc w0 w1), 4)
    else if (w1.toNat >>> 8) == 0xaa && (w0.toNat &&& 0xF) == 0x6 then
      some (.bra .NC (decodeBraTarget pc w0 w1), 4)
    else if (w1.toNat >>> 8) == 0xae && (w0.toNat &&& 0xF) == 0x6 then
      some (.bra .GTU (decodeBraTarget pc w0 w1), 4)
    else if (w1.toNat >>> 8) == 0xae && (w0.toNat &&& 0xF) == 0xa then
      some (.bra .always (decodeBraTarget pc w0 w1), 4)
    else if w0 == 0x0991 && w1 == 0x9401 then some (.storeSfr32 .w0 0x1098, 4)
    else if w0 == 0x10d5 && w1 == 0x9401 then some (.storeSfr32 .w1 0x110c, 4)
    else if w0 == 0x1819 && w1 == 0x9401 then some (.storeSfr32 .w2 0x1180, 4)
    else if w0 == 0x0bd5 && w1 == 0x9501 then some (.storeSfr32 .w5 0x10bc, 4)
    else if w0 == 0x1315 && w1 == 0x9501 then some (.storeSfr32 .w5 0x1130, 4)
    else if w0 == 0x1a55 && w1 == 0x9501 then some (.storeSfr32 .w5 0x11a4, 4)
    else if w0 == 0x05e5 && w1 == 0xc101 then some (.bclrSfr 0x105e 5, 4)
    else if w0 == 0x05e1 && w1 == 0xc101 then some (.bclrSfr 0x105e 4, 4)
    else if w0 == 0x0d25 && w1 == 0xc101 then some (.bclrSfr 0x10d2 5, 4)
    else if w0 == 0x0d21 && w1 == 0xc101 then some (.bclrSfr 0x10d2 4, 4)
    else if w0 == 0x1465 && w1 == 0xc101 then some (.bclrSfr 0x1146 5, 4)
    else if w0 == 0x1461 && w1 == 0xc101 then some (.bclrSfr 0x1146 4, 4)
    else if w0 == 0x05e5 && w1 == 0xc301 then some (.bsetSfr 0x105e 5, 4)
    else if w0 == 0x05e1 && w1 == 0xc301 then some (.bsetSfr 0x105e 4, 4)
    else if w0 == 0x0d25 && w1 == 0xc301 then some (.bsetSfr 0x10d2 5, 4)
    else if w0 == 0x0d21 && w1 == 0xc301 then some (.bsetSfr 0x10d2 4, 4)
    else if w0 == 0x1465 && w1 == 0xc301 then some (.bsetSfr 0x1146 5, 4)
    else if w0 == 0x1461 && w1 == 0xc301 then some (.bsetSfr 0x1146 4, 4)
    else if w0 == 0x054d && w1 == 0xc201 then some (.bsetSfr 0x1054 3, 4)
    else if w0 == 0x0c8d && w1 == 0xc201 then some (.bsetSfr 0x10c8 3, 4)
    else if w0 == 0x13cd && w1 == 0xc201 then some (.bsetSfr 0x113c 3, 4)
    else if w0 == 0x05dd && w1 == 0xe901 then some (.andByteSfrW0 0x105d, 4)
    else if w0 == 0x0d1d && w1 == 0xe901 then some (.andByteSfrW0 0x10d1, 4)
    else if w0 == 0x145d && w1 == 0xe901 then some (.andByteSfrW0 0x1145, 4)
    else none

def readReg (s : MachineState) : Reg → UInt32
  | .w0 => s.w0 | .w1 => s.w1 | .w2 => s.w2
  | .w3 => s.w3 | .w4 => s.w4 | .w5 => s.w5 | .w6 => s.w6

def writeReg (s : MachineState) (r : Reg) (v : UInt32) : MachineState :=
  match r with
  | .w0 => { s with w0 := v } | .w1 => { s with w1 := v } | .w2 => { s with w2 := v }
  | .w3 => { s with w3 := v } | .w4 => { s with w4 := v } | .w5 => { s with w5 := v }
  | .w6 => { s with w6 := v }

def condHolds (s : MachineState) : Cond → Bool
  | .always => true
  | .Z      => s.flagZ
  | .NZ     => !s.flagZ
  | .NC     => !s.flagC
  | .GTU    => s.flagC && !s.flagZ

def step (mem : Nat → UInt16) (s : MachineState) : MachineState :=
  if s.halted then s
  else
    match decodeAt mem s.pc with
    | none => { s with halted := true }
    | some (ins, len) =>
      let nextPc := s.pc + len
      match ins with
      | .neop => { s with pc := nextPc }
      | .ret => { s with pc := nextPc, halted := true }
      | .cpImm r imm =>
        let a := readReg s r
        { s with pc := nextPc, flagZ := decide (a.toNat = imm.toNat), flagC := decide (imm.toNat ≤ a.toNat) }
      | .cpReg ra rb =>
        let a := readReg s ra
        let b := readReg s rb
        { s with pc := nextPc, flagZ := decide (a.toNat = b.toNat), flagC := decide (b.toNat ≤ a.toNat) }
      | .movImm32 r imm =>
        let s' := writeReg s r imm
        { s' with pc := nextPc }
      | .movSl imm =>
        { s with pc := nextPc, w0 := imm.toUInt32 }
      | .bra c tgt =>
        { s with pc := if condHolds s c then tgt else nextPc }
      | .storeSfr32 r addr =>
        let v := readReg s r
        match addr with
        | 0x1098 => { s with pc := nextPc, pg1dc := v }
        | 0x110c => { s with pc := nextPc, pg2dc := v }
        | 0x1180 => { s with pc := nextPc, pg3dc := v }
        | 0x10bc => { s with pc := nextPc, pg1dt := v }
        | 0x1130 => { s with pc := nextPc, pg2dt := v }
        | 0x11a4 => { s with pc := nextPc, pg3dt := v }
        | _ => { s with pc := nextPc }
      | .bclrSfr addr bit =>
        match addr, bit with
        | 0x105e, 5 => { s with pc := nextPc, pg1OvrH := false }
        | 0x105e, 4 => { s with pc := nextPc, pg1OvrL := false }
        | 0x10d2, 5 => { s with pc := nextPc, pg2OvrH := false }
        | 0x10d2, 4 => { s with pc := nextPc, pg2OvrL := false }
        | 0x1146, 5 => { s with pc := nextPc, pg3OvrH := false }
        | 0x1146, 4 => { s with pc := nextPc, pg3OvrL := false }
        | _, _ => { s with pc := nextPc }
      | .bsetSfr addr bit =>
        match addr, bit with
        | 0x105e, 5 => { s with pc := nextPc, pg1OvrH := true }
        | 0x105e, 4 => { s with pc := nextPc, pg1OvrL := true }
        | 0x10d2, 5 => { s with pc := nextPc, pg2OvrH := true }
        | 0x10d2, 4 => { s with pc := nextPc, pg2OvrL := true }
        | 0x1146, 5 => { s with pc := nextPc, pg3OvrH := true }
        | 0x1146, 4 => { s with pc := nextPc, pg3OvrL := true }
        | 0x1054, 3 => { s with pc := nextPc, pg1Upd := true }
        | 0x10c8, 3 => { s with pc := nextPc, pg2Upd := true }
        | 0x113c, 3 => { s with pc := nextPc, pg3Upd := true }
        | _, _ => { s with pc := nextPc }
      | .andByteSfrW0 addr =>
        let m : UInt8 := (s.w0 &&& 0xFF).toUInt8
        match addr with
        | 0x105d => { s with pc := nextPc, pg1OvrDat := s.pg1OvrDat &&& m &&& 0x30 }
        | 0x10d1 => { s with pc := nextPc, pg2OvrDat := s.pg2OvrDat &&& m &&& 0x30 }
        | 0x1145 => { s with pc := nextPc, pg3OvrDat := s.pg3OvrDat &&& m &&& 0x30 }
        | _ => { s with pc := nextPc }

def exec (mem : Nat → UInt16) : Nat → MachineState → MachineState
  | 0, s => s
  | n + 1, s => exec mem n (step mem s)

def mkInit (du dv dw ecatState faultMask : UInt32)
    (dt1 dt2 dt3 : UInt32) : MachineState :=
  { pc := 0x80191c, halted := false,
    w0 := du, w1 := dv, w2 := dw, w3 := ecatState, w4 := faultMask,
    w5 := 0, w6 := 0, flagZ := false, flagC := false,
    pg1dc := 2000, pg2dc := 2000, pg3dc := 2000,
    pg1dt := dt1, pg2dt := dt2, pg3dt := dt3,
    pg1OvrH := true, pg1OvrL := true,
    pg2OvrH := true, pg2OvrL := true,
    pg3OvrH := true, pg3OvrL := true,
    pg1OvrDat := 0x30, pg2OvrDat := 0x30, pg3OvrDat := 0x30,
    pg1Upd := false, pg2Upd := false, pg3Upd := false }

def SafeInverterPostcondition (du dv dw ecatState faultMask : UInt32) (s : MachineState) : Prop :=
  s.halted = true ∧
  ( (s.pg1OvrH = true ∧ s.pg1OvrL = true ∧ s.pg1OvrDat = 0 ∧
     s.pg2OvrH = true ∧ s.pg2OvrL = true ∧ s.pg2OvrDat = 0 ∧
     s.pg3OvrH = true ∧ s.pg3OvrL = true ∧ s.pg3OvrDat = 0 ∧
     s.pg1Upd = true ∧ s.pg2Upd = true ∧ s.pg3Upd = true)
    ∨
    (ecatState.toNat = 8 ∧ faultMask.toNat = 0 ∧
     120 ≤ du.toNat ∧ du.toNat ≤ 3880 ∧
     120 ≤ dv.toNat ∧ dv.toNat ≤ 3880 ∧
     120 ≤ dw.toNat ∧ dw.toNat ≤ 3880 ∧
     s.pg1dc = du ∧ s.pg2dc = dv ∧ s.pg3dc = dw ∧
     s.pg1dt = 0x00500050 ∧ s.pg2dt = 0x00500050 ∧ s.pg3dt = 0x00500050 ∧
     s.pg1OvrH = false ∧ s.pg1OvrL = false ∧
     s.pg2OvrH = false ∧ s.pg2OvrL = false ∧
     s.pg3OvrH = false ∧ s.pg3OvrL = false ∧
     s.pg1Upd = true ∧ s.pg2Upd = true ∧ s.pg3Upd = true) )

theorem normal_binary_violates_safety :
    ¬ SafeInverterPostcondition 5000 2000 2000 8 0
        (exec ExtractedBinaries.normalMem 30 (mkInit 5000 2000 2000 8 0 0 0 0)) := by
  unfold SafeInverterPostcondition
  decide

section VerifiedDecodeLemmas
abbrev vmem := ExtractedBinaries.verifiedMem

@[simp] theorem dec_80191c : decodeAt vmem 0x80191c = some (.bra .always 0x802cf0, 4) := by decide
@[simp] theorem dec_802cf0 : decodeAt vmem 0x802cf0 = some (.cpImm .w3 8, 2) := by decide
@[simp] theorem dec_802cf2 : decodeAt vmem 0x802cf2 = some (.neop, 2) := by decide
@[simp] theorem dec_802cf4 : decodeAt vmem 0x802cf4 = some (.bra .NZ 0x802d88, 4) := by decide
@[simp] theorem dec_802cf8 : decodeAt vmem 0x802cf8 = some (.cpImm .w4 0, 2) := by decide
@[simp] theorem dec_802cfa : decodeAt vmem 0x802cfa = some (.neop, 2) := by decide
@[simp] theorem dec_802cfc : decodeAt vmem 0x802cfc = some (.bra .NZ 0x802d88, 4) := by decide
@[simp] theorem dec_802d00 : decodeAt vmem 0x802d00 = some (.movImm32 .w5 120, 8) := by decide
@[simp] theorem dec_802d08 : decodeAt vmem 0x802d08 = some (.movImm32 .w6 3880, 8) := by decide
@[simp] theorem dec_802d10 : decodeAt vmem 0x802d10 = some (.cpReg .w0 .w5, 2) := by decide
@[simp] theorem dec_802d12 : decodeAt vmem 0x802d12 = some (.neop, 2) := by decide
@[simp] theorem dec_802d14 : decodeAt vmem 0x802d14 = some (.bra .NC 0x802d88, 4) := by decide
@[simp] theorem dec_802d18 : decodeAt vmem 0x802d18 = some (.cpReg .w0 .w6, 2) := by decide
@[simp] theorem dec_802d1a : decodeAt vmem 0x802d1a = some (.neop, 2) := by decide
@[simp] theorem dec_802d1c : decodeAt vmem 0x802d1c = some (.bra .GTU 0x802d88, 4) := by decide
@[simp] theorem dec_802d20 : decodeAt vmem 0x802d20 = some (.cpReg .w1 .w5, 2) := by decide
@[simp] theorem dec_802d22 : decodeAt vmem 0x802d22 = some (.neop, 2) := by decide
@[simp] theorem dec_802d24 : decodeAt vmem 0x802d24 = some (.bra .NC 0x802d88, 4) := by decide
@[simp] theorem dec_802d28 : decodeAt vmem 0x802d28 = some (.cpReg .w1 .w6, 2) := by decide
@[simp] theorem dec_802d2a : decodeAt vmem 0x802d2a = some (.neop, 2) := by decide
@[simp] theorem dec_802d2c : decodeAt vmem 0x802d2c = some (.bra .GTU 0x802d88, 4) := by decide
@[simp] theorem dec_802d30 : decodeAt vmem 0x802d30 = some (.cpReg .w2 .w5, 2) := by decide
@[simp] theorem dec_802d32 : decodeAt vmem 0x802d32 = some (.neop, 2) := by decide
@[simp] theorem dec_802d34 : decodeAt vmem 0x802d34 = some (.bra .NC 0x802d88, 4) := by decide
@[simp] theorem dec_802d38 : decodeAt vmem 0x802d38 = some (.cpReg .w2 .w6, 2) := by decide
@[simp] theorem dec_802d3a : decodeAt vmem 0x802d3a = some (.neop, 2) := by decide
@[simp] theorem dec_802d3c : decodeAt vmem 0x802d3c = some (.bra .GTU 0x802d88, 4) := by decide
@[simp] theorem dec_802d40 : decodeAt vmem 0x802d40 = some (.movImm32 .w5 0x00500050, 8) := by decide
@[simp] theorem dec_802d48 : decodeAt vmem 0x802d48 = some (.storeSfr32 .w5 0x10bc, 4) := by decide
@[simp] theorem dec_802d4c : decodeAt vmem 0x802d4c = some (.storeSfr32 .w5 0x1130, 4) := by decide
@[simp] theorem dec_802d50 : decodeAt vmem 0x802d50 = some (.storeSfr32 .w5 0x11a4, 4) := by decide
@[simp] theorem dec_802d54 : decodeAt vmem 0x802d54 = some (.storeSfr32 .w0 0x1098, 4) := by decide
@[simp] theorem dec_802d58 : decodeAt vmem 0x802d58 = some (.storeSfr32 .w1 0x110c, 4) := by decide
@[simp] theorem dec_802d5c : decodeAt vmem 0x802d5c = some (.storeSfr32 .w2 0x1180, 4) := by decide
@[simp] theorem dec_802d60 : decodeAt vmem 0x802d60 = some (.bclrSfr 0x105e 5, 4) := by decide
@[simp] theorem dec_802d64 : decodeAt vmem 0x802d64 = some (.bclrSfr 0x105e 4, 4) := by decide
@[simp] theorem dec_802d68 : decodeAt vmem 0x802d68 = some (.bclrSfr 0x10d2 5, 4) := by decide
@[simp] theorem dec_802d6c : decodeAt vmem 0x802d6c = some (.bclrSfr 0x10d2 4, 4) := by decide
@[simp] theorem dec_802d70 : decodeAt vmem 0x802d70 = some (.bclrSfr 0x1146 5, 4) := by decide
@[simp] theorem dec_802d74 : decodeAt vmem 0x802d74 = some (.bclrSfr 0x1146 4, 4) := by decide
@[simp] theorem dec_802d78 : decodeAt vmem 0x802d78 = some (.bsetSfr 0x1054 3, 4) := by decide
@[simp] theorem dec_802d7c : decodeAt vmem 0x802d7c = some (.bsetSfr 0x10c8 3, 4) := by decide
@[simp] theorem dec_802d80 : decodeAt vmem 0x802d80 = some (.bsetSfr 0x113c 3, 4) := by decide
@[simp] theorem dec_802d84 : decodeAt vmem 0x802d84 = some (.ret, 2) := by decide
@[simp] theorem dec_802d88 : decodeAt vmem 0x802d88 = some (.movSl 0xcf, 4) := by decide
@[simp] theorem dec_802d8c : decodeAt vmem 0x802d8c = some (.andByteSfrW0 0x105d, 4) := by decide
@[simp] theorem dec_802d90 : decodeAt vmem 0x802d90 = some (.bsetSfr 0x105e 5, 4) := by decide
@[simp] theorem dec_802d94 : decodeAt vmem 0x802d94 = some (.bsetSfr 0x105e 4, 4) := by decide
@[simp] theorem dec_802d98 : decodeAt vmem 0x802d98 = some (.andByteSfrW0 0x10d1, 4) := by decide
@[simp] theorem dec_802d9c : decodeAt vmem 0x802d9c = some (.bsetSfr 0x10d2 5, 4) := by decide
@[simp] theorem dec_802da0 : decodeAt vmem 0x802da0 = some (.bsetSfr 0x10d2 4, 4) := by decide
@[simp] theorem dec_802da4 : decodeAt vmem 0x802da4 = some (.andByteSfrW0 0x1145, 4) := by decide
@[simp] theorem dec_802da8 : decodeAt vmem 0x802da8 = some (.bsetSfr 0x1146 5, 4) := by decide
@[simp] theorem dec_802dac : decodeAt vmem 0x802dac = some (.bsetSfr 0x1146 4, 4) := by decide
@[simp] theorem dec_802db0 : decodeAt vmem 0x802db0 = some (.bsetSfr 0x1054 3, 4) := by decide
@[simp] theorem dec_802db4 : decodeAt vmem 0x802db4 = some (.bsetSfr 0x10c8 3, 4) := by decide
@[simp] theorem dec_802db8 : decodeAt vmem 0x802db8 = some (.bsetSfr 0x113c 3, 4) := by decide
@[simp] theorem dec_802dbc : decodeAt vmem 0x802dbc = some (.ret, 2) := by decide

private theorem exec_halted (k : Nat) (s : MachineState) (h : s.halted = true) :
    exec vmem k s = s := by
  induction k with
  | zero => rfl
  | succ k ih => simp [exec, step, h, ih]

private theorem exec_add (a b : Nat) (s : MachineState) :
    exec vmem (a + b) s = exec vmem a (exec vmem b s) := by
  induction b generalizing s with
  | zero => rfl
  | succ b ih => simp [exec, ih]

private theorem safe_off_tail (n : Nat) (s : MachineState)
    (hpc : s.pc = 0x802d88) (hh : s.halted = false)
    (h1 : s.pg1OvrDat = 0x30) (h2 : s.pg2OvrDat = 0x30) (h3 : s.pg3OvrDat = 0x30) :
    let sf := exec vmem (n + 14) s
    sf.halted = true ∧
    sf.pg1OvrH = true ∧ sf.pg1OvrL = true ∧ sf.pg1OvrDat = 0 ∧
    sf.pg2OvrH = true ∧ sf.pg2OvrL = true ∧ sf.pg2OvrDat = 0 ∧
    sf.pg3OvrH = true ∧ sf.pg3OvrL = true ∧ sf.pg3OvrDat = 0 ∧
    sf.pg1Upd = true ∧ sf.pg2Upd = true ∧ sf.pg3Upd = true := by
  rw [exec_add]
  have h14 :
      let s14 := exec vmem 14 s
      s14.halted = true ∧
      s14.pg1OvrH = true ∧ s14.pg1OvrL = true ∧ s14.pg1OvrDat = 0 ∧
      s14.pg2OvrH = true ∧ s14.pg2OvrL = true ∧ s14.pg2OvrDat = 0 ∧
      s14.pg3OvrH = true ∧ s14.pg3OvrL = true ∧ s14.pg3OvrDat = 0 ∧
      s14.pg1Upd = true ∧ s14.pg2Upd = true ∧ s14.pg3Upd = true := by
    cases s; simp only at hpc hh h1 h2 h3; subst hpc hh h1 h2 h3
    simp [exec, step]
  rw [exec_halted n _ h14.1]
  exact h14

private theorem enable_tail (n : Nat) (s : MachineState)
    (hpc : s.pc = 0x802d40) (hh : s.halted = false) :
    let sf := exec vmem (n + 17) s
    sf.halted = true ∧
    sf.pg1dc = s.w0 ∧ sf.pg2dc = s.w1 ∧ sf.pg3dc = s.w2 ∧
    sf.pg1dt = 0x00500050 ∧ sf.pg2dt = 0x00500050 ∧ sf.pg3dt = 0x00500050 ∧
    sf.pg1OvrH = false ∧ sf.pg1OvrL = false ∧
    sf.pg2OvrH = false ∧ sf.pg2OvrL = false ∧
    sf.pg3OvrH = false ∧ sf.pg3OvrL = false ∧
    sf.pg1Upd = true ∧ sf.pg2Upd = true ∧ sf.pg3Upd = true := by
  rw [exec_add]
  have h17 :
      let s17 := exec vmem 17 s
      s17.halted = true ∧
      s17.pg1dc = s.w0 ∧ s17.pg2dc = s.w1 ∧ s17.pg3dc = s.w2 ∧
      s17.pg1dt = 0x00500050 ∧ s17.pg2dt = 0x00500050 ∧ s17.pg3dt = 0x00500050 ∧
      s17.pg1OvrH = false ∧ s17.pg1OvrL = false ∧
      s17.pg2OvrH = false ∧ s17.pg2OvrL = false ∧
      s17.pg3OvrH = false ∧ s17.pg3OvrL = false ∧
      s17.pg1Upd = true ∧ s17.pg2Upd = true ∧ s17.pg3Upd = true := by
    cases s; simp only at hpc hh; subst hpc hh
    simp [exec, step, readReg, writeReg]
  rw [exec_halted n _ h17.1]
  exact h17

theorem verified_binary_pwm_safety
    (du dv dw ecatState faultMask dt1 dt2 dt3 : UInt32) :
    SafeInverterPostcondition du dv dw ecatState faultMask
      (exec vmem 50 (mkInit du dv dw ecatState faultMask dt1 dt2 dt3)) := by
  unfold SafeInverterPostcondition
  let s0 := mkInit du dv dw ecatState faultMask dt1 dt2 dt3
  rw [show (50 : Nat) = 46 + 4 by rfl, exec_add]
  let s1 := exec vmem 4 s0
  by_cases hOp : ecatState.toNat = 8
  · have hs1 : s1.pc = 0x802cf8 ∧ s1.halted = false ∧
        s1.w0 = du ∧ s1.w1 = dv ∧ s1.w2 = dw ∧ s1.w4 = faultMask ∧
        s1.pg1OvrDat = 0x30 ∧ s1.pg2OvrDat = 0x30 ∧ s1.pg3OvrDat = 0x30 := by
      simp [s1, s0, mkInit, exec, step, readReg, condHolds, hOp]
    rw [show (46 : Nat) = 43 + 3 by rfl, exec_add]
    let s2 := exec vmem 3 s1
    by_cases hFlt : faultMask.toNat = 0
    · have hs2 : s2.pc = 0x802d00 ∧ s2.halted = false ∧
          s2.w0 = du ∧ s2.w1 = dv ∧ s2.w2 = dw ∧
          s2.pg1OvrDat = 0x30 ∧ s2.pg2OvrDat = 0x30 ∧ s2.pg3OvrDat = 0x30 := by
        rcases hs1 with ⟨h1, h2, h3, h4, h5, h6, h7, h8, h9⟩
        simp [s2, exec, step, h1, h2, h3, h4, h5, h6, h7, h8, h9, readReg, condHolds, hFlt]
      rw [show (43 : Nat) = 38 + 5 by rfl, exec_add]
      let s3 := exec vmem 5 s2
      by_cases hU1 : 120 ≤ du.toNat
      · have hs3 : s3.pc = 0x802d18 ∧ s3.halted = false ∧
            s3.w0 = du ∧ s3.w1 = dv ∧ s3.w2 = dw ∧ s3.w5 = 120 ∧ s3.w6 = 3880 ∧
            s3.pg1OvrDat = 0x30 ∧ s3.pg2OvrDat = 0x30 ∧ s3.pg3OvrDat = 0x30 := by
          rcases hs2 with ⟨h1, h2, h3, h4, h5, h7, h8, h9⟩
          simp [s3, exec, step, h1, h2, h3, h4, h5, h7, h8, h9, readReg, writeReg, condHolds, hU1]
        rw [show (38 : Nat) = 35 + 3 by rfl, exec_add]
        let s4 := exec vmem 3 s3
        by_cases hU2 : du.toNat ≤ 3880
        · have hu : ¬(3880 ≤ du.toNat ∧ ¬du.toNat = 3880) := by omega
          have hs4 : s4.pc = 0x802d20 ∧ s4.halted = false ∧
              s4.w0 = du ∧ s4.w1 = dv ∧ s4.w2 = dw ∧ s4.w5 = 120 ∧ s4.w6 = 3880 ∧
              s4.pg1OvrDat = 0x30 ∧ s4.pg2OvrDat = 0x30 ∧ s4.pg3OvrDat = 0x30 := by
            rcases hs3 with ⟨h1, h2, h3, h4, h5, h5r, h6r, h7, h8, h9⟩
            simp [s4, exec, step, h1, h2, h3, h4, h5, h5r, h6r, h7, h8, h9, readReg, condHolds, hu]
          rw [show (35 : Nat) = 32 + 3 by rfl, exec_add]
          let s5 := exec vmem 3 s4
          by_cases hV1 : 120 ≤ dv.toNat
          · have hs5 : s5.pc = 0x802d28 ∧ s5.halted = false ∧
                s5.w0 = du ∧ s5.w1 = dv ∧ s5.w2 = dw ∧ s5.w5 = 120 ∧ s5.w6 = 3880 ∧
                s5.pg1OvrDat = 0x30 ∧ s5.pg2OvrDat = 0x30 ∧ s5.pg3OvrDat = 0x30 := by
              rcases hs4 with ⟨h1, h2, h3, h4, h5, h5r, h6r, h7, h8, h9⟩
              simp [s5, exec, step, h1, h2, h3, h4, h5, h5r, h6r, h7, h8, h9, readReg, condHolds, hV1]
            rw [show (32 : Nat) = 29 + 3 by rfl, exec_add]
            let s6 := exec vmem 3 s5
            by_cases hV2 : dv.toNat ≤ 3880
            · have hv : ¬(3880 ≤ dv.toNat ∧ ¬dv.toNat = 3880) := by omega
              have hs6 : s6.pc = 0x802d30 ∧ s6.halted = false ∧
                  s6.w0 = du ∧ s6.w1 = dv ∧ s6.w2 = dw ∧ s6.w5 = 120 ∧ s6.w6 = 3880 ∧
                  s6.pg1OvrDat = 0x30 ∧ s6.pg2OvrDat = 0x30 ∧ s6.pg3OvrDat = 0x30 := by
                rcases hs5 with ⟨h1, h2, h3, h4, h5, h5r, h6r, h7, h8, h9⟩
                simp [s6, exec, step, h1, h2, h3, h4, h5, h5r, h6r, h7, h8, h9, readReg, condHolds, hv]
              rw [show (29 : Nat) = 26 + 3 by rfl, exec_add]
              let s7 := exec vmem 3 s6
              by_cases hW1 : 120 ≤ dw.toNat
              · have hs7 : s7.pc = 0x802d38 ∧ s7.halted = false ∧
                    s7.w0 = du ∧ s7.w1 = dv ∧ s7.w2 = dw ∧ s7.w5 = 120 ∧ s7.w6 = 3880 ∧
                    s7.pg1OvrDat = 0x30 ∧ s7.pg2OvrDat = 0x30 ∧ s7.pg3OvrDat = 0x30 := by
                  rcases hs6 with ⟨h1, h2, h3, h4, h5, h5r, h6r, h7, h8, h9⟩
                  simp [s7, exec, step, h1, h2, h3, h4, h5, h5r, h6r, h7, h8, h9, readReg, condHolds, hW1]
                rw [show (26 : Nat) = 23 + 3 by rfl, exec_add]
                let s8 := exec vmem 3 s7
                by_cases hW2 : dw.toNat ≤ 3880
                · have hw : ¬(3880 ≤ dw.toNat ∧ ¬dw.toNat = 3880) := by omega
                  have hs8 : s8.pc = 0x802d40 ∧ s8.halted = false ∧
                      s8.w0 = du ∧ s8.w1 = dv ∧ s8.w2 = dw := by
                    rcases hs7 with ⟨h1, h2, h3, h4, h5, h5r, h6r, _, _, _⟩
                    simp [s8, exec, step, h1, h2, h3, h4, h5, h5r, h6r, readReg, condHolds, hw]
                  have ht := enable_tail 6 s8 hs8.1 hs8.2.1
                  rcases hs8 with ⟨_, _, hw0, hw1, hw2⟩
                  rw [hw0, hw1, hw2] at ht
                  exact ⟨ht.1, Or.inr ⟨hOp, hFlt, hU1, hU2, hV1, hV2, hW1, hW2, ht.2⟩⟩
                · have hw : 3880 ≤ dw.toNat ∧ ¬dw.toNat = 3880 := by omega
                  have hs8 : s8.pc = 0x802d88 ∧ s8.halted = false ∧
                      s8.pg1OvrDat = 0x30 ∧ s8.pg2OvrDat = 0x30 ∧ s8.pg3OvrDat = 0x30 := by
                    rcases hs7 with ⟨h1, h2, h3, h4, h5, h5r, h6r, h7, h8, h9⟩
                    simp [s8, exec, step, h1, h2, h3, h4, h5, h5r, h6r, h7, h8, h9, readReg, condHolds, hw]
                  have ht := safe_off_tail 9 s8 hs8.1 hs8.2.1 hs8.2.2.1 hs8.2.2.2.1 hs8.2.2.2.2
                  exact ⟨ht.1, Or.inl ht.2⟩
              · have hs7 : s7.pc = 0x802d88 ∧ s7.halted = false ∧
                    s7.pg1OvrDat = 0x30 ∧ s7.pg2OvrDat = 0x30 ∧ s7.pg3OvrDat = 0x30 := by
                  rcases hs6 with ⟨h1, h2, h3, h4, h5, h5r, h6r, h7, h8, h9⟩
                  simp [s7, exec, step, h1, h2, h3, h4, h5, h5r, h6r, h7, h8, h9, readReg, condHolds, hW1]
                have ht := safe_off_tail 12 s7 hs7.1 hs7.2.1 hs7.2.2.1 hs7.2.2.2.1 hs7.2.2.2.2
                exact ⟨ht.1, Or.inl ht.2⟩
            · have hv : 3880 ≤ dv.toNat ∧ ¬dv.toNat = 3880 := by omega
              have hs6 : s6.pc = 0x802d88 ∧ s6.halted = false ∧
                  s6.pg1OvrDat = 0x30 ∧ s6.pg2OvrDat = 0x30 ∧ s6.pg3OvrDat = 0x30 := by
                rcases hs5 with ⟨h1, h2, h3, h4, h5, h5r, h6r, h7, h8, h9⟩
                simp [s6, exec, step, h1, h2, h3, h4, h5, h5r, h6r, h7, h8, h9, readReg, condHolds, hv]
              have ht := safe_off_tail 15 s6 hs6.1 hs6.2.1 hs6.2.2.1 hs6.2.2.2.1 hs6.2.2.2.2
              exact ⟨ht.1, Or.inl ht.2⟩
          · have hs5 : s5.pc = 0x802d88 ∧ s5.halted = false ∧
                s5.pg1OvrDat = 0x30 ∧ s5.pg2OvrDat = 0x30 ∧ s5.pg3OvrDat = 0x30 := by
              rcases hs4 with ⟨h1, h2, h3, h4, h5, h5r, h6r, h7, h8, h9⟩
              simp [s5, exec, step, h1, h2, h3, h4, h5, h5r, h6r, h7, h8, h9, readReg, condHolds, hV1]
            have ht := safe_off_tail 18 s5 hs5.1 hs5.2.1 hs5.2.2.1 hs5.2.2.2.1 hs5.2.2.2.2
            exact ⟨ht.1, Or.inl ht.2⟩
        · have hu : 3880 ≤ du.toNat ∧ ¬du.toNat = 3880 := by omega
          have hs4 : s4.pc = 0x802d88 ∧ s4.halted = false ∧
              s4.pg1OvrDat = 0x30 ∧ s4.pg2OvrDat = 0x30 ∧ s4.pg3OvrDat = 0x30 := by
            rcases hs3 with ⟨h1, h2, h3, h4, h5, h5r, h6r, h7, h8, h9⟩
            simp [s4, exec, step, h1, h2, h3, h4, h5, h5r, h6r, h7, h8, h9, readReg, condHolds, hu]
          have ht := safe_off_tail 21 s4 hs4.1 hs4.2.1 hs4.2.2.1 hs4.2.2.2.1 hs4.2.2.2.2
          exact ⟨ht.1, Or.inl ht.2⟩
      · have hs3 : s3.pc = 0x802d88 ∧ s3.halted = false ∧
            s3.pg1OvrDat = 0x30 ∧ s3.pg2OvrDat = 0x30 ∧ s3.pg3OvrDat = 0x30 := by
          rcases hs2 with ⟨h1, h2, h3, h4, h5, h7, h8, h9⟩
          simp [s3, exec, step, h1, h2, h3, h4, h5, h7, h8, h9, readReg, writeReg, condHolds, hU1]
        have ht := safe_off_tail 24 s3 hs3.1 hs3.2.1 hs3.2.2.1 hs3.2.2.2.1 hs3.2.2.2.2
        exact ⟨ht.1, Or.inl ht.2⟩
    · have hs2 : s2.pc = 0x802d88 ∧ s2.halted = false ∧
          s2.pg1OvrDat = 0x30 ∧ s2.pg2OvrDat = 0x30 ∧ s2.pg3OvrDat = 0x30 := by
        rcases hs1 with ⟨h1, h2, h3, h4, h5, h6, h7, h8, h9⟩
        simp [s2, exec, step, h1, h2, h3, h4, h5, h6, h7, h8, h9, readReg, condHolds, hFlt]
      have ht := safe_off_tail 29 s2 hs2.1 hs2.2.1 hs2.2.2.1 hs2.2.2.2.1 hs2.2.2.2.2
      exact ⟨ht.1, Or.inl ht.2⟩
  · have hs1 : s1.pc = 0x802d88 ∧ s1.halted = false ∧
        s1.pg1OvrDat = 0x30 ∧ s1.pg2OvrDat = 0x30 ∧ s1.pg3OvrDat = 0x30 := by
      simp [s1, s0, mkInit, exec, step, readReg, condHolds, hOp]
    have ht := safe_off_tail 32 s1 hs1.1 hs1.2.1 hs1.2.2.1 hs1.2.2.2.1 hs1.2.2.2.2
    exact ⟨ht.1, Or.inl ht.2⟩

theorem verified_binary_zero_shoot_through
    (du dv dw ecatState faultMask dt1 dt2 dt3 : UInt32) :
    let s := exec vmem 50 (mkInit du dv dw ecatState faultMask dt1 dt2 dt3)
    (s.pg1OvrH = false ∨ s.pg2OvrH = false ∨ s.pg3OvrH = false) →
    (s.pg1dt = 0x00500050 ∧ s.pg2dt = 0x00500050 ∧ s.pg3dt = 0x00500050) := by
  intro s hEn
  have h := verified_binary_pwm_safety du dv dw ecatState faultMask dt1 dt2 dt3
  rcases h.2 with hSafe | hRun
  · rcases hEn with h1 | h2 | h3
    · exact absurd h1 (by rw [hSafe.1]; decide)
    · exact absurd h2 (by rw [hSafe.2.2.2.1]; decide)
    · exact absurd h3 (by rw [hSafe.2.2.2.2.2.2.1]; decide)
  · exact ⟨hRun.2.2.2.2.2.2.2.2.2.2.2.1,
           hRun.2.2.2.2.2.2.2.2.2.2.2.2.1,
           hRun.2.2.2.2.2.2.2.2.2.2.2.2.2.1⟩

end VerifiedDecodeLemmas

def esmNext (cur req : UInt32) (wdtOk : Bool) (faultMask : UInt32) : UInt32 :=
  let r := req &&& 0x0F
  if !wdtOk || faultMask != 0 then
    if cur == 8 || cur == 4 then 4 else 1
  else if r == 1 then 1
  else if r == 2 then 2
  else if r == 4 then
    if cur == 2 || cur == 4 || cur == 8 then 4 else cur
  else if r == 8 then
    if cur == 4 || cur == 8 then 8 else cur
  else 1

theorem ethercat_esm_fail_closed (cur req faultMask : UInt32) (wdtOk : Bool) :
    (wdtOk = false ∨ faultMask ≠ 0) →
    esmNext cur req wdtOk faultMask ≠ 8 := by
  intro h
  unfold esmNext
  have hCond : (!wdtOk || faultMask != 0) = true := by
    rcases h with hw | hf
    · simp [hw]
    · have : (faultMask != 0) = true := by
        simp [bne_iff_ne, hf]
      simp [this]
  rw [hCond]
  simp only [↓reduceIte]
  split <;> decide

end DsPIC33AKVerify
