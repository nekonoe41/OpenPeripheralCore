#ifndef PE_MTCH2120_H
#define PE_MTCH2120_H

/* Experimental external-device driver, not a portable HAL or board binding.
 * Independently implemented from DS40002613E; no vendor source is included.
 * All entry points are serialized task-context calls. No heap or wait loops.
 */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define MTCH2120_CHANNELS 12u
#define MTCH2120_CHANNEL_MASK UINT16_C(0x0fff)
#define MTCH2120_DEVICE_ID UINT8_C(0x0b)
#define MTCH2120_REVIEWED_VERSION UINT8_C(0x10)
#define MTCH2120_CAP_BUTTONS UINT32_C(1)
#define MTCH2120_CAP_RAW_DIAGNOSTICS UINT32_C(2)

typedef enum {
    MTCH2120_OK = 0, MTCH2120_PENDING, MTCH2120_BAD_ARGUMENT,
    MTCH2120_BUSY, MTCH2120_NOT_READY, MTCH2120_WRONG_DEVICE,
    MTCH2120_UNREVIEWED_VERSION, MTCH2120_UNSUPPORTED_CONFIG,
    MTCH2120_DEVICE_FAULT, MTCH2120_VERIFY_FAILED,
    MTCH2120_NACK, MTCH2120_ARBITRATION, MTCH2120_TIMEOUT,
    MTCH2120_IO_ERROR, MTCH2120_NO_SAMPLE, MTCH2120_STALE,
    MTCH2120_INCONSISTENT, MTCH2120_CANCELLED, MTCH2120_CALIBRATING
} mtch2120_status_t;

typedef enum {
    MTCH2120_BUS_OK = 0, MTCH2120_BUS_PENDING, MTCH2120_BUS_NACK,
    MTCH2120_BUS_ARBITRATION, MTCH2120_BUS_TIMEOUT, MTCH2120_BUS_IO
} mtch2120_bus_status_t;

/* start is called exactly once per attempt. It returns OK only after the
 * complete transaction has finished, or PENDING for poll to progress it.
 * start/poll/cancel must be bounded, nonblocking and externally serialized.
 * Buffers remain owned by this driver and stable until completion/cancel.
 * Reads: tx is two address bytes, repeated START, rx bytes, final NACK + STOP.
 * Writes: tx contains address then payload, ending in STOP (never chain writes).
 * addr7 is unshifted. The transport preserves NACK/arbitration/timeout/I/O.
 * cancel releases the bus and buffers before returning, with no later write.
 */
typedef struct {
    void *context;
    mtch2120_bus_status_t (*start)(void *context, uint8_t addr7,
        const uint8_t *tx, size_t tx_length, uint8_t *rx, size_t rx_length);
    mtch2120_bus_status_t (*poll)(void *context);
    void (*cancel)(void *context);
} mtch2120_transport_t;

typedef struct {
    uint8_t address;                 /* 0x20 or 0x21, set by ADDR_SEL */
    uint16_t button_mask;            /* selected, already enabled electrodes */
    uint32_t operation_timeout_ms;   /* one deadline including all retries */
    uint32_t sample_max_age_ms;
    uint8_t read_retries;            /* 0..3 across the whole operation */
} mtch2120_profile_t;

typedef struct {
    uint8_t device_id, version;
    uint32_t features;               /* exact 24-bit DFT, not driver caps */
    uint16_t saved_crc;              /* observation only, never verified */
    uint16_t device_status, device_control, enabled_mask, gpio_mask;
    bool crc_input_erratum_possible; /* conservative: any enabled GPIO */
} mtch2120_identity_t;

typedef struct {
    uint32_t sequence, started_ms, completed_ms;
    uint16_t button_mask, buttons;
    uint16_t signal[MTCH2120_CHANNELS], reference[MTCH2120_CHANNELS];
    bool valid, raw_valid;
    /* Raw banks are separate reads, never an atomic scan/centroid frame. */
    bool raw_atomic;
} mtch2120_snapshot_t;

/* Runtime tuning only: does not enable/disable electrodes, save NVM, reset,
 * change GPIO/shield/low-power/lumps, or claim settings survive power loss.
 * If easy_tune is true, thresholds are ignored. Manual thresholds require ET
 * already disabled by a reviewed provisioning/calibration flow. Disabling ET
 * at runtime requires calibrating every button (DS40002613E section 3.8.1),
 * so this driver rejects an ET-on -> ET-off request before any write.
 */
typedef struct {
    bool easy_tune;
    uint8_t measurement_period_ms;   /* 0..250; hardware may extend it */
    uint8_t detect_integration;
    uint8_t threshold[MTCH2120_CHANNELS];
} mtch2120_config_t;

/* Caller-owned storage. Fields below are private except through getters. */
typedef struct {
    mtch2120_transport_t bus;
    mtch2120_profile_t profile;
    mtch2120_identity_t identity;
    mtch2120_snapshot_t sample, staging;
    mtch2120_config_t config;
    mtch2120_status_t status;
    uint32_t started_ms, sequence;
    uint16_t control, state_buttons;
    uint8_t tx[4], rx[24], sensor_control[16];
    uint8_t operation, step, retries, channel, expected;
    size_t tx_length, rx_length;
    bool initialized, ready, active, in_flight, prepared, raw_requested;
    bool configuration_verified;
} mtch2120_t;

/* init does no I/O. Call probe after the device has booted; 250 ms is a
 * datasheet typical boot time, not a guaranteed maximum. Call probe again to
 * recover from a fault. Reinitialization while active is forbidden; cancel.
 */
mtch2120_status_t mtch2120_init(mtch2120_t *device,
    const mtch2120_transport_t *transport, const mtch2120_profile_t *profile);
mtch2120_status_t mtch2120_probe(mtch2120_t *device, uint32_t now_ms);
mtch2120_status_t mtch2120_request_snapshot(mtch2120_t *device,
    uint32_t now_ms, bool include_raw_diagnostics);
mtch2120_status_t mtch2120_configure(mtch2120_t *device,
    const mtch2120_config_t *config, uint32_t now_ms);
/* now_ms must come from a monotonic clock and progress during transfers.
 * Durations are <2^31 ms and successive observations <2^31 ms apart.
 * At most one start/poll/cancel callback runs per service call. No sleeps.
 */
mtch2120_status_t mtch2120_service(mtch2120_t *device, uint32_t now_ms);
void mtch2120_cancel(mtch2120_t *device);
uint32_t mtch2120_capabilities(const mtch2120_t *device);
mtch2120_status_t mtch2120_get_identity(const mtch2120_t *device,
    mtch2120_identity_t *identity);
/* Clears output on any failure. Repeated gets do not create a new sample.
 * Sequence denotes successful host acquisitions, not MTCH scan generations.
 */
mtch2120_status_t mtch2120_get_snapshot(const mtch2120_t *device,
    uint32_t now_ms, mtch2120_snapshot_t *snapshot);

#endif
