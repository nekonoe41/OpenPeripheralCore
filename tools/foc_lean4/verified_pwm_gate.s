    .text
    .global _verified_pwm_gate
    .align 2
_verified_pwm_gate:
    ; w0=du, w1=dv, w2=dw, w3=ecat_state, w4=fault_mask
    cp.l    w3, #8
    bra     NZ, .Lsafe_off
    cp.l    w4, #0
    bra     NZ, .Lsafe_off

    ; Enforce hardware duty bounds [120, 3880] on all 3 phases
    mov.l   #120, w5
    mov.l   #3880, w6
    cp.l    w0, w5
    bra     LTU, .Lsafe_off
    cp.l    w0, w6
    bra     GTU, .Lsafe_off
    cp.l    w1, w5
    bra     LTU, .Lsafe_off
    cp.l    w1, w6
    bra     GTU, .Lsafe_off
    cp.l    w2, w5
    bra     LTU, .Lsafe_off
    cp.l    w2, w6
    bra     GTU, .Lsafe_off

    ; Re-assert 500 ns dead-time floor (DTL=80, DTH=80 => 0x00500050)
    mov.l   #0x00500050, w5
    mov.l   w5, 0x10bc
    mov.l   w5, 0x1130
    mov.l   w5, 0x11a4

    ; Write verified duties to PG1DC, PG2DC, PG3DC
    mov.l   w0, 0x1098
    mov.l   w1, 0x110c
    mov.l   w2, 0x1180

    ; Release hardware overrides (OVRENH=0, OVRENL=0) and trigger UPDREQ
    bclr.b  0x105e, #5
    bclr.b  0x105e, #4
    bclr.b  0x10d2, #5
    bclr.b  0x10d2, #4
    bclr.b  0x1146, #5
    bclr.b  0x1146, #4
    bset.b  0x1054, #3
    bset.b  0x10c8, #3
    bset.b  0x113c, #3
    return

.Lsafe_off:
    ; Fail-closed: OVRDAT=0, OVRENH=1, OVRENL=1, UPDREQ=1 on PG1..PG3
    mov.sl  #0xcf, w0
    and.b   0x105d, w0
    bset.b  0x105e, #5
    bset.b  0x105e, #4
    and.b   0x10d1, w0
    bset.b  0x10d2, #5
    bset.b  0x10d2, #4
    and.b   0x1145, w0
    bset.b  0x1146, #5
    bset.b  0x1146, #4
    bset.b  0x1054, #3
    bset.b  0x10c8, #3
    bset.b  0x113c, #3
    return
