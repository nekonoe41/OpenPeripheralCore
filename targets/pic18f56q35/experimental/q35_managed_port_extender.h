#ifndef Q35_MANAGED_PORT_EXTENDER_H
#define Q35_MANAGED_PORT_EXTENDER_H

#include <stdint.h>

#include "q35_managed_protocol.h"

#define Q35_MANAGED_IMPLEMENTATION_VERSION_MAJOR UINT8_C(1)
#define Q35_MANAGED_IMPLEMENTATION_VERSION_MINOR UINT8_C(1)
#define Q35_MANAGED_IMPLEMENTATION_VERSION_PATCH UINT8_C(0)

#define Q35_MANAGED_LEASE_TICK_MS UINT8_C(10)
#define Q35_MANAGED_LEASE_TICKS UINT8_C(10)
#define Q35_MANAGED_LEASE_MS UINT16_C(100)

/*
 * Managed Port Extender for PIC18F56Q35 / EV55P36A.
 *
 * The command/response protocol is fixed-size and full duplex. The response
 * shifted during transaction N describes the last command accepted before N;
 * the response prepared after transaction N is observed during N+1.
 *
 * This mode intentionally uses CPU service at SS end-of-frame and at the
 * 10 ms safety lease tick. The existing q35_hw_endpoint v2.3 remains the
 * zero-CPU hardware-only benchmark.
 */
uint8_t q35_managed_port_extender_initialize(void);
void q35_managed_port_extender_safe_stop(void);
void q35_managed_port_extender_idle_forever(void);

#endif
