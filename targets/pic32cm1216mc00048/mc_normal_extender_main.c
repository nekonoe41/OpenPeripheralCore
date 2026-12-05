#include "mc_normal_extender.h"

/* Debugger-visible boot/transport status. Evaluation startup reports EBUSY
 * while waiting for CS high; unresolved/failed board initialization halts. */
volatile mcu_hal_status_t mc_normal_extender_boot_status = MCU_HAL_ESTATE;
static void halt(void) { for (;;) { /* Inert: no peripheral work or retry. */ } }

int main(void)
{
    static pe_t service;
    static pe_spi_transport_t transport;
    const mc_normal_extender_board_t *const board = mc_normal_extender_board();
    pe_profile_t profile;
    pe_spi_hw_t hardware;
    uint32_t session = 0u;

    /* The unresolved build stops here. The separate eval provider explicitly
     * selects host-session boot; custom durable providers retain pe_init. */
    mc_normal_extender_boot_status = mc_normal_extender_profile(board, &profile);
    if (mc_normal_extender_boot_status != MCU_HAL_OK) { halt(); }
    if (!board->host_session) {
        mc_normal_extender_boot_status = board->fresh_session(&session);
        if (session == 0u && mc_normal_extender_boot_status == MCU_HAL_OK) {
            mc_normal_extender_boot_status = MCU_HAL_ESTATE;
        }
        if (mc_normal_extender_boot_status != MCU_HAL_OK) { halt(); }
    }
    mc_normal_extender_boot_status = mc_normal_extender_initialize(board, &hardware);
    if (mc_normal_extender_boot_status != MCU_HAL_OK) { halt(); }
    mc_normal_extender_boot_status = board->host_session ?
        pe_init_host_session(&service, &profile) : pe_init(&service, &profile, session);
    if (mc_normal_extender_boot_status != MCU_HAL_OK) {
        hardware.stop(hardware.context);
        halt();
    }
    mc_normal_extender_boot_status = pe_spi_transport_init(&transport, &service, &hardware);
    if (mc_normal_extender_boot_status != MCU_HAL_OK &&
        !(board->host_session && transport.initialized &&
          mc_normal_extender_boot_status == MCU_HAL_EBUSY)) {
        hardware.stop(hardware.context);
        halt();
    }
    for (;;) {
        pe_spi_transport_poll(&transport);
        if (board->host_session) {
            mc_normal_extender_boot_status = pe_spi_transport_ready(&transport) ?
                MCU_HAL_OK : (hardware.selected(hardware.context) ?
                MCU_HAL_EBUSY : transport.status);
        }
    }
}
