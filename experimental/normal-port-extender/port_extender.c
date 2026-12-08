#include "port_extender.h"
#include <string.h>

uint32_t pe_read_u32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

void pe_write_u32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}

uint32_t pe_crc32(const uint8_t *bytes, size_t length)
{
    uint32_t crc = UINT32_MAX;
    size_t i;
    unsigned bit;
    for (i = 0; i < length; ++i) {
        crc ^= bytes[i];
        for (bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^ ((crc & 1u) ? UINT32_C(0xedb88320) : 0u);
    }
    return ~crc;
}

void pe_make_request(uint8_t request[PE_FRAME_SIZE], uint8_t opcode,
                     uint32_t session, uint32_t sequence, uint32_t arg)
{
    memset(request, 0, PE_FRAME_SIZE);
    request[0] = 'P'; request[1] = 'E'; request[2] = PE_VERSION;
    request[3] = opcode;
    pe_write_u32(request + 8, session);
    pe_write_u32(request + 12, sequence);
    pe_write_u32(request + 16, arg);
    pe_write_u32(request + 44, pe_crc32(request, 44));
}

static void encode(pe_t *pe, const pe_result_t *r)
{
    uint8_t *p = pe->next_reply;
    unsigned i;
    memset(p, 0, PE_FRAME_SIZE);
    p[0] = 'P'; p[1] = 'R'; p[2] = PE_VERSION; p[3] = r->opcode;
    p[4] = (uint8_t)r->status; p[5] = (uint8_t)r->phase;
    p[6] = (uint8_t)((pe->armed ? PE_FLAG_ARMED : 0u) |
             (pe->faulted ? PE_FLAG_FAULT : 0u) |
             (pe->safe_confirmed ? PE_FLAG_SAFE_CONFIRMED : 0u) |
             (pe->host_session && !pe->session ? PE_FLAG_NEEDS_SESSION : 0u));
    p[7] = (uint8_t)pe->health;
    pe_write_u32(p + 8, pe->session);
    pe_write_u32(p + 12, r->sequence);
    pe_write_u32(p + 16, pe->accepted_sequence);
    pe_write_u32(p + 20, pe->applied_sequence);
    for (i = 0; i < 4; ++i) pe_write_u32(p + 24 + 4 * i, r->data[i]);
    pe_write_u32(p + 40, (uint32_t)(int32_t)r->hal_status);
    pe_write_u32(p + 44, pe_crc32(p, 44));
}

static void reject(pe_t *pe, uint8_t opcode, uint32_t sequence, pe_status_t status)
{
    pe_result_t r = {0};
    r.opcode = opcode; r.sequence = sequence; r.status = status;
    r.phase = PE_FAILED;
    encode(pe, &r);
}

/* Try every owned output even if an earlier one fails. Success reports only
 * native API acknowledgement, never electrical/HIL proof.
 */
static mcu_hal_status_t make_safe(pe_t *pe)
{
    mcu_hal_status_t first = MCU_HAL_OK, status;
    pe->armed = false;
    if ((pe->profile.capabilities & PE_CAP_GPIO) &&
        pe->profile.gpio_config.direction == MCU_HAL_GPIO_OUTPUT) {
        status = pe->gpio_ready ? mcu_hal_gpio_write(pe->profile.gpio_pin,
                 pe->profile.gpio_safe_level) : MCU_HAL_ESTATE;
        if (status != MCU_HAL_OK) first = status;
    }
    if (pe->profile.capabilities & PE_CAP_PWM) {
        status = pe->pwm_ready ? mcu_hal_pwm_stop(pe->profile.pwm_instance,
                 pe->profile.pwm_channel) : MCU_HAL_ESTATE;
        if (status != MCU_HAL_OK && first == MCU_HAL_OK) first = status;
    }
    pe->safe_confirmed = first == MCU_HAL_OK;
    if (!pe->safe_confirmed) pe->faulted = true;
    return first;
}

static void fail(pe_t *pe, pe_status_t status, mcu_hal_status_t native)
{
    mcu_hal_status_t safe = make_safe(pe);
    pe->health = status;
    /* Completed command outcomes are immutable. An asynchronous lease/clock
     * failure is current health, not a retroactive failure of an ADC snapshot
     * or an already-applied write. Pending commands do fail without execution.
     */
    if (pe->pending || pe->accepted_sequence == 0u) {
        pe->result.status = status;
        pe->result.phase = PE_FAILED;
        memset(pe->result.data, 0, sizeof(pe->result.data));
        pe->result.hal_status = native != MCU_HAL_OK ? native : safe;
    }
    pe->pending = false;
    encode(pe, &pe->result);
}

void pe_report_hardware_fault(pe_t *pe, mcu_hal_status_t cause)
{
    if (!pe || !pe->initialized) return;
    pe->faulted = true;
    fail(pe, PE_HAL_ERROR, cause == MCU_HAL_OK ? MCU_HAL_ESTATE : cause);
}

static bool check_time(pe_t *pe, mcu_hal_tick_t *now)
{
    mcu_hal_status_t status = mcu_hal_time_now(now);
    if (status != MCU_HAL_OK) {
        pe->faulted = true;
        fail(pe, PE_HAL_ERROR, status);
        return false;
    }
    if (pe->armed && mcu_hal_timeout_expired(*now, pe->activity,
                                           pe->profile.lease_ticks)) {
        fail(pe, PE_EXPIRED, MCU_HAL_OK);
        return false;
    }
    return true;
}

static bool profile_valid(const pe_profile_t *p)
{
    if ((p->capabilities & ~(PE_CAP_GPIO | PE_CAP_PWM | PE_CAP_ADC | PE_CAP_TOUCH)) ||
        !mcu_hal_timeout_is_valid(p->lease_ticks)) return false;
    if ((p->capabilities & PE_CAP_GPIO) &&
        (p->gpio_config.analog ||
         (p->gpio_config.direction != MCU_HAL_GPIO_INPUT &&
          p->gpio_config.direction != MCU_HAL_GPIO_OUTPUT) ||
         (p->gpio_config.drive != MCU_HAL_GPIO_PUSH_PULL &&
          p->gpio_config.drive != MCU_HAL_GPIO_OPEN_DRAIN))) return false;
    if ((p->capabilities & PE_CAP_PWM) &&
        (!p->pwm_config.frequency_hz ||
         p->pwm_config.duty_ppm > MCU_HAL_PWM_DUTY_SCALE_PPM ||
         !mcu_hal_timeout_is_valid(p->pwm_config.timeout_ticks) ||
         p->pwm_config.timeout_ticks >= p->lease_ticks)) return false;
    if ((p->capabilities & PE_CAP_ADC) &&
        (!p->adc_full_scale || !p->adc_config.reference_uv ||
         !mcu_hal_timeout_is_valid(p->adc_config.timeout_ticks) ||
         p->adc_config.timeout_ticks >= p->lease_ticks)) return false;
    if (p->capabilities & PE_CAP_TOUCH) {
        mcu_hal_touch_caps_t caps;
        if (mcu_hal_touch_capabilities(p->touch, &caps) != MCU_HAL_OK) return false;
    } else if (p->touch) return false;
    return true;
}

mcu_hal_status_t pe_init(pe_t *pe, const pe_profile_t *profile, uint32_t session)
{
    mcu_hal_status_t status;
    mcu_hal_pwm_actual_t actual;
    mcu_hal_gpio_config_t gpio;
    if (!pe) return MCU_HAL_EINVAL;
    memset(pe, 0, sizeof(*pe));
    if (!profile || !session || !profile_valid(profile)) return MCU_HAL_EINVAL;
    if (!mcu_hal_time_is_bound()) return MCU_HAL_ESTATE;
    pe->profile = *profile; pe->session = session; pe->initialized = true;
    if (profile->capabilities & PE_CAP_GPIO) {
        gpio = profile->gpio_config;
        gpio.initial_level = profile->gpio_safe_level;
        status = mcu_hal_gpio_configure(profile->gpio_pin, &gpio);
        if (status != MCU_HAL_OK) goto error;
        pe->gpio_ready = true;
    }
    if (profile->capabilities & PE_CAP_PWM) {
        status = mcu_hal_pwm_open(profile->pwm_instance, profile->pwm_channel,
                                 &profile->pwm_config, &actual);
        if (status != MCU_HAL_OK) goto error;
        pe->pwm_ready = true;
    }
    if (profile->capabilities & PE_CAP_ADC) {
        status = mcu_hal_adc_open(profile->adc_instance, &profile->adc_config);
        if (status != MCU_HAL_OK) goto error;
        pe->adc_ready = true;
    }
    status = make_safe(pe);
    if (status != MCU_HAL_OK) goto error;
    /* The initial pipeline reply is genuine discovery, not a zero-filled
     * frame that could be mistaken for a valid zero-capability HELLO reply.
     */
    pe->result.data[0] = profile->capabilities;
    pe->result.data[1] = profile->lease_ticks;
    pe->result.data[2] = mcu_hal_time_resolution_us();
    pe->result.data[3] = (profile->capabilities & PE_CAP_ADC) ? profile->adc_full_scale : 0;
    encode(pe, &pe->result);
    return MCU_HAL_OK;
error:
    pe->faulted = true;
    fail(pe, PE_HAL_ERROR, status);
    return status;
}

mcu_hal_status_t pe_init_host_session(pe_t *pe, const pe_profile_t *profile)
{
    /* No frame can be received until the externally serialized init returns. */
    mcu_hal_status_t status = pe_init(pe, profile, 1u);
    if (status == MCU_HAL_OK) {
        pe->host_session = true;
        pe->session = 0u;
        encode(pe, &pe->result);
    }
    return status;
}

static pe_status_t validate_command(const pe_t *pe, uint8_t op, uint32_t arg)
{
    uint32_t cap = 0;
    if (op < PE_ARM || op > PE_TOUCH_RAW || op == PE_SESSION) return PE_UNSUPPORTED;
    if (op >= PE_TOUCH_CAPS) {
        mcu_hal_touch_caps_t caps;
        if (!(pe->profile.capabilities & PE_CAP_TOUCH)) return PE_UNSUPPORTED;
        if (mcu_hal_touch_capabilities(pe->profile.touch, &caps) != MCU_HAL_OK)
            return PE_UNSUPPORTED;
        if ((op == PE_TOUCH_CAPS && arg > caps.scroller_count) ||
            ((op == PE_TOUCH_SAMPLE || op == PE_TOUCH_MASKS) && arg) ||
            (op == PE_TOUCH_SCROLLER && arg >= caps.scroller_count) ||
            (op == PE_TOUCH_RAW && (arg >= MCU_HAL_TOUCH_MAX_SENSORS ||
             !(caps.sensor_mask & (UINT32_C(1) << arg))))) return PE_RANGE;
        if (op == PE_TOUCH_RAW && !(caps.features & MCU_HAL_TOUCH_CAP_RAW))
            return PE_UNSUPPORTED;
        return PE_OK;
    }
    if ((op == PE_GPIO_WRITE && arg > 1u) ||
        (op == PE_PWM_DUTY && arg > MCU_HAL_PWM_DUTY_SCALE_PPM) ||
        (op != PE_GPIO_WRITE && op != PE_PWM_DUTY && arg != 0u)) return PE_RANGE;
    if (op == PE_GPIO_WRITE || op == PE_GPIO_READ) cap = PE_CAP_GPIO;
    if (op >= PE_PWM_DUTY && op <= PE_PWM_STOP) cap = PE_CAP_PWM;
    if (op == PE_ADC_READ) cap = PE_CAP_ADC;
    if (cap && !(pe->profile.capabilities & cap)) return PE_UNSUPPORTED;
    if (op == PE_GPIO_WRITE &&
        pe->profile.gpio_config.direction != MCU_HAL_GPIO_OUTPUT) return PE_UNSUPPORTED;
    if (pe->faulted && op != PE_DISARM) return PE_FAULTED;
    if ((op == PE_GPIO_WRITE || op == PE_PWM_DUTY || op == PE_PWM_START ||
         op == PE_KEEPALIVE) && !pe->armed) return PE_NOT_ARMED;
    return PE_OK;
}

void pe_spi_snapshot_reply(const pe_t *pe, uint8_t reply[PE_FRAME_SIZE])
{
    if (pe && reply) memcpy(reply, pe->next_reply, PE_FRAME_SIZE);
}

void pe_spi_submit_frame(pe_t *pe, const uint8_t *p, size_t length)
{
    uint32_t session, seq, arg;
    uint8_t op;
    size_t i;
    pe_status_t status;
    pe_result_t hello = {0};
    mcu_hal_tick_t now;
    if (!pe) return;
    if (!pe->initialized) { reject(pe, 0, 0, PE_NOT_INITIALIZED); return; }
    /* Enforce the lease even on malformed or stale traffic. */
    (void)check_time(pe, &now);
    if (!p || length != PE_FRAME_SIZE || p[0] != 'P' || p[1] != 'E' ||
        p[2] != PE_VERSION || pe_read_u32(p + 44) != pe_crc32(p, 44)) {
        reject(pe, 0, 0, PE_BAD_FRAME); return;
    }
    op = p[3]; session = pe_read_u32(p + 8); seq = pe_read_u32(p + 12);
    arg = pe_read_u32(p + 16);
    for (i = 4; i < 44; ++i) {
        if ((i < 8 || i >= 20) && p[i] != 0u) {
            reject(pe, op, seq, PE_BAD_FRAME); return;
        }
    }
    if (op == PE_HELLO) {
        if (session || seq || arg) { reject(pe, op, seq, PE_BAD_FRAME); return; }
        hello.opcode = PE_HELLO;
        hello.data[0] = pe->profile.capabilities;
        hello.data[1] = pe->profile.lease_ticks;
        hello.data[2] = mcu_hal_time_resolution_us();
        hello.data[3] = (pe->profile.capabilities & PE_CAP_ADC) ?
                       pe->profile.adc_full_scale : 0;
        encode(pe, &hello); return;
    }
    if (op == PE_SESSION) {
        if (!pe->host_session) { reject(pe, op, seq, PE_UNSUPPORTED); return; }
        if (!session || seq || arg) { reject(pe, op, seq, PE_BAD_FRAME); return; }
        if (pe->faulted || !pe->safe_confirmed) {
            reject(pe, op, seq, PE_FAULTED); return;
        }
        if (pe->session && (session != pe->session || pe->accepted_sequence)) {
            reject(pe, op, seq, PE_BAD_SESSION); return;
        }
        pe->session = session;
        memset(&pe->result, 0, sizeof(pe->result));
        pe->result.opcode = PE_SESSION;
        pe->result.phase = PE_APPLIED;
        encode(pe, &pe->result);
        return;
    }
    if (!pe->session) { reject(pe, op, seq, PE_BAD_SESSION); return; }
    if (session != pe->session) { reject(pe, op, seq, PE_BAD_SESSION); return; }
    if (op == PE_STATUS) {
        if (seq || arg) { reject(pe, op, seq, PE_BAD_FRAME); return; }
        encode(pe, &pe->result); return;
    }
    if (seq && seq == pe->accepted_sequence) {
        if (memcmp(p, pe->last_request, PE_FRAME_SIZE) == 0) encode(pe, &pe->result);
        else reject(pe, op, seq, PE_BAD_SEQUENCE);
        return;
    }
    if (!seq || pe->accepted_sequence == UINT32_MAX ||
        seq != pe->accepted_sequence + 1u) {
        reject(pe, op, seq, PE_BAD_SEQUENCE); return;
    }
    if (pe->pending) { reject(pe, op, seq, PE_BUSY); return; }
    status = validate_command(pe, op, arg);
    if (status != PE_OK) { reject(pe, op, seq, status); return; }
    memcpy(pe->last_request, p, PE_FRAME_SIZE);
    pe->accepted_sequence = seq; pe->pending = true;
    memset(&pe->result, 0, sizeof(pe->result));
    pe->result.opcode = op; pe->result.sequence = seq;
    pe->result.phase = PE_ACCEPTED;
    /* Acceptance, duplicate retries and read-only queries do not renew lease. */
    encode(pe, &pe->result);
}

void pe_service_inputs(pe_t *pe)
{
    mcu_hal_tick_t now;
    if (!pe || !pe->initialized || !(pe->profile.capabilities & PE_CAP_TOUCH)) return;
    if (!check_time(pe, &now)) return;
    (void)mcu_hal_touch_service(pe->profile.touch);
    (void)check_time(pe, &now);
}

void pe_service(pe_t *pe)
{
    mcu_hal_tick_t now;
    mcu_hal_status_t status = MCU_HAL_OK;
    mcu_hal_pwm_actual_t actual = {0};
    uint32_t arg;
    uint16_t raw = 0;
    bool level = false;
    uint8_t op;
    bool was_armed;
    mcu_hal_tick_t old_activity;
    if (!pe || !pe->initialized) return;
    if (!check_time(pe, &now)) return;
    /* Touch is input-only and has its own health. A failed acquisition never
     * turns a previous detection into a fresh key release. Keep output lease
     * enforcement running even when this provider has no data or fails.
     */
    if (pe->profile.capabilities & PE_CAP_TOUCH) {
        (void)mcu_hal_touch_service(pe->profile.touch);
        if (!check_time(pe, &now)) return;
    }
    if (!pe->pending) return;
    was_armed = pe->armed; old_activity = pe->activity;
    op = pe->result.opcode; arg = pe_read_u32(pe->last_request + 16);
    switch (op) {
    case PE_ARM:
        /* ARM never restores prior output levels or starts PWM. */
        status = make_safe(pe);
        break;
    case PE_DISARM: status = make_safe(pe); break;
    case PE_KEEPALIVE: break;
    case PE_GPIO_WRITE:
        pe->safe_confirmed = false;
        status = mcu_hal_gpio_write(pe->profile.gpio_pin, arg != 0u); break;
    case PE_GPIO_READ:
        status = mcu_hal_gpio_read(pe->profile.gpio_pin, &level);
        pe->result.data[0] = level ? 1u : 0u; break;
    case PE_PWM_DUTY:
        pe->safe_confirmed = false;
        status = mcu_hal_pwm_set_duty(pe->profile.pwm_instance,
                  pe->profile.pwm_channel, arg, &actual);
        pe->result.data[0] = actual.actual_frequency_hz;
        pe->result.data[1] = actual.actual_duty_ppm;
        pe->result.data[2] = actual.period_ticks;
        pe->result.data[3] = actual.compare_ticks;
        break;
    case PE_PWM_START:
        pe->safe_confirmed = false;
        status = mcu_hal_pwm_start(pe->profile.pwm_instance, pe->profile.pwm_channel);
        break;
    case PE_PWM_STOP:
        status = mcu_hal_pwm_stop(pe->profile.pwm_instance, pe->profile.pwm_channel);
        break;
    case PE_ADC_READ:
        status = mcu_hal_adc_read_raw(pe->profile.adc_instance,
                  pe->profile.adc_channel, &raw);
        if (status == MCU_HAL_OK) {
            status = mcu_hal_adc_raw_to_uv(raw, pe->profile.adc_full_scale,
                      pe->profile.adc_config.reference_uv, &pe->result.data[3]);
            pe->result.data[0] = raw;
            pe->result.data[1] = pe->profile.adc_full_scale;
            pe->result.data[2] = pe->profile.adc_config.reference_uv;
        }
        break;
    case PE_TOUCH_CAPS: {
        mcu_hal_touch_caps_t caps;
        status = mcu_hal_touch_capabilities(pe->profile.touch, &caps);
        if (status != MCU_HAL_OK) break;
        if (!arg) {
            pe->result.data[0] = caps.features; pe->result.data[1] = caps.sensor_mask;
            pe->result.data[2] = caps.button_mask; pe->result.data[3] = caps.scroller_count;
        } else {
            const mcu_hal_touch_scroller_cap_t *c = &caps.scrollers[arg - 1u];
            pe->result.data[0] = arg - 1u; pe->result.data[1] = c->kind;
            pe->result.data[2] = c->sensor_mask; pe->result.data[3] = c->position_bits;
        }
        break;
    }
    case PE_TOUCH_SAMPLE:
        pe->touch_latched = false;
        status = mcu_hal_touch_read(pe->profile.touch, &pe->touch_snapshot);
        if (status == MCU_HAL_OK) {
            pe->touch_latched = true;
            pe->result.data[0] = pe->touch_snapshot.generation;
            pe->result.data[1] = pe->touch_snapshot.frame.buttons;
            pe->result.data[2] = pe->touch_snapshot.frame.valid_sensors;
            pe->result.data[3] = pe->touch_snapshot.published_at;
        }
        break;
    case PE_TOUCH_MASKS:
    case PE_TOUCH_SCROLLER:
    case PE_TOUCH_RAW:
        /* Detail queries intentionally inspect the last latched sample, even
         * if a newer live acquisition completed. They never mean "current".
         * generation + published_at in SAMPLE identify that immutable group.
         */
        if (!pe->touch_latched) { status = MCU_HAL_EBUSY; break; }
        pe->result.data[0] = pe->touch_snapshot.generation;
        if (op == PE_TOUCH_MASKS) {
            pe->result.data[1] = pe->touch_snapshot.frame.valid_sensors;
            pe->result.data[2] = pe->touch_snapshot.frame.calibrating_sensors;
            pe->result.data[3] = pe->touch_snapshot.frame.fault_sensors;
        } else if (op == PE_TOUCH_SCROLLER) {
            const mcu_hal_touch_scroller_t *s = &pe->touch_snapshot.frame.scrollers[arg];
            pe->result.data[1] = arg;
            pe->result.data[2] = (s->valid ? 1u : 0u) | (s->detected ? 2u : 0u);
            pe->result.data[3] = s->position;
        } else {
            if (!(pe->touch_snapshot.frame.valid_sensors & (UINT32_C(1) << arg))) {
                status = MCU_HAL_EBUSY; break;
            }
            pe->result.data[1] = arg;
            pe->result.data[2] = pe->touch_snapshot.frame.signal[arg];
            pe->result.data[3] = pe->touch_snapshot.frame.reference[arg];
        }
        break;
    default: status = MCU_HAL_ENOTSUP; break;
    }
    if (status != MCU_HAL_OK && op >= PE_TOUCH_CAPS) {
        pe->pending = false;
        pe->result.phase = PE_FAILED;
        pe->result.status = status == MCU_HAL_EBUSY ? PE_BUSY :
            (status == MCU_HAL_ETIMEOUT ? PE_TOUCH_STALE : PE_HAL_ERROR);
        pe->result.hal_status = status;
        memset(pe->result.data, 0, sizeof(pe->result.data));
        /* Touch failure is diagnostic; it does not arm/renew/change outputs. */
        (void)check_time(pe, &now);
        encode(pe, &pe->result);
        return;
    }
    if (status != MCU_HAL_OK) {
        pe->faulted = true;
        fail(pe, PE_HAL_ERROR, status); return;
    }
    /* A synchronous HAL operation may cross the lease deadline. Do not report
     * applied or renew a lease after that deadline; command effects may already
     * have occurred before safe-state recovery. There is no rollback claim.
     */
    status = mcu_hal_time_now(&now);
    if (status != MCU_HAL_OK) {
        pe->faulted = true; fail(pe, PE_HAL_ERROR, status); return;
    }
    if (was_armed && mcu_hal_timeout_expired(now, old_activity, pe->profile.lease_ticks)) {
        fail(pe, PE_EXPIRED, MCU_HAL_OK); return;
    }
    if (op == PE_ARM) {
        pe->armed = true; pe->activity = now; pe->health = PE_OK;
    } else if (op == PE_KEEPALIVE) {
        pe->activity = now;
    } else if (op == PE_DISARM && !pe->faulted) {
        pe->health = PE_OK;
    }
    pe->pending = false;
    pe->result.phase = PE_APPLIED;
    pe->applied_sequence = pe->accepted_sequence;
    encode(pe, &pe->result);
}
