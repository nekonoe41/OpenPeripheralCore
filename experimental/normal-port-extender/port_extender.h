#ifndef NORMAL_PORT_EXTENDER_H
#define NORMAL_PORT_EXTENDER_H

/* Experimental application protocol, NOT a new portable HAL contract.
 * All calls are externally serialized, task-context only. No ISR or DMA claims.
 */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "mcu_hal/adc.h"
#include "mcu_hal/gpio.h"
#include "mcu_hal/pwm.h"
#include "mcu_hal/touch.h"

#define PE_FRAME_SIZE 48u
#define PE_VERSION 1u
#define PE_CAP_GPIO UINT32_C(1)
#define PE_CAP_PWM UINT32_C(2)
#define PE_CAP_ADC UINT32_C(4)
#define PE_CAP_TOUCH UINT32_C(8)
#define PE_FLAG_ARMED 1u
#define PE_FLAG_FAULT 2u
#define PE_FLAG_SAFE_CONFIRMED 4u
#define PE_FLAG_NEEDS_SESSION 8u

typedef enum {
    PE_HELLO = 0, PE_STATUS = 1, PE_ARM = 2, PE_DISARM = 3,
    PE_KEEPALIVE = 4, PE_GPIO_WRITE = 5, PE_GPIO_READ = 6,
    PE_PWM_DUTY = 7, PE_PWM_START = 8, PE_PWM_STOP = 9, PE_ADC_READ = 10,
    PE_SESSION = 11, PE_TOUCH_CAPS = 12, PE_TOUCH_SAMPLE = 13,
    PE_TOUCH_MASKS = 14, PE_TOUCH_SCROLLER = 15, PE_TOUCH_RAW = 16
} pe_opcode_t;

typedef enum {
    PE_OK = 0, PE_BAD_FRAME, PE_BAD_SESSION, PE_BUSY, PE_BAD_SEQUENCE,
    PE_NOT_ARMED, PE_UNSUPPORTED, PE_RANGE, PE_HAL_ERROR, PE_EXPIRED,
    PE_FAULTED, PE_NOT_INITIALIZED, PE_TOUCH_STALE
} pe_status_t;

typedef enum { PE_IDLE = 0, PE_ACCEPTED, PE_APPLIED, PE_FAILED } pe_phase_t;

/* Exactly one logical resource of each enabled kind. Zero capabilities are
 * legal. Tokens, pin conflicts, ADC width/reference and PWM routing belong to
 * the exact board/image authority, never to untrusted wire input.
 */
typedef struct {
    uint32_t capabilities;
    mcu_hal_tick_t lease_ticks;
    mcu_hal_gpio_t gpio_pin;
    mcu_hal_gpio_config_t gpio_config;
    bool gpio_safe_level;
    uint8_t pwm_instance, pwm_channel;
    mcu_hal_pwm_config_t pwm_config;
    uint8_t adc_instance, adc_channel;
    uint16_t adc_full_scale;
    mcu_hal_adc_config_t adc_config;
    /* Borrowed initialized provider; lifetime exceeds this service. Touch owns
     * its acquisition resources. Board must exclude conflicting native ADC etc. */
    mcu_hal_touch_t *touch;
} pe_profile_t;

typedef struct {
    pe_status_t status;
    pe_phase_t phase;
    uint8_t opcode;
    uint32_t sequence;
    uint32_t data[4];
    mcu_hal_status_t hal_status;
} pe_result_t;

/* Caller-owned static storage; members are private implementation state. */
typedef struct {
    pe_profile_t profile;
    uint32_t session, accepted_sequence, applied_sequence;
    mcu_hal_tick_t activity;
    bool initialized, armed, faulted, safe_confirmed, pending;
    bool gpio_ready, pwm_ready, adc_ready;
    bool host_session;
    bool touch_latched;
    mcu_hal_touch_snapshot_t touch_snapshot;
    uint8_t last_request[PE_FRAME_SIZE];
    uint8_t next_reply[PE_FRAME_SIZE];
    pe_result_t result;
    pe_status_t health;
} pe_t;

/* Bind native monotonic time first. Use a fresh nonzero session for each boot
 * and each reinitialization, never reuse a token within the replay horizon.
 * This freshness is board responsibility; a session is NOT authentication.
 * Initialize once per exclusive peripheral ownership lifetime.
 */
mcu_hal_status_t pe_init(pe_t *pe, const pe_profile_t *profile, uint32_t session);

/* Evaluation-only boot: configure safe outputs and advertise session zero.
 * The exclusive host must reserve a non-reused token in its journal, then send
 * SESSION(token, sequence=0, arg=0) before ordinary commands. No flash writes.
 * Session can be adopted only once per boot; SESSION never arms outputs.
 * This removes the board's persistent-counter dependency, but cannot reject
 * replay of a captured SESSION + ARM stream across a device reset. Use a
 * clean single-host link and disconnected loads; host storage/power-loss
 * freshness also requires separate qualification. This is not authentication
 * or a production cross-reset replay guarantee. pe_init retains its contract.
 */
mcu_hal_status_t pe_init_host_session(pe_t *pe, const pe_profile_t *profile);

/* Process one accepted command and enforce the cooperative output lease.
 * Call regularly even with no SPI traffic. Native operations may block within
 * their native deadlines; this is not an independent hardware safety watchdog.
 */
void pe_service(pe_t *pe);
/* Progress an input provider even with no commands and while CS is selected.
 * Each provider step must fit the board's measured/bench polling budget. */
void pe_service_inputs(pe_t *pe);
/* Exact-target clock/resource guard. This does not wait on the broken clock;
 * native safe callbacks must themselves terminate when the timebase is lost. */
void pe_report_hardware_fault(pe_t *pe, mcu_hal_status_t cause);

/* Service-only framing boundary. Exact-target polling slave drivers live in
 * separate normal-extender images; these functions are not ISR/DMA-safe.
 * The board transport snapshots a prepared reply before CS, then hands an
 * immutable complete CS frame to the
 * serialized owner after CS. An N-byte transaction clocks N bytes both ways;
 * exactly PE_FRAME_SIZE clocks are required. Reply is for a PREVIOUS frame.
 * Transport overrun/truncation must be reported with length != PE_FRAME_SIZE.
 * No aliasing between pe and frame buffers is allowed.
 */
void pe_spi_snapshot_reply(const pe_t *pe, uint8_t reply[PE_FRAME_SIZE]);
void pe_spi_submit_frame(pe_t *pe, const uint8_t *request, size_t length);

/* Host/shared wire helpers: endian-explicit, CRC-32/ISO-HDLC. No packed structs.
 * Request arg is the GPIO level or duty_ppm; all other request payload is zero.
 */
uint32_t pe_crc32(const uint8_t *bytes, size_t length);
uint32_t pe_read_u32(const uint8_t *bytes);
void pe_write_u32(uint8_t *bytes, uint32_t value);
void pe_make_request(uint8_t request[PE_FRAME_SIZE], uint8_t opcode,
                     uint32_t session, uint32_t sequence, uint32_t arg);

#endif
