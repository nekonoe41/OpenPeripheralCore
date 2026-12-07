-- G09 Fixture: Lean 4 formal proof input
theorem pwm_gate_bounds (duty limit : Nat) (h : duty <= limit) : duty <= limit := h
