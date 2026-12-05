/* Independent protocol-review regressions; host-only HAL model, not HIL.
 *
 * cc -std=c99 -Wall -Wextra -Werror -Iinclude \
 *   -Iexperimental/normal-port-extender \
 *   tests/port_extender/review_protocol.c \
 *   experimental/normal-port-extender/port_extender.c \
 *   src/core/time.c src/core/adc_math.c -o /tmp/review_protocol
 */
#include "port_extender.h"
#include <stdio.h>
#include <string.h>

static unsigned failures;
static mcu_hal_tick_t ticks, tick_step, gpio_cost;
static bool gpio_level;
static unsigned gpio_writes, adc_reads;

#define CHECK(expr) do { \
    if (!(expr)) { \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #expr); \
        ++failures; \
    } \
} while (0)

static mcu_hal_tick_t clock_now(void)
{
    mcu_hal_tick_t value = ticks;
    ticks += tick_step;
    return value;
}

mcu_hal_status_t mcu_hal_gpio_configure(mcu_hal_gpio_t pin,
                                       const mcu_hal_gpio_config_t *cfg)
{
    (void)pin;
    gpio_level = cfg->initial_level;
    return MCU_HAL_OK;
}

mcu_hal_status_t mcu_hal_gpio_write(mcu_hal_gpio_t pin, bool level)
{
    (void)pin;
    ++gpio_writes;
    gpio_level = level;
    ticks += gpio_cost;
    return MCU_HAL_OK;
}

mcu_hal_status_t mcu_hal_gpio_read(mcu_hal_gpio_t pin, bool *level)
{
    (void)pin;
    *level = gpio_level;
    return MCU_HAL_OK;
}

mcu_hal_status_t mcu_hal_pwm_open(uint8_t instance, uint8_t channel,
                                const mcu_hal_pwm_config_t *cfg,
                                mcu_hal_pwm_actual_t *actual)
{
    (void)instance; (void)channel; (void)cfg; (void)actual;
    return MCU_HAL_ENOTSUP;
}

mcu_hal_status_t mcu_hal_pwm_set_duty(uint8_t instance, uint8_t channel,
                                    uint32_t duty, mcu_hal_pwm_actual_t *actual)
{
    (void)instance; (void)channel; (void)duty; (void)actual;
    return MCU_HAL_ENOTSUP;
}

mcu_hal_status_t mcu_hal_pwm_start(uint8_t instance, uint8_t channel)
{
    (void)instance; (void)channel;
    return MCU_HAL_ENOTSUP;
}

mcu_hal_status_t mcu_hal_pwm_stop(uint8_t instance, uint8_t channel)
{
    (void)instance; (void)channel;
    return MCU_HAL_ENOTSUP;
}

mcu_hal_status_t mcu_hal_adc_open(uint8_t instance,
                                const mcu_hal_adc_config_t *cfg)
{
    (void)instance; (void)cfg;
    return MCU_HAL_OK;
}

mcu_hal_status_t mcu_hal_adc_read_raw(uint8_t instance, uint8_t channel,
                                    uint16_t *raw)
{
    (void)instance; (void)channel;
    ++adc_reads;
    *raw = 512;
    return MCU_HAL_OK;
}

static void fixture(pe_t *pe)
{
    pe_profile_t p;
    memset(&p, 0, sizeof(p));
    ticks = 0; tick_step = 0; gpio_cost = 0;
    gpio_writes = 0; adc_reads = 0; gpio_level = false;
    p.capabilities = PE_CAP_GPIO | PE_CAP_ADC;
    p.lease_ticks = 100;
    p.gpio_config.direction = MCU_HAL_GPIO_OUTPUT;
    p.adc_full_scale = 1023;
    p.adc_config.reference_uv = 3300000;
    p.adc_config.timeout_ticks = 10;
    CHECK(pe_init(pe, &p, 123) == MCU_HAL_OK);
}

static void submit(pe_t *pe, uint8_t opcode, uint32_t seq, uint32_t arg)
{
    uint8_t request[PE_FRAME_SIZE];
    pe_make_request(request, opcode, 123, seq, arg);
    pe_spi_submit_frame(pe, request, sizeof(request));
}

static void applied(pe_t *pe, uint8_t opcode, uint32_t seq, uint32_t arg)
{
    uint8_t response[PE_FRAME_SIZE];
    submit(pe, opcode, seq, arg);
    pe_service(pe);
    pe_spi_snapshot_reply(pe, response);
    CHECK(response[4] == PE_OK);
    CHECK(response[5] == PE_APPLIED);
    CHECK(pe_read_u32(response + 20) == seq);
}

static void check_reply_crc(const uint8_t *response)
{
    CHECK(pe_read_u32(response + 44) == pe_crc32(response, 44));
}

