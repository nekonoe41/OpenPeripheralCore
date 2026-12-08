#include "mtch2120.h"
#include <string.h>

enum { OP_NONE, OP_PROBE, OP_SAMPLE, OP_CONFIG };
enum { REG_ID = 0x0000, REG_STATUS = 0x0100, REG_BUTTON = 0x0102,
       REG_SIGNAL = 0x0200, REG_REFERENCE = 0x0300, REG_STATE = 0x0400,
       REG_SENSOR = 0x0e00, REG_THRESHOLD = 0x1200, REG_PERIOD = 0x1600,
       REG_DI = 0x1607, REG_CONTROL = 0x1f00, REG_GPIO = 0x2100 };
#define CONTROL_ET UINT16_C(0x0100)
#define CONTROL_DS UINT16_C(0x0008)
#define CONTROL_LP UINT16_C(0x0002)
#define CONTROL_COMMANDS UINT16_C(0x3801)
#define STATUS_ERRORS UINT16_C(0x0700)

static uint16_t read16(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static mtch2120_status_t finish(mtch2120_t *d, mtch2120_status_t status)
{
    d->status = status;
    d->active = d->in_flight = d->prepared = false;
    if (status != MTCH2120_OK) {
        d->sample.valid = false;
        /* A failed write may have changed a partial configuration. Require
         * a fresh probe; do not silently assert rollback or retry the write. */
        if (d->operation != OP_SAMPLE || status == MTCH2120_DEVICE_FAULT)
            d->ready = false;
        if (d->operation == OP_CONFIG) d->configuration_verified = false;
    }
    d->operation = OP_NONE;
    return status;
}

static mtch2120_status_t start_operation(mtch2120_t *d, uint8_t op,
                                        uint32_t now_ms)
{
    if (d == NULL || !d->initialized) return MTCH2120_BAD_ARGUMENT;
    if (d->active) return MTCH2120_BUSY;
    if (op != OP_PROBE && !d->ready) return MTCH2120_NOT_READY;
    d->operation = op;
    d->started_ms = now_ms;
    d->step = d->retries = d->channel = 0;
    d->active = true;
    d->in_flight = d->prepared = false;
    d->sample.valid = false;
    d->status = MTCH2120_PENDING;
    return d->status;
}

mtch2120_status_t mtch2120_init(mtch2120_t *d,
    const mtch2120_transport_t *bus, const mtch2120_profile_t *profile)
{
    if (d == NULL || bus == NULL || profile == NULL || bus->start == NULL ||
        bus->poll == NULL || bus->cancel == NULL ||
        (profile->address != 0x20 && profile->address != 0x21) ||
        profile->button_mask == 0 ||
        (profile->button_mask & (uint16_t)~MTCH2120_CHANNEL_MASK) != 0 ||
        profile->operation_timeout_ms == 0 ||
        profile->operation_timeout_ms >= UINT32_C(0x80000000) ||
        profile->sample_max_age_ms == 0 ||
        profile->sample_max_age_ms >= UINT32_C(0x80000000) ||
        profile->read_retries > 3)
        return MTCH2120_BAD_ARGUMENT;
    memset(d, 0, sizeof(*d));
    d->bus = *bus;
    d->profile = *profile;
    d->initialized = true;
    d->status = MTCH2120_NOT_READY;
    return MTCH2120_OK;
}

mtch2120_status_t mtch2120_probe(mtch2120_t *d, uint32_t now_ms)
{
    mtch2120_status_t s = start_operation(d, OP_PROBE, now_ms);
    if (s == MTCH2120_PENDING) {
        d->ready = d->configuration_verified = false;
        memset(&d->identity, 0, sizeof(d->identity));
    }
    return s;
}

mtch2120_status_t mtch2120_request_snapshot(mtch2120_t *d,
    uint32_t now_ms, bool raw)
{
    mtch2120_status_t s = start_operation(d, OP_SAMPLE, now_ms);
    if (s == MTCH2120_PENDING) {
        d->raw_requested = raw;
        memset(&d->staging, 0, sizeof(d->staging));
        d->staging.started_ms = now_ms;
        d->staging.button_mask = d->profile.button_mask;
    }
    return s;
}

mtch2120_status_t mtch2120_configure(mtch2120_t *d,
    const mtch2120_config_t *config, uint32_t now_ms)
{
    mtch2120_status_t s;
    if (config == NULL || config->measurement_period_ms > 250)
        return MTCH2120_BAD_ARGUMENT;
    s = start_operation(d, OP_CONFIG, now_ms);
    if (s == MTCH2120_PENDING) {
        d->config = *config;
        d->configuration_verified = false;
    }
    return s;
}

static void read_register(mtch2120_t *d, uint16_t reg, size_t count)
{
    d->tx[0] = (uint8_t)(reg >> 8);
    d->tx[1] = (uint8_t)reg;
    d->tx_length = 2;
    d->rx_length = count;
    memset(d->rx, 0, sizeof(d->rx));
    d->prepared = true;
}

static void write_register(mtch2120_t *d, uint16_t reg, uint16_t value,
                           size_t count)
{
    read_register(d, reg, 0);
    d->tx[2] = (uint8_t)value;
    d->tx[3] = (uint8_t)(value >> 8);
    d->tx_length = 2 + count;
}

static void prepare(mtch2120_t *d)
{
    if (d->operation == OP_PROBE) {
        static const uint16_t regs[] = {REG_ID, REG_STATUS, REG_CONTROL,
                                        REG_SENSOR, REG_GPIO};
        static const uint8_t counts[] = {7, 2, 2, 16, 2};
        read_register(d, regs[d->step], counts[d->step]);
    } else if (d->operation == OP_SAMPLE) {
        static const uint16_t regs[] = {REG_STATUS, REG_SIGNAL, REG_REFERENCE,
                                        REG_STATE, REG_BUTTON};
        static const uint8_t counts[] = {2, 24, 24, 12, 2};
        read_register(d, regs[d->step], counts[d->step]);
    } else {
        switch (d->step) {
        case 0: read_register(d, REG_CONTROL, 2); break;
        case 1: write_register(d, REG_CONTROL, d->control, 2); break;
        case 2: read_register(d, REG_CONTROL, 2); break;
        case 3:
            write_register(d, REG_PERIOD, d->config.measurement_period_ms, 1);
            break;
        case 4: read_register(d, REG_PERIOD, 1); break;
        case 5: write_register(d, REG_DI, d->config.detect_integration, 1); break;
        case 6: read_register(d, REG_DI, 1); break;
        case 7:
            write_register(d, (uint16_t)(REG_THRESHOLD + d->channel),
                           d->config.threshold[d->channel], 1);
            break;
        default:
            read_register(d, (uint16_t)(REG_THRESHOLD + d->channel), 1);
            break;
        }
    }
}

static bool next_channel(mtch2120_t *d)
{
    while (d->channel < MTCH2120_CHANNELS &&
           (d->profile.button_mask & (uint16_t)(1u << d->channel)) == 0)
        ++d->channel;
    return d->channel < MTCH2120_CHANNELS;
}

static mtch2120_status_t probe_completed(mtch2120_t *d)
{
    unsigned i;
    switch (d->step) {
    case 0:
        d->identity.device_id = d->rx[0];
        d->identity.version = d->rx[1];
        d->identity.features = (uint32_t)d->rx[2] |
            ((uint32_t)d->rx[3] << 8) | ((uint32_t)d->rx[4] << 16);
        d->identity.saved_crc = read16(d->rx + 5);
        if (d->identity.device_id != MTCH2120_DEVICE_ID)
            return finish(d, MTCH2120_WRONG_DEVICE);
        if (d->identity.version != MTCH2120_REVIEWED_VERSION)
            return finish(d, MTCH2120_UNREVIEWED_VERSION);
        if ((d->identity.features & UINT32_C(1)) == 0)
            return finish(d, MTCH2120_UNSUPPORTED_CONFIG);
        break;
    case 1:
        d->identity.device_status = read16(d->rx);
        if ((d->identity.device_status & STATUS_ERRORS) != 0)
            return finish(d, MTCH2120_DEVICE_FAULT);
        break;
    case 2:
        d->identity.device_control = read16(d->rx);
        if ((d->identity.device_control & (CONTROL_LP | CONTROL_COMMANDS)) != 0)
            return finish(d, MTCH2120_UNSUPPORTED_CONFIG);
        if ((d->identity.device_control & CONTROL_DS) != 0 &&
            (d->profile.button_mask & UINT16_C(0x0800)) != 0)
            return finish(d, MTCH2120_UNSUPPORTED_CONFIG);
        break;
    case 3:
        memcpy(d->sensor_control, d->rx, 16);
        d->identity.enabled_mask = 0;
        for (i = 0; i < 16; ++i) {
            if ((d->rx[i] & 1u) != 0)
                d->identity.enabled_mask |= (uint16_t)(UINT32_C(1) << i);
            if (i < MTCH2120_CHANNELS &&
                (d->profile.button_mask & (uint16_t)(1u << i)) != 0 &&
                (d->rx[i] & 7u) != 1u)
                return finish(d, MTCH2120_UNSUPPORTED_CONFIG);
        }
        /* Lumps change electrode measurement semantics; not enabled here. */
        if ((d->identity.enabled_mask & UINT16_C(0xf000)) != 0)
            return finish(d, MTCH2120_UNSUPPORTED_CONFIG);
        break;
    default:
        d->identity.gpio_mask = read16(d->rx);
        d->identity.crc_input_erratum_possible = d->identity.gpio_mask != 0;
        if ((d->identity.gpio_mask & d->profile.button_mask) != 0)
            return finish(d, MTCH2120_UNSUPPORTED_CONFIG);
        d->ready = true;
        return finish(d, MTCH2120_OK);
    }
    ++d->step;
    return MTCH2120_PENDING;
}

static mtch2120_status_t sample_completed(mtch2120_t *d, uint32_t now_ms)
{
    unsigned i;
    switch (d->step) {
    case 0:
        d->identity.device_status = read16(d->rx);
        if ((d->identity.device_status & STATUS_ERRORS) != 0)
            return finish(d, MTCH2120_DEVICE_FAULT);
        d->step = d->raw_requested ? 1 : 3;
        return MTCH2120_PENDING;
    case 1:
    case 2:
        for (i = 0; i < MTCH2120_CHANNELS; ++i) {
            if ((d->profile.button_mask & (uint16_t)(1u << i)) != 0) {
                if (d->step == 1) d->staging.signal[i] = read16(d->rx + 2*i);
                else d->staging.reference[i] = read16(d->rx + 2*i);
            }
        }
        break;
    case 3:
        d->state_buttons = 0;
        for (i = 0; i < MTCH2120_CHANNELS; ++i) {
            uint8_t state = d->rx[i];
            if ((d->profile.button_mask & (uint16_t)(1u << i)) == 0) continue;
            if (state != 0x03 && state != 0x04 && state != 0x85 && state != 0x86)
                return finish(d, state == 0x01 || state == 0x02 || state == 0x07 ?
                                  MTCH2120_CALIBRATING : MTCH2120_DEVICE_FAULT);
            if ((state & 0x80u) != 0)
                d->state_buttons |= (uint16_t)(1u << i);
        }
        break;
    default:
        d->staging.buttons = read16(d->rx) & d->profile.button_mask;
        if (d->staging.buttons != d->state_buttons)
            return finish(d, MTCH2120_INCONSISTENT);
        d->staging.completed_ms = now_ms;
        d->staging.sequence = ++d->sequence;
        d->staging.raw_valid = d->raw_requested;
        d->staging.raw_atomic = false;
        d->staging.valid = true;
        d->sample = d->staging;
        return finish(d, MTCH2120_OK);
    }
    ++d->step;
    return MTCH2120_PENDING;
}

static mtch2120_status_t config_completed(mtch2120_t *d)
{
    switch (d->step) {
    case 0:
        d->control = read16(d->rx);
        if ((d->control & (CONTROL_COMMANDS | CONTROL_LP)) != 0)
            return finish(d, MTCH2120_UNSUPPORTED_CONFIG);
        if (!d->config.easy_tune && (d->control & CONTROL_ET) != 0)
            return finish(d, MTCH2120_UNSUPPORTED_CONFIG);
        d->control &= (uint16_t)~CONTROL_ET;
        if (d->config.easy_tune) d->control |= CONTROL_ET;
        break;
    case 2:
        if (read16(d->rx) != d->control) return finish(d, MTCH2120_VERIFY_FAILED);
        d->identity.device_control = d->control;
        break;
    case 4:
        if (d->rx[0] != d->config.measurement_period_ms)
            return finish(d, MTCH2120_VERIFY_FAILED);
        break;
    case 6:
        if (d->rx[0] != d->config.detect_integration)
            return finish(d, MTCH2120_VERIFY_FAILED);
        if (d->config.easy_tune) {
            d->configuration_verified = true;
            return finish(d, MTCH2120_OK);
        }
        (void)next_channel(d);
        break;
    case 8:
        if (d->rx[0] != d->config.threshold[d->channel])
            return finish(d, MTCH2120_VERIFY_FAILED);
        ++d->channel;
        if (!next_channel(d)) {
            d->configuration_verified = true;
            return finish(d, MTCH2120_OK);
        }
        d->step = 7;
        return MTCH2120_PENDING;
    default: break;
    }
    ++d->step;
    return MTCH2120_PENDING;
}

static mtch2120_status_t bus_error(mtch2120_bus_status_t s)
{
    switch (s) {
    case MTCH2120_BUS_NACK: return MTCH2120_NACK;
    case MTCH2120_BUS_ARBITRATION: return MTCH2120_ARBITRATION;
    case MTCH2120_BUS_TIMEOUT: return MTCH2120_TIMEOUT;
    default: return MTCH2120_IO_ERROR;
    }
}

mtch2120_status_t mtch2120_service(mtch2120_t *d, uint32_t now_ms)
{
    mtch2120_bus_status_t result;
    if (d == NULL || !d->initialized) return MTCH2120_BAD_ARGUMENT;
    if (!d->active) return d->status;
    if ((uint32_t)(now_ms - d->started_ms) >= d->profile.operation_timeout_ms) {
        if (d->in_flight) d->bus.cancel(d->bus.context);
        return finish(d, MTCH2120_TIMEOUT);
    }
    if (d->in_flight) result = d->bus.poll(d->bus.context);
    else {
        if (!d->prepared) prepare(d);
        result = d->bus.start(d->bus.context, d->profile.address,
            d->tx, d->tx_length, d->rx, d->rx_length);
    }
    if (result == MTCH2120_BUS_PENDING) {
        d->in_flight = true;
        return MTCH2120_PENDING;
    }
    d->in_flight = false;
    if (result != MTCH2120_BUS_OK) {
        /* A terminal transport result must already release the bus. Retry
         * only reads and only NACK/arbitration; writes have unknown effects. */
        if (d->rx_length != 0 && d->retries < d->profile.read_retries &&
            (result == MTCH2120_BUS_NACK || result == MTCH2120_BUS_ARBITRATION)) {
            ++d->retries;
            memset(d->rx, 0, sizeof(d->rx));
            return MTCH2120_PENDING;
        }
        return finish(d, bus_error(result));
    }
    d->prepared = false;
    if (d->operation == OP_PROBE) return probe_completed(d);
    if (d->operation == OP_SAMPLE) return sample_completed(d, now_ms);
    return config_completed(d);
}

void mtch2120_cancel(mtch2120_t *d)
{
    if (d == NULL || !d->initialized || !d->active) return;
    if (d->in_flight) d->bus.cancel(d->bus.context);
    (void)finish(d, MTCH2120_CANCELLED);
}

uint32_t mtch2120_capabilities(const mtch2120_t *d)
{
    return d != NULL && d->initialized && d->ready ?
        MTCH2120_CAP_BUTTONS | MTCH2120_CAP_RAW_DIAGNOSTICS : 0;
}

mtch2120_status_t mtch2120_get_identity(const mtch2120_t *d,
    mtch2120_identity_t *identity)
{
    if (identity == NULL) return MTCH2120_BAD_ARGUMENT;
    memset(identity, 0, sizeof(*identity));
    if (d == NULL || !d->initialized) return MTCH2120_BAD_ARGUMENT;
    /* Partial identification remains useful when a probe rejects a device. */
    *identity = d->identity;
    return d->ready ? MTCH2120_OK : d->status;
}

mtch2120_status_t mtch2120_get_snapshot(const mtch2120_t *d,
    uint32_t now_ms, mtch2120_snapshot_t *snapshot)
{
    if (snapshot == NULL) return MTCH2120_BAD_ARGUMENT;
    memset(snapshot, 0, sizeof(*snapshot));
    if (d == NULL || !d->initialized) return MTCH2120_BAD_ARGUMENT;
    if (!d->sample.valid) return MTCH2120_NO_SAMPLE;
    if ((uint32_t)(now_ms - d->sample.started_ms) >= d->profile.sample_max_age_ms)
        return MTCH2120_STALE;
    *snapshot = d->sample;
    return MTCH2120_OK;
}
