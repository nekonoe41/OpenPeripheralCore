#!/usr/bin/env python3
"""Independent FOC Oracle for OpenPeripheralCore (G02).

Compares public Q15 FOC (`src/core/foc_core.c`) against:
  1. Pure high-precision mathematical reference (Python Decimal / float64)
  2. Upstream `mjbots/moteus` reference model
     URL:     https://github.com/mjbots/moteus
     SHA:     dfd74db65ce33b8e8a7bd9c37afc32e2ed7a1fe5
     License: Apache-2.0
"""

from __future__ import annotations

import math
import os
import subprocess
import sys
from dataclasses import dataclass
from decimal import Decimal, getcontext
from pathlib import Path

getcontext().prec = 50

Q15 = Decimal(32768)
SQRT3 = Decimal(3).sqrt()
HALF = Decimal("0.5")
TWO_PI = 2.0 * math.pi
K_PI = 3.141592653589793
K_2PI = 6.283185307179586
K_SQRT3 = 1.7320508075688772
K_SQRT3_4 = 0.86602540378

PERIOD = 4000
MIN_DUTY = 120
MAX_DUTY = PERIOD - MIN_DUTY
HALF_PER = PERIOD // 2
SCALE = HALF_PER - MIN_DUTY
PI_LIMIT = 24000


# ---------------------------------------------------------------------------
# 1. Pure High-Precision Math Oracle (Decimal + float64 trig)
# ---------------------------------------------------------------------------
def pure_wrap_u16(angle_u16: int, step_u16: int) -> tuple[int, float, float]:
    u16 = (angle_u16 + step_u16) & 0xFFFF
    theta_0_2pi = TWO_PI * u16 / 65536.0
    theta_negpi_pi = ((theta_0_2pi + math.pi) % TWO_PI) - math.pi
    return u16, theta_0_2pi, theta_negpi_pi


def pure_foc_step(
    ia: int,
    ib: int,
    id_ref: int,
    iq_ref: int,
    angle_u16: int,
    kp: int,
    ki: int,
    int_d: Decimal,
    int_q: Decimal,
    out_limit: int = PI_LIMIT,
) -> dict:
    _, th_0_2pi, th_negpi_pi = pure_wrap_u16(angle_u16, 0)
    # Verify 0..2pi and -pi..pi wrap equivalence
    assert abs(math.sin(th_0_2pi) - math.sin(th_negpi_pi)) < 1e-14
    assert abs(math.cos(th_0_2pi) - math.cos(th_negpi_pi)) < 1e-14

    s = Decimal.from_float(math.sin(th_0_2pi))
    c = Decimal.from_float(math.cos(th_0_2pi))

    # Balanced amplitude-invariant Clarke (ic = -ia - ib)
    i_alpha = Decimal(ia)
    i_beta = (Decimal(ia) + Decimal(2) * Decimal(ib)) / SQRT3

    # Park
    id_val = i_alpha * c + i_beta * s
    iq_val = -i_alpha * s + i_beta * c

    # Discrete PI with box clamp & conditional integration (matching OPC topology)
    def pi_box(err: Decimal, integral: Decimal) -> tuple[Decimal, Decimal]:
        p = (Decimal(kp) * err) / Q15
        di = (Decimal(ki) * err) / Q15
        lim = Decimal(out_limit)
        next_i = max(-lim, min(lim, integral + di))
        out = p + next_i
        if out > lim:
            return lim, integral
        if out < -lim:
            return -lim, integral
        return out, next_i

    vd, new_int_d = pi_box(Decimal(id_ref) - id_val, int_d)
    vq, new_int_q = pi_box(Decimal(iq_ref) - iq_val, int_q)

    # Inverse Park
    v_alpha = vd * c - vq * s
    v_beta = vd * s + vq * c

    # True Inverse Clarke: vb = (-v_alpha + sqrt(3)*v_beta)/2
    va = v_alpha
    vb = (-v_alpha + SQRT3 * v_beta) * HALF
    vc = (-v_alpha - SQRT3 * v_beta) * HALF

    # SVPWM min-max zero-sequence injection
    voff = (min(va, vb, vc) + max(va, vb, vc)) * HALF
    va_s = max(Decimal(-32767), min(Decimal(32767), va - voff))
    vb_s = max(Decimal(-32767), min(Decimal(32767), vb - voff))
    vc_s = max(Decimal(-32767), min(Decimal(32767), vc - voff))

    def to_duty(v: Decimal) -> float:
        d = float(Decimal(HALF_PER) + (v * Decimal(SCALE)) / Q15)
        return max(float(MIN_DUTY), min(float(MAX_DUTY), d))

    return {
        "id": float(id_val),
        "iq": float(iq_val),
        "vd": float(vd),
        "vq": float(vq),
        "int_d": new_int_d,
        "int_q": new_int_q,
        "v_alpha": float(v_alpha),
        "v_beta": float(v_beta),
        "va": float(va),
        "vb": float(vb),
        "vc": float(vc),
        "du": to_duty(va_s),
        "dv": to_duty(vb_s),
        "dw": to_duty(vc_s),
    }


