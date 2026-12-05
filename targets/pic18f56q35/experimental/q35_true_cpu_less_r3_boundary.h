#ifndef Q35_TRUE_CPU_LESS_R3_BOUNDARY_H
#define Q35_TRUE_CPU_LESS_R3_BOUNDARY_H

#include <stdint.h>

#define Q35_TRUE_CPU_LESS_R3_VERSION_MAJOR UINT8_C(0)
#define Q35_TRUE_CPU_LESS_R3_VERSION_MINOR UINT8_C(3)
#define Q35_TRUE_CPU_LESS_R3_VERSION_PATCH UINT8_C(0)

/*
 * Exact PIC18F56Q35 / EV55P36A integration boundary.
 *
 * Without Q35_TRUE_CPU_LESS_R3_HAVE_GENERATED_CLB, initialize() deliberately
 * returns zero and leaves every application output safe.  This prevents an
 * architecture-only build from being mistaken for a deployable Port Extender.
 *
 * A successful generated implementation must configure every runtime path in
 * hardware, leave all interrupt enables off, and then return one.  The CPU
 * subsequently remains in Idle/Sleep permanently.
 */
uint8_t q35_true_cpu_less_r3_initialize(void);
void q35_true_cpu_less_r3_safe_stop(void);
void q35_true_cpu_less_r3_idle_forever(void);

#endif
