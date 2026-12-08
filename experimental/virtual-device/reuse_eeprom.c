/* Host transaction oracle using unchanged TC18 endpoints.c.
 * There is no second EEPROM implementation, RCP transport, or SPI slave driver.
 * Physical chip-select timing, in-flight reset and bus deadlines are not tested.
 */
#include "core/rcp.h"
#include "rc_server/ep_api.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned checks, transactions;
#define CHECK(condition) do { checks++; if (!(condition)) { \
    fprintf(stderr, "check failed at line %d: %s\n", __LINE__, #condition); \
    exit(1); } } while (0)

static uint64_t now(void *ctx) { return *(uint64_t *)ctx; }

static void initialize(ep_models_t *model, uint64_t *clock)
{
    memset(model, 0, sizeof *model);
    model->ctx = clock;
    model->gptp_now = now;
    model->tick_dir = 1; /* Upstream ep_api.h requires this before first init. */
    ep_models_init(model);
}

static ep_rsp_t transaction(ep_models_t *model, const char *name,
                            const uint8_t *tx, uint16_t tx_count,
                            uint16_t clocks, uint8_t event)
{
    ep_req_t request;
    ep_rsp_t response;
    memset(&request, 0, sizeof request);
    request.pl = tx;
    request.pl_len = tx_count;
    request.read_size = clocks;
    request.evt = event;
    ep_models_exec(model, EP_TYPE_SPI, &request, &response);
    transactions++;
    printf("{\"case\":\"%s\",\"input_hex\":\"", name);
    for (unsigned i = 0; i < tx_count; i++) printf("%02x", tx[i]);
    printf("\",\"requested_clocks\":%u,\"event\":%u,\"error\":%u,"
           "\"response_hex\":\"", clocks, event, response.err);
    for (unsigned i = 0; i < response.len; i++) printf("%02x", response.data[i]);
    printf("\",\"response_bytes\":%u,\"spi_transfers\":%lu,\"status\":%u}\n",
           response.len, (unsigned long)model->spi_transfers, model->ee_status);
    return response;
}

static void zeros(const ep_rsp_t *response)
{
    for (unsigned i = 0; i < response->len; i++) CHECK(response->data[i] == 0);
}