# ---------------------------------------------------------------------------
# 2. Upstream mjbots/moteus Reference Model (SHA dfd74db6..., Apache-2.0)
# ---------------------------------------------------------------------------
def moteus_wrap_zero_to_two_pi(x: float) -> float:
    divisor = int(x / K_2PI)
    mod = x - divisor * K_2PI
    return mod if mod >= 0.0 else mod + K_2PI


def moteus_wrap_neg_pi_to_pi(x: float) -> float:
    if -K_PI <= x <= K_PI:
        return x
    w = moteus_wrap_zero_to_two_pi(x)
    return (w - K_2PI) if w > K_PI else w


def moteus_radians_to_q31(x: float) -> int:
    scaled = x / K_2PI
    i = int(scaled)
    mod = scaled - i
    if mod < 0.0:
        mod += 1.0
    val = int(((mod - 1.0) if mod > 0.5 else mod) * 4294967296.0)
    # Signed 32-bit wrap
    return ((val + 0x80000000) & 0xFFFFFFFF) - 0x80000000


def moteus_foc_step(
    ia: float,
    ib: float,
    id_ref: float,
    iq_ref: float,
    theta_rad: float,
    kp: float,
    ki: float,
    int_d: float,
    int_q: float,
    max_v: float = float(PI_LIMIT),
    output_sign: float = 1.0,
) -> dict:
    # fw/foc.h Cordic (host path)
    q31 = moteus_radians_to_q31(theta_rad)
    th_q31 = q31 * K_PI * (1.0 / 2147483648.0)
    s, c = math.sin(th_q31), math.cos(th_q31)

    # fw/foc.h ClarkTransform + ParkTransform (balanced ic = -ia - ib)
    ic = -ia - ib
    x = (2.0 * ia - ib - ic) * (1.0 / 3.0)
    y = (ib - ic) * (1.0 / K_SQRT3)
    id_val = c * x + s * y
    iq_val = output_sign * (c * y - s * x)

    # Cross-check against fw/foc.h DqTransform
    dq_d = (2.0 / 3.0) * (
        ia * c + (K_SQRT3_4 * s - 0.5 * c) * ib + (-K_SQRT3_4 * s - 0.5 * c) * ic
    )
    dq_q = output_sign * (2.0 / 3.0) * (
        -s * ia - (-K_SQRT3_4 * c - 0.5 * s) * ib - (K_SQRT3_4 * c - 0.5 * s) * ic
    )
    assert abs(id_val - dq_d) < 1e-6 and abs(iq_val - dq_q) < 1e-6

    # fw/simple_pi.h: error = measured - desired, command = -1 * (p + integral)
    # Using period_s = 1.0 with discrete ki_q15/32768 for unit-step parity.
    err_d = id_val - id_ref
    err_q = iq_val - iq_ref
    new_int_d = int_d + err_d * ki
    new_int_q = int_q + err_q * ki
    denorm_vd = -1.0 * (kp * err_d + new_int_d)
    denorm_vq = -1.0 * (kp * err_q + new_int_q)

    # fw/bldc_servo_control.h limit_to_max_voltage (d-axis priority circular limit)
    if denorm_vd * denorm_vd + denorm_vq * denorm_vq < max_v * max_v:
        vd, vq = denorm_vd, denorm_vq
    else:
        vd = max(-max_v, min(max_v, denorm_vd))
        q_max = math.sqrt(max(0.0, max_v * max_v - vd * vd))
        vq = max(-q_max, min(q_max, denorm_vq))

    # Back-calculation anti-windup (fw/bldc_servo_control.h:1205-1223)
    if vd != denorm_vd:
        new_int_d = -vd - kp * err_d
    if vq != denorm_vq:
        new_int_q = -vq - kp * err_q
    new_int_d = max(-max_v, min(max_v, new_int_d))
    new_int_q = max(-max_v, min(max_v, new_int_q))

    # fw/foc.h InverseParkTransform + InverseClarkTransform
    v_alpha = c * vd - s * (output_sign * vq)
    v_beta = c * (output_sign * vq) + s * vd
    va = v_alpha
    vb = (-v_alpha + K_SQRT3 * v_beta) * 0.5
    vc = (-v_alpha - K_SQRT3 * v_beta) * 0.5

    # fw/bldc_servo_control.h ISR_CalculateBalancedPwm + LimitPwm
    # Normalize Q15 voltage onto OPC modulation scale so duties are comparable:
    # duty = 0.5 + (v - voff) / Vbus_eff, with Vbus_eff = 32768 / (0.5 - min_pwm)
    min_pwm = MIN_DUTY / PERIOD
    max_pwm = 1.0 - min_pwm
    vbus_eff = 32768.0 / (0.5 - min_pwm)
    pa, pb, pc = va / vbus_eff, vb / vbus_eff, vc / vbus_eff
    offset = 0.5 * (min(pa, pb, pc) + max(pa, pb, pc)) - 0.5
    du = max(min_pwm, min(max_pwm, pa - offset)) * PERIOD
    dv = max(min_pwm, min(max_pwm, pb - offset)) * PERIOD
    dw = max(min_pwm, min(max_pwm, pc - offset)) * PERIOD

    return {
        "id": id_val,
        "iq": iq_val,
        "vd": vd,
        "vq": vq,
        "int_d": new_int_d,  # Note: opposite sign vs OPC integral!
        "int_q": new_int_q,
        "du": du,
        "dv": dv,
        "dw": dw,
    }