static void expiry_preserves_applied_result(void)
{
    pe_t pe;
    uint8_t before[PE_FRAME_SIZE], after[PE_FRAME_SIZE], retry[PE_FRAME_SIZE];
    fixture(&pe);
    applied(&pe, PE_ARM, 1, 0);
    applied(&pe, PE_GPIO_WRITE, 2, 1);
    applied(&pe, PE_ADC_READ, 3, 0);
    pe_spi_snapshot_reply(&pe, before);
    CHECK(gpio_level);
    CHECK(adc_reads == 1);
    CHECK(pe_read_u32(before + 24) == 512);
    CHECK(pe_read_u32(before + 36) != 0);

    ticks = 100;
    pe_service(&pe);
    pe_spi_snapshot_reply(&pe, after);
    CHECK(!gpio_level);
    CHECK((after[6] & PE_FLAG_ARMED) == 0);
    CHECK((after[6] & PE_FLAG_SAFE_CONFIRMED) != 0);
    CHECK(after[7] == PE_EXPIRED); /* Current health is distinct from result. */
    CHECK(after[3] == before[3]);
    CHECK(after[4] == PE_OK);
    CHECK(after[5] == PE_APPLIED);
    CHECK(memcmp(after + 12, before + 12, 32) == 0);
    check_reply_crc(after);

    submit(&pe, PE_ADC_READ, 3, 0);
    pe_service(&pe);
    pe_spi_snapshot_reply(&pe, retry);
    CHECK(adc_reads == 1);
    CHECK(memcmp(after, retry, sizeof(after)) == 0);
    submit(&pe, PE_STATUS, 0, 0);
    pe_spi_snapshot_reply(&pe, retry);
    CHECK(memcmp(after, retry, sizeof(after)) == 0);
}

static void expiry_fails_unapplied_request(void)
{
    pe_t pe;
    uint8_t response[PE_FRAME_SIZE];
    unsigned before;
    fixture(&pe);
    applied(&pe, PE_ARM, 1, 0);
    applied(&pe, PE_GPIO_WRITE, 2, 1);
    submit(&pe, PE_ADC_READ, 3, 0);
    before = adc_reads;
    ticks = 100;
    pe_service(&pe);
    pe_spi_snapshot_reply(&pe, response);
    CHECK(adc_reads == before);
    CHECK(!gpio_level);
    CHECK(response[4] == PE_EXPIRED);
    CHECK(response[5] == PE_FAILED);
    CHECK(pe_read_u32(response + 16) == 3);
    CHECK(pe_read_u32(response + 20) == 2);
    CHECK((response[6] & PE_FLAG_ARMED) == 0);
    check_reply_crc(response);
}

static void rearm_cannot_erase_old_deadline(void)
{
    pe_t pe;
    uint8_t response[PE_FRAME_SIZE];
    fixture(&pe);
    applied(&pe, PE_ARM, 1, 0);
    ticks = 99;
    submit(&pe, PE_ARM, 2, 0);
    gpio_cost = 2; /* Native safe-state work completes after the old lease. */
    pe_service(&pe);
    pe_spi_snapshot_reply(&pe, response);
    CHECK(response[4] == PE_EXPIRED);
    CHECK(response[5] == PE_FAILED);
    CHECK((response[6] & PE_FLAG_ARMED) == 0);
    CHECK(pe_read_u32(response + 20) == 1);
    check_reply_crc(response);
}

static void keepalive_checks_original_deadline(void)
{
    pe_t pe;
    uint8_t response[PE_FRAME_SIZE];
    fixture(&pe);
    applied(&pe, PE_ARM, 1, 0);
    ticks = 99;
    submit(&pe, PE_KEEPALIVE, 2, 0);
    tick_step = 1; /* Entry reads 99, post-operation time reads 100. */
    pe_service(&pe);
    tick_step = 0;
    pe_spi_snapshot_reply(&pe, response);
    CHECK(response[4] == PE_EXPIRED);
    CHECK(response[5] == PE_FAILED);
    CHECK((response[6] & PE_FLAG_ARMED) == 0);
    CHECK(pe_read_u32(response + 20) == 1);
    check_reply_crc(response);
}

static void expiry_across_tick_wrap_preserves_result(void)
{
    pe_t pe;
    uint8_t response[PE_FRAME_SIZE];
    fixture(&pe);
    ticks = UINT32_MAX - 49u;
    applied(&pe, PE_ARM, 1, 0);
    ticks = 49;
    pe_service(&pe);
    pe_spi_snapshot_reply(&pe, response);
    CHECK((response[6] & PE_FLAG_ARMED) != 0);
    ticks = 50;
    pe_service(&pe);
    pe_spi_snapshot_reply(&pe, response);
    CHECK((response[6] & PE_FLAG_ARMED) == 0);
    CHECK(response[4] == PE_OK);
    CHECK(response[5] == PE_APPLIED);
    CHECK(response[7] == PE_EXPIRED);
    check_reply_crc(response);
}

int main(void)
{
    const mcu_hal_time_source_t time_source = {clock_now, 1000};
    CHECK(mcu_hal_time_bind(&time_source) == MCU_HAL_OK);
    expiry_preserves_applied_result();
    expiry_fails_unapplied_request();
    rearm_cannot_erase_old_deadline();
    keepalive_checks_original_deadline();
    expiry_across_tick_wrap_preserves_result();
    if (failures) {
        fprintf(stderr, "%u protocol-review checks failed\n", failures);
        return 1;
    }
    puts("protocol review regressions: PASS (host model only)");
    return 0;
}