int main(void)
{
    uint64_t clock = 0;
    ep_models_t first, second;
    ep_rsp_t response;
    uint8_t before[EP_EE_SIZE];
    const uint8_t identify[] = {0x9f};
    const uint8_t read_zero[] = {0x03, 0x00, 0x00};
    const uint8_t status[] = {0x05};
    const uint8_t write[] = {0x02, 0x00, 0x20, 0x11, 0x22, 0x33};
    const uint8_t read_written[] = {0x03, 0x00, 0x20};
    const uint8_t boundary_write[] = {0x02, 0x00, 0xfe, 0xde, 0xad, 0xbe, 0xef};
    const uint8_t boundary_read[] = {0x03, 0x00, 0xfe};
    const uint8_t alias_read[] = {0x03, 0xff, 0xfe};
    const uint8_t short_read[] = {0x03, 0x00};
    const uint8_t short_write[] = {0x02, 0x00};
    const uint8_t unknown[] = {0x7f, 0x11, 0x22};
    const uint8_t dummy[] = {0, 0, 0, 0};

    initialize(&first, &clock);
    initialize(&second, &clock);
    response = transaction(&first, "initial_identification", identify, 1, 3, 0);
    CHECK(response.err == 0 && response.len == 3);
    CHECK(response.data[0] == 0 && response.data[1] == 0x29 && response.data[2] == 0x41);
    response = transaction(&first, "initial_contents", read_zero, 3, 14, 0);
    CHECK(response.err == 0 && response.len == 14);
    CHECK(memcmp(response.data, "\0\0\0TC18-EEPROM", 14) == 0);
    response = transaction(&first, "initial_status", status, 1, 2, 0);
    CHECK(response.err == 0 && response.len == 2 && response.data[1] == 0);

    response = transaction(&first, "write_transaction", write, sizeof write, 0, 0);
    CHECK(response.err == 0 && response.len == sizeof write);
    zeros(&response);
    response = transaction(&first, "read_after_write", read_written, 3, 6, 0);
    CHECK(response.err == 0 && response.len == 6);
    CHECK(memcmp(response.data, "\0\0\0\x11\x22\x33", 6) == 0);
    response = transaction(&first, "status_after_write", status, 1, 2, 0);
    CHECK(response.err == 0 && response.data[1] == 2);
    response = transaction(&second, "independent_instance", read_written, 3, 6, 0);
    CHECK(response.err == 0 && response.len == 6);
    CHECK(memcmp(response.data, "\0\0\0\xa0\xa1\xa2", 6) == 0);
    CHECK(second.ee_status == 0 && second.spi_transfers == 1);

    response = transaction(&first, "wrap_write", boundary_write, sizeof boundary_write, 0, 0);
    CHECK(response.err == 0);
    response = transaction(&first, "wrap_read", boundary_read, 3, 7, 0);
    CHECK(response.err == 0 && response.len == 7);
    CHECK(memcmp(response.data, "\0\0\0\xde\xad\xbe\xef", 7) == 0);
    response = transaction(&first, "high_address_aliases_modulo_256", alias_read, 3, 7, 0);
    CHECK(response.err == 0 && response.len == 7);
    CHECK(memcmp(response.data, "\0\0\0\xde\xad\xbe\xef", 7) == 0);

    memcpy(before, first.ee, sizeof before);
    unsigned previous = first.spi_transfers;
    response = transaction(&first, "empty_transfer", NULL, 0, 0, 0);
    CHECK(response.err == 15 && response.len == 0);
    CHECK(first.spi_transfers == previous);
    response = transaction(&first, "short_read_command", short_read, 2, 4, 0);
    CHECK(response.err == 15 && response.len == 0);
    response = transaction(&first, "short_write_command", short_write, 2, 4, 0);
    CHECK(response.err == 15 && response.len == 0);
    CHECK(memcmp(before, first.ee, sizeof before) == 0);
    CHECK(first.spi_transfers == previous + 2);
    response = transaction(&first, "unknown_command_is_zero_response", unknown, 3, 5, 0);
    CHECK(response.err == 0 && response.len == 5);
    zeros(&response);
    CHECK(memcmp(before, first.ee, sizeof before) == 0);

    /* Each request is a complete transaction. No hidden continuation exists. */
    response = transaction(&first, "command_only_transaction", boundary_read, 3, 3, 0);
    CHECK(response.err == 0 && response.len == 3);
    zeros(&response);
    response = transaction(&first, "separate_dummy_transaction_is_not_continuation", dummy, 4, 4, 0);
    CHECK(response.err == 0 && response.len == 4);
    zeros(&response);
    response = transaction(&first, "read_still_requires_command_and_address", read_written, 3, 6, 0);
    CHECK(response.err == 0 && response.len == 6);
    CHECK(memcmp(response.data, "\0\0\0\x11\x22\x33", 6) == 0);

    previous = first.spi_transfers;
    response = transaction(&first, "configuration_event_is_not_device_write", boundary_write,
                           sizeof boundary_write, 0, 7);
    CHECK(response.err == 0 && response.len == 0);
    CHECK(first.spi_transfers == previous && memcmp(before, first.ee, sizeof before) == 0);
    response = transaction(&first, "response_capacity_clamp", read_zero, 3,
                           (uint16_t)(EP_RSP_MAX + 7), 0);
    CHECK(response.err == 0 && response.len == EP_RSP_MAX);

    /* The upstream reset restores its demo pattern: it is NOT a real EEPROM's
     * nonvolatile power-cycle guarantee. Its owner-provided hooks survive. */
    first.tick_last = 1234;
    first.tick_dir = -1;
    ep_models_reset(&first);
    CHECK(first.ctx == &clock && first.gptp_now == now);
    CHECK(first.tick_last == 1234 && first.tick_dir == -1);
    CHECK(first.spi_transfers == 0 && first.ee_status == 0);
    CHECK(memcmp(first.ee, second.ee, sizeof first.ee) == 0);
    response = transaction(&first, "reset_restores_demo_contents", read_zero, 3, 14, 0);
    CHECK(response.err == 0 && response.len == 14);
    CHECK(memcmp(response.data, "\0\0\0TC18-EEPROM", 14) == 0);
    CHECK(second.spi_transfers == 1);

    printf("{\"upstream_model_reused\":true,\"transactions\":%u,\"checks\":%u,"
           "\"physical_spi_slave_tested\":false,\"rcp_stack_tested\":false}\n",
           transactions, checks);
    return 0;
}