# ---------------------------------------------------------------------------
# 3. C Runner Compilation & Driver (builds into /tmp, zero repo artifacts)
# ---------------------------------------------------------------------------
@dataclass
class StepOut:
    rc: int
    angle: int
    id_meas: int
    iq_meas: int
    int_d: int
    int_q: int
    du: int
    dv: int
    dw: int
    fault: int
    enabled: int


class CRunner:
    def __init__(self, repo_root: Path) -> None:
        build_dir = Path(os.environ.get("G02_BUILD_DIR", str(repo_root.parent)))
        self.bin_path = build_dir / f".g02_foc_runner_{os.getpid()}"
        cmd = [
            "cc",
            "-std=c11",
            "-Wall",
            "-Wextra",
            "-Werror",
            "-O2",
            f"-I{repo_root / 'include'}",
            str(repo_root / "src/core/foc_core.c"),
            str(repo_root / "contrib/gemini/G02/foc_runner.c"),
            "-o",
            str(self.bin_path),
        ]
        print("[BUILD]", " ".join(cmd))
        res = subprocess.run(cmd, capture_output=True, text=True)
        if res.stdout:
            print(res.stdout, end="")
        if res.stderr:
            print(res.stderr, end="", file=sys.stderr)
        if res.returncode != 0:
            raise RuntimeError(f"compile failed with rc={res.returncode}")
        self.proc = subprocess.Popen(
            [str(self.bin_path)],
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
        )

    def _cmd(self, line: str) -> list[str]:
        assert self.proc.stdin and self.proc.stdout
        self.proc.stdin.write(line + "\n")
        self.proc.stdin.flush()
        out = self.proc.stdout.readline().strip()
        return out.split()

    def init(self, per: int, dt: int, kp: int, ki: int) -> tuple[int, int, int, int]:
        t = self._cmd(f"INIT {per} {dt} {kp} {ki}")
        return int(t[1]), int(t[2]), int(t[3]), int(t[4])

    def init_null(self) -> int:
        return int(self._cmd("INIT_NULL")[1])

    def step_null(self) -> int:
        return int(self._cmd("STEP_NULL")[1])

    def set_angle(self, u16: int) -> int:
        return int(self._cmd(f"SET_ANGLE {u16}")[1])

    def step(
        self, ia: int, ib: int, vbus: int, id_ref: int, iq_ref: int, astep: int, en: int
    ) -> StepOut:
        t = self._cmd(f"STEP {ia} {ib} {vbus} {id_ref} {iq_ref} {astep} {en}")
        return StepOut(*(int(x) for x in t[1:]))

    def close(self) -> None:
        if self.proc.stdin:
            self.proc.stdin.close()
        self.proc.wait(timeout=5)
        if self.bin_path.exists():
            self.bin_path.unlink()


# ---------------------------------------------------------------------------
# 4. Test Suite Execution
# ---------------------------------------------------------------------------
def main() -> int:
    repo_root = Path(__file__).resolve().parents[3]
    runner = CRunner(repo_root)
    failures: list[str] = []

    def check(cond: bool, msg: str) -> None:
        if not cond:
            failures.append(msg)
            print(f"[FAIL] {msg}")

    try:
        print("\n=== [A] Clarke / Park / InvPark / InvClarke / SVPWM (Single-Step) ===")
        header = (
            f"{'Case':<22} | {'OPC(id,iq)':<15} | {'Math(id,iq)':<17} | "
            f"{'OPC(du,dv,dw)':<18} | {'Math(du,dv,dw)':<18} | {'Mot(du,dv,dw)':<18} | Note"
        )
        print(header)
        print("-" * len(header))

        # (name, angle, ia, ib, id_ref, iq_ref, kp, ki, note)
        single_cases = [
            ("clarke_park_0deg", 0, 10000, -5000, 10000, 0, 16384, 0, "ia=10k,ib=-5k => id=10k,iq=0"),
            ("clarke_park_90deg", 16384, 0, 8660, 0, 0, 0, 0, "ib=8660 => i_beta=10k => id=10k"),
            ("clarke_park_180deg", 32768, 10000, -5000, 0, 0, 0, 0, "sign flip: id=-10k"),
            ("clarke_park_270deg", 49152, 0, 8660, 0, 0, 0, 0, "sign flip: id=-10k"),
            ("mid_lut_trunc_128", 128, 10000, -5000, 0, 0, 0, 0, "8-bit LUT truncates 128->0"),
            ("inv_pure_d_0deg", 0, 0, 0, 16000, 0, 32768, 0, "vd=16k,vq=0 => v_beta=0 (match)"),
            ("inv_pure_q_0deg", 0, 0, 0, 0, 16000, 32768, 0, "vd=0,vq=16k => v_beta=16k (0.5x BUG!)"),
            ("inv_pure_d_90deg", 16384, 0, 0, 16000, 0, 32768, 0, "vd=16k@90deg => v_beta=16k (0.5x BUG!)"),
            ("inv_mixed_45deg", 8192, 0, 0, 12000, 12000, 32768, 0, "v_alpha=0,v_beta=16970 (0.5x BUG!)"),
            ("inv_neg_q_0deg", 0, 0, 0, 0, -16000, 32768, 0, "negative vq sign check (0.5x BUG!)"),
            ("boundary_id_clamp", 16384, 28000, 28000, 0, 0, 0, 0, "id=48496 -> id_meas clamped 32767"),
        ]

        for name, ang, ia, ib, id_r, iq_r, kp, ki, note in single_cases:
            rc, *_ = runner.init(PERIOD, 80, kp, ki)
            check(rc == 0, f"{name}: init rc={rc}")
            runner.set_angle(ang)
            o = runner.step(ia, ib, 2000, id_r, iq_r, 0, 1)
            p = pure_foc_step(ia, ib, id_r, iq_r, ang, kp, ki, Decimal(0), Decimal(0))
            m = moteus_foc_step(
                float(ia), float(ib), float(id_r), float(iq_r),
                TWO_PI * ang / 65536.0, kp / 32768.0, ki / 32768.0, 0.0, 0.0,
            )
            print(
                f"{name:<22} | ({o.id_meas:6d},{o.iq_meas:6d}) | ({p['id']:7.1f},{p['iq']:7.1f}) | "
                f"({o.du:4d},{o.dv:4d},{o.dw:4d}) | ({p['du']:4.0f},{p['dv']:4.0f},{p['dw']:4.0f}) | "
                f"({m['du']:4.0f},{m['dv']:4.0f},{m['dw']:4.0f}) | {note}"
            )
            # Assertions separating quantization vs known structural diffs
            if name == "mid_lut_trunc_128":
                # 128 u16 = 0.703 deg; OPC truncates idx=0 => iq=0, math iq=-122.7
                check(o.iq_meas == 0 and abs(p["iq"] - (-122.7)) < 1.0, f"{name}: LUT truncation check")
            elif name == "boundary_id_clamp":
                check(o.id_meas == 32767 and p["id"] > 48000, f"{name}: id_meas clamp check")
            else:
                check(abs(o.id_meas - p["id"]) <= 3.0, f"{name}: id math err {o.id_meas} vs {p['id']}")
                check(abs(o.iq_meas - p["iq"]) <= 3.0, f"{name}: iq math err {o.iq_meas} vs {p['iq']}")
                check(abs(p["id"] - m["id"]) <= 1e-2, f"{name}: math vs moteus id")
                check(abs(p["iq"] - m["iq"]) <= 1e-2, f"{name}: math vs moteus iq")

            if name == "inv_pure_d_0deg":
                # v_beta == 0 -> OPC, Pure Math, moteus all match within 2 ticks
                check(abs(o.du - p["du"]) <= 2 and abs(o.dv - p["dv"]) <= 2, f"{name}: pure_d duty match")
                check(abs(p["du"] - m["du"]) <= 1 and abs(p["dv"] - m["dv"]) <= 1, f"{name}: math vs moteus duty")
            elif name in ("inv_pure_q_0deg", "inv_pure_d_90deg", "inv_neg_q_0deg"):
                # Quantify the exact 0.5x v_beta defect in foc_core.c:156-157:
                # OPC dv-dw is half of Pure Math / moteus dv-dw
                opc_span = o.dv - o.dw
                math_span = p["dv"] - p["dw"]
                check(abs(opc_span - 0.5 * math_span) <= 3.0, f"{name}: expected 0.5x v_beta span")
                check(abs(p["dv"] - m["dv"]) <= 1.0, f"{name}: math vs moteus match")

        print("\n=== [B] Angle Wrap (0..65535 & -pi..pi equivalence) ===")
        runner.init(PERIOD, 80, 0, 0)
        runner.set_angle(65530)
        o_wrap1 = runner.step(10000, -5000, 2000, 0, 0, 10, 1)  # 65530+10 -> 4
        runner.set_angle(0)
        o_wrap2 = runner.step(10000, -5000, 2000, 0, 0, 65535, 1)  # 0+65535 -> 65535
        w_moteus_pos = moteus_wrap_neg_pi_to_pi(TWO_PI * 65535 / 65536.0)
        print(f"wrap_fwd: 65530+10 -> elec_angle_u16={o_wrap1.angle} (expect 4), id={o_wrap1.id_meas}")
        print(f"wrap_bwd: 0+65535  -> elec_angle_u16={o_wrap2.angle} (expect 65535), moteus_negpi={w_moteus_pos:.6f} rad")
        check(o_wrap1.angle == 4, f"wrap_fwd angle={o_wrap1.angle}")
        check(o_wrap2.angle == 65535, f"wrap_bwd angle={o_wrap2.angle}")
        check(abs(w_moteus_pos - (-TWO_PI / 65536.0)) < 1e-6, "moteus WrapNegPiToPi")

        print("\n=== [C] PI Control, Saturation & Anti-Windup (OPC vs Math vs moteus) ===")
        # C1: Multi-step unsaturated + positive saturation (box freeze vs moteus back-calc)
        runner.init(PERIOD, 80, 16384, 8192)  # kp=0.5, ki=0.25
        p_id, p_iq = Decimal(0), Decimal(0)
        m_id, m_iq = 0.0, 0.0
        for step_idx in range(1, 5):
            o = runner.step(0, 0, 2000, 20000, 0, 0, 1)
            p = pure_foc_step(0, 0, 20000, 0, 0, 16384, 8192, p_id, p_iq)
            p_id, p_iq = p["int_d"], p["int_q"]
            m = moteus_foc_step(0.0, 0.0, 20000.0, 0.0, 0.0, 0.5, 0.25, m_id, m_iq)
            m_id, m_iq = m["int_d"], m["int_q"]
            print(
                f"PI_sat step {step_idx}: OPC(int_d={o.int_d:6d}, du={o.du}) | "
                f"Math(int_d={float(p_id):7.1f}, vd={p['vd']:7.1f}) | "
                f"moteus(int_d={m_id:8.1f}, vd={m['vd']:7.1f})"
            )
        # Step 1: p=10k, i=5k -> out=15k (int=5k)
        # Step 2: p=10k, i=10k -> out=20k (int=10k)
        # Step 3: p=10k, i=15k -> out=25k > 24k -> OPC freezes int=10k! moteus back-calcs int=-14k!
        check(o.int_d == 10000, f"OPC conditional integration freeze expected 10000, got {o.int_d}")
        check(abs(m_id - (-14000.0)) < 1.0, f"moteus back-calc expected -14000, got {m_id}")

        # C2: Box clamp (OPC) vs D-axis priority circular clamp (moteus)
        # kp=32768 (1.0), ki=0, id_ref=20000, iq_ref=20000 -> |v|=28284 > 24000
        runner.init(PERIOD, 80, 32768, 0)
        o_box = runner.step(0, 0, 2000, 20000, 20000, 0, 1)
        m_circ = moteus_foc_step(0.0, 0.0, 20000.0, 20000.0, 0.0, 1.0, 0.0, 0.0, 0.0)
        print(
            f"Clamp_geom: OPC(box vd=20k,vq=20k -> du={o_box.du},dv={o_box.dv},dw={o_box.dw}) | "
            f"moteus(d-prio circ vd={m_circ['vd']:.0f},vq={m_circ['vq']:.1f} -> "
            f"du={m_circ['du']:.0f},dv={m_circ['dv']:.0f},dw={m_circ['dw']:.0f})"
        )
        check(abs(m_circ["vd"] - 20000.0) < 1e-3 and abs(m_circ["vq"] - math.sqrt(24000**2 - 20000**2)) < 1.0,
              "moteus d-priority circular clamp")

        print("\n=== [D] Negative / Fault / Boundary Cases ===")
        neg_results = []
        neg_results.append(("init_null", runner.init_null(), -1))
        neg_results.append(("init_bad_period_399", runner.init(399, 80, 0, 0)[0], -1))
        neg_results.append(("init_bad_deadtime_79", runner.init(4000, 79, 0, 0)[0], -1))
        runner.init(PERIOD, 80, 8192, 512)
        neg_results.append(("step_null", runner.step_null(), -1))

        # Valid boundary vbus=512, vbus=3900, ia=28000
        o_vb_lo = runner.step(28000, -14000, 512, 0, 0, 0, 1)
        neg_results.append(("boundary_vbus_512_ok", o_vb_lo.rc, 0))
        o_vb_hi = runner.step(-28000, 14000, 3900, 0, 0, 0, 1)
        neg_results.append(("boundary_vbus_3900_ok", o_vb_hi.rc, 0))

        # Disable outputs -> safe 50% duty, integrals zeroed
        o_dis = runner.step(0, 0, 2000, 10000, 10000, 0, 0)
        neg_results.append(("disable_outputs_en0", o_dis.enabled, 0))
        neg_results.append(("disable_outputs_du2000", o_dis.du, 2000))

        # Faults: OC (+28001, -32768), UVLO (511), OVLO (3901) + latched persistence
        runner.init(PERIOD, 80, 8192, 512)
        o_oc = runner.step(28001, 0, 2000, 0, 0, 0, 1)
        neg_results.append(("fault_oc_pos_rc", o_oc.rc, -9))
        neg_results.append(("fault_oc_pos_mask", o_oc.fault, 0x01))
        # Latched fault stays disabled even on valid inputs
        o_latch = runner.step(0, 0, 2000, 10000, 0, 0, 1)
        neg_results.append(("fault_latched_en0", o_latch.enabled, 0))

        runner.init(PERIOD, 80, 8192, 512)
        o_oc_min = runner.step(-32768, 0, 2000, 0, 0, 0, 1)
        neg_results.append(("fault_oc_int16min", o_oc_min.fault, 0x01))

        runner.init(PERIOD, 80, 8192, 512)
        o_uv = runner.step(0, 0, 511, 0, 0, 0, 1)
        neg_results.append(("fault_uvlo_511", o_uv.fault, 0x04))

        runner.init(PERIOD, 80, 8192, 512)
        o_ov = runner.step(0, 0, 3901, 0, 0, 0, 1)
        neg_results.append(("fault_ovlo_3901", o_ov.fault, 0x02))

        for label, actual, expect in neg_results:
            status = "PASS" if actual == expect else "FAIL"
            print(f"{label:<24}: actual={actual:<6d} expect={expect:<6d} [{status}]")
            check(actual == expect, f"{label}: actual={actual} expect={expect}")

    finally:
        runner.close()

    if failures:
        print(f"\nSUMMARY: {len(failures)} FAILED")
        return 1
    print("\nSUMMARY: ALL CHECKS PASSED (including quantified Inverse-Clarke v_beta 0.5x & moteus convention diffs)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
